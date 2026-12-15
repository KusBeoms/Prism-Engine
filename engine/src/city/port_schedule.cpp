// city/gen/port-schedule.ts 이식. 순수 계산: 같은 시각 → 같은 결과.
// 컨테이너는 "교환" 모델로 보존된다: 크레인 한 사이클 = 선박 칸 맨 윗 컨테이너와 교환 지점 컨테이너를 맞바꾼다.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

#include "prism/city/js.hpp"
#include "prism/city/jsmath.hpp"
#include "prism/city/port.hpp"

namespace prism::city::port {
namespace {
constexpr double kRad = js::kPi / 180;
constexpr double kSGap = 6.5;
// 크레인 사이클 키프레임 시각(기본 90s 를 craneCycleSec 에 맞춰 늘이거나 줄인다)
struct {
  double gantry = 8, lowered = 14, lock = 16, lifted = 22, lane = 30, onTruck = 35, release = 37, up = 42, toL = 50, downL = 55, lockL = 57, upL = 62, back = 72, place = 78,
         done = 80, rest = 86, base = 90;
} constexpr K;
using Pt = std::array<double, 2>;

double lerp(double a, double b, double t) { return a + (b - a) * t; }
double nm(const Json& j, std::string_view k) { return j[k].as_num(); }
Pt pt_of(const Json& p) { return {p[0].as_num(), p[1].as_num()}; }
std::vector<Pt> pts_of(const Json& a) {
  std::vector<Pt> out;
  for (const auto& p : a.arr()) out.push_back(pt_of(p));
  return out;
}
/** mulberry32 */
struct Mulberry {
  std::uint32_t s;
  double operator()() {
    s += 0x6d2b79f5u;
    std::uint32_t t = s;
    t = static_cast<std::uint32_t>(js::imul(t ^ (t >> 15), t | 1u));
    t ^= t + static_cast<std::uint32_t>(js::imul(t ^ (t >> 7), t | 61u));
    return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
  }
};
struct Slot { double lx, lz; };
Slot slot_local(const Json& ship, int j) {
  const int rows = static_cast<int>(nm(ship, "rows"));
  const double len = nm(ship, "length");
  const double b = std::floor(static_cast<double>(j) / rows), r = j % rows;
  return {-len / 2 + len * 0.24 + 6 + b * kBayPitch, (r - (rows - 1) / 2.0) * kRowPitch};
}
Pt to_world(double cx, double cz, double headingDeg, double lx, double lz) {
  const double c = jsmath::cos(headingDeg * kRad), s = jsmath::sin(headingDeg * kRad);
  return {cx + lx * c - lz * s, cz + lx * s + lz * c};
}
Path truck_path(const CraneM& c, const Pt& start, double sTarget) {
  std::vector<Pt> pts{start};
  for (std::size_t i = 1; i < c.approach.size(); ++i) pts.push_back(c.approach[i]);
  const double ex = nm(*c.src, "x") + c.rail[0] * sTarget, ez = nm(*c.src, "z") + c.rail[1] * sTarget;
  const Pt last = pts.back();
  if (js::hypot(ex - last[0], ez - last[1]) > 0.5) pts.push_back({ex, ez});
  return poly_path(pts);
}
Veh veh(const PathPt& p, int carry, bool moving) { return {p.x, p.z, p.hdg, carry, moving}; }
}  // namespace

double ease(double u) {
  const double c = js::min(1, js::max(0, u));
  return c * c * (3 - 2 * c);
}
double mod(double a, double n) { return std::fmod(std::fmod(a, n) + n, n); }
double lerp_angle(double a, double b, double t) {
  const double d = mod(b - a + 170, 360) - 170;
  return a + d * t;
}

Path poly_path(const std::vector<Pt>& pts) {
  Path p;
  double s = 0;
  for (std::size_t i = 0; i < pts.size(); ++i) {
    if (i) s += js::hypot(pts[i][0] - p.xs[i - 1], pts[i][1] - p.zs[i - 1]);
    p.xs.push_back(pts[i][0]);
    p.zs.push_back(pts[i][1]);
    p.cum.push_back(s);
  }
  p.len = s;
  return p;
}
Path smooth_path(const std::vector<Pt>& P, int per) {
  std::vector<Pt> out;
  const std::size_t n = P.size();
  for (std::size_t i = 0; i + 1 < n; ++i) {
    const Pt& p0 = P[i == 0 ? 0 : i - 1];
    const Pt& p1 = P[i];
    const Pt& p2 = P[i + 1];
    const Pt& p3 = P[std::min(n - 1, i + 2)];
    for (int k = 0; k < per; ++k) {
      const double t = static_cast<double>(k) / per, t2 = t * t, t3 = t2 * t;
      Pt q{};
      for (int a = 0; a < 2; ++a)
        q[a] = 0.5 * (2 * p1[a] + (-p0[a] + p2[a]) * t + (2 * p0[a] - 5 * p1[a] + 4 * p2[a] - p3[a]) * t2 + (-p0[a] + 3 * p1[a] - 3 * p2[a] + p3[a]) * t3);
      out.push_back(q);
    }
  }
  out.push_back(P.back());
  return poly_path(out);
}
PathPt path_at(const Path& p, double s) {
  const double c = js::min(p.len, js::max(0, s));
  std::size_t lo = 0, hi = p.cum.size() - 1;
  while (hi - lo > 1) {
    const std::size_t m = (lo + hi) >> 1;
    if (p.cum[m] <= c) lo = m;
    else hi = m;
  }
  const std::size_t a = lo, b = std::min(a + 1, p.cum.size() - 1);
  const double seg = js::orv(p.cum[b] - p.cum[a], 1), t = (c - p.cum[a]) / seg;
  return {lerp(p.xs[a], p.xs[b], t), lerp(p.zs[a], p.zs[b], t), jsmath::atan2(p.zs[b] - p.zs[a], p.xs[b] - p.xs[a]) / kRad};
}

PortModel build_model(const Json& src) {
  PortModel m;
  m.src = &src;
  const Json& sc = src["schedule"];
  m.T = nm(sc, "craneCycleSec");
  m.period = nm(sc, "periodSec");
  const auto find_id = [](const Json& arr, const std::string& id, bool last) -> const Json* {
    const Json* hit = nullptr;
    for (const auto& o : arr.arr())
      if (o["id"].is_str() && o["id"].as_str() == id) {
        hit = &o;
        if (!last) break;
      }
    return hit;
  };
  const auto& ships = src["ships"].arr();
  for (std::size_t i = 0; i < ships.size(); ++i) {
    const Json& s = ships[i];
    ShipM sh;
    sh.i = static_cast<int>(i);
    sh.src = &s;
    Mulberry r{js::u32(static_cast<std::int64_t>(nm(sc, "seed") * 31 + static_cast<double>(i) * 977 + 7))};
    const int tiers = static_cast<int>(nm(s, "tiers"));
    sh.slots = static_cast<int>(nm(s, "bays") * nm(s, "rows"));
    for (int j = 0; j < sh.slots; ++j) {
      const int h = r() < 0.92 ? 1 + static_cast<int>(std::floor(r() * tiers)) : 0;
      sh.h0.push_back(std::min(h, tiers));
      std::vector<int> ids;
      for (int t = 0; t < sh.h0.back(); ++t) ids.push_back((static_cast<int>(i) + 1) * 1000 + j * 10 + t);
      sh.id0.push_back(std::move(ids));
    }
    const Json* route = find_id(src["routes"], s["route"].as_str(), false);
    sh.hold = (*route)["hold"].is_num() ? (*route)["hold"].as_num() : 70;
    sh.route = smooth_path(pts_of((*route)["pts"]), 14);
    sh.berth = find_id(src["berths"], s["berth"].as_str(), true);
    m.ships.push_back(std::move(sh));
  }
  std::map<std::string, int> shipIdx;
  for (std::size_t i = 0; i < ships.size(); ++i) shipIdx[ships[i]["berth"].as_str()] = static_cast<int>(i);
  const auto& cranes = src["cranes"].arr();
  for (std::size_t i = 0; i < cranes.size(); ++i) {
    const Json& c = cranes[i];
    CraneM cm;
    cm.i = static_cast<int>(i);
    cm.src = &c;
    const auto it = shipIdx.find(c["berth"].as_str());
    const int si = it == shipIdx.end() ? 0 : it->second;
    cm.ship = si;
    const double a = nm(c, "boom") * kRad;
    cm.boom = {jsmath::cos(a), jsmath::sin(a)};
    cm.rail = {-cm.boom[1], cm.boom[0]};
    const bool hasShip = si < static_cast<int>(m.ships.size());
    if (hasShip) m.ships[static_cast<std::size_t>(si)].cranes.push_back(cm.i);
    cm.approach = pts_of(c["approach"]);
    const auto& ap = cm.approach;
    const double d0x = ap[1][0] - ap[0][0], d0z = ap[1][1] - ap[0][1], dl = js::orv(js::hypot(d0x, d0z), 1);
    const Pt u{d0x / dl, d0z / dl};
    const Pt st = ap[0];
    const double side = nm(c, "swapSide");
    const Pt nrm{-u[1] * side, u[0] * side};
    cm.swap = {st[0] + nrm[0] * 3.4, st[1] + nrm[1] * 3.4, jsmath::atan2(u[1], u[0]) / kRad, 9000 + cm.i};
    const Pt J = ap.back();
    cm.sJ = (J[0] - nm(c, "x")) * cm.rail[0] + (J[1] - nm(c, "z")) * cm.rail[1];
    if (hasShip) {
      const auto& h0 = m.ships[static_cast<std::size_t>(si)].h0;
      for (int j = static_cast<int>(c["slots"][0].as_num()); j <= static_cast<int>(c["slots"][1].as_num()); ++j)
        if (j >= 0 && j < static_cast<int>(h0.size()) && h0[static_cast<std::size_t>(j)] > 0) cm.order.push_back(j);
    }
    cm.uStart = {st[0] - u[0] * kSGap, st[1] - u[1] * kSGap};
    cm.lStart = {st[0] + u[0] * kSGap, st[1] + u[1] * kSGap};
    m.cranes.push_back(std::move(cm));
  }
  return m;
}

Pt slot_world(const PortModel& m, int si, int j) {
  const auto& sh = m.ships[static_cast<std::size_t>(si)];
  const Slot l = slot_local(*sh.src, j);
  return to_world(nm(*sh.berth, "x"), nm(*sh.berth, "z"), nm(*sh.berth, "heading"), l.lx, l.lz);
}
double port_clock(double cycT, double nightLeft) { return nightLeft > 0 ? kDayS + (kNightS - nightLeft) : js::min(kDayS, cycT); }

ShipS ship_state(const PortModel& m, int i, double t) {
  const auto& sh = m.ships[static_cast<std::size_t>(i)];
  const Json& sc = (*m.src)["schedule"];
  const double P = nm(sc, "periodSec"), sail = nm(sc, "sailSec"), st = nm(sc, "settleSec"), dwell = nm(*sh.src, "dwell");
  const double s = mod(t - nm(*sh.src, "arriveAt"), P), L = sh.route.len;
  const int total = static_cast<int>(std::floor(dwell / m.T));
  const Json& b = *sh.berth;
  const double bh = nm(b, "heading");
  const auto blend = [&](double dist, double tang) { return lerp_angle(bh, tang, ease((dist - sh.hold) / 100)); };
  ShipS base{"away", nm(b, "x"), nm(b, "z"), bh, false, false, 0, 0, 0};
  if (s < sail) {
    const double u = s / sail, d = L * (1 - (1 - u) * (1 - u));
    const PathPt p = path_at(sh.route, d);
    base.phase = "arriving"; base.present = true; base.x = p.x; base.z = p.z; base.heading = blend(L - d, p.hdg);
    return base;
  }
  if (s < sail + st) {
    base.phase = "settling"; base.present = true; base.docked = true; base.gang = ease((s - sail) / st);
    return base;
  }
  if (s < sail + st + dwell) {
    base.phase = "working"; base.present = true; base.docked = true; base.gang = 1; base.tWork = s - sail - st;
    base.cycles = static_cast<int>(std::floor((s - sail - st) / m.T));
    return base;
  }
  if (s < sail + 2 * st + dwell) {
    base.phase = "unmooring"; base.present = true; base.docked = true; base.gang = 1 - ease((s - sail - st - dwell) / st); base.cycles = total;
    return base;
  }
  if (s < 2 * sail + 2 * st + dwell) {
    const double u = (s - sail - 2 * st - dwell) / sail, d = L * u * u;
    const PathPt p = path_at(sh.route, L - d);
    base.phase = "leaving"; base.present = true; base.x = p.x; base.z = p.z; base.heading = blend(d, p.hdg + 180); base.cycles = total;
    return base;
  }
  base.cycles = total;
  return base;
}
Pt docked_span(const PortModel& m, int i) {
  const Json& sc = (*m.src)["schedule"];
  const auto& sh = m.ships[static_cast<std::size_t>(i)];
  const double a = nm(*sh.src, "arriveAt") + nm(sc, "sailSec");
  return {a, a + 2 * nm(sc, "settleSec") + nm(*sh.src, "dwell")};
}

SwapState state_after(PortModel& m, int ci, int n) {
  auto& c = m.cranes[static_cast<std::size_t>(ci)];
  const auto& sh = m.ships[static_cast<std::size_t>(c.ship)];
  if (!c.cache || c.cache->n > n) {
    CraneCache cc;
    for (const auto& a : sh.id0) cc.tops.push_back(a.empty() ? -1 : a.back());
    cc.s = c.swap.id0;
    c.cache = std::move(cc);
  }
  auto& cur = *c.cache;
  const int L = static_cast<int>(c.order.size());
  while (cur.n < n && L) {
    const auto k = static_cast<std::size_t>(c.order[static_cast<std::size_t>(cur.n % L)]);
    const int x = cur.tops[k];
    cur.tops[k] = cur.s;
    cur.s = x;
    cur.n++;
  }
  if (!L) cur.n = n;
  return {cur.tops, cur.s};
}

CraneFrame crane_frame(PortModel& m, int ci, int n, double f, bool active) {
  const auto& c = m.cranes[static_cast<std::size_t>(ci)];
  const auto& sh = m.ships[static_cast<std::size_t>(c.ship)];
  const Json& o = *c.src;
  const double ox = nm(o, "x"), oz = nm(o, "z");
  const double k = m.T / K.base, F = f / k;
  const int L = static_cast<int>(c.order.size());
  const SwapState state = state_after(m, ci, n);
  const std::vector<int> tops0 = state.tops;
  const int s0 = state.s;
  const double deckY = nm(*m.src, "deckY"), hover = deckY + 20, truckTop = deckY + 1.5 + kContHgt;
  struct RS { double s, r; };
  const auto rail_of = [&](int j) -> RS {
    const Pt w = slot_world(m, c.ship, j);
    return {(w[0] - ox) * c.rail[0] + (w[1] - oz) * c.rail[1], (w[0] - ox) * c.boom[0] + (w[1] - oz) * c.boom[1]};
  };
  const auto top_y = [&](int j) { return nm(*m.src, "waterY") + kFreeboard + sh.h0[static_cast<std::size_t>(j)] * kContHgt; };
  const auto idle = [&](int j) -> CraneFrame {
    const RS q = rail_of(j);
    const PathPt u0 = path_at(truck_path(c, c.uStart, q.s), 0), l0 = path_at(truck_path(c, c.lStart, q.s), 0);
    return {false, q.s, q.r, hover, -1, j, false, tops0, s0, veh(u0, -1, false), veh(l0, -1, false)};
  };
  if (!L) return idle(0);
  if (!active) return idle(c.order[0]);
  const int j = c.order[static_cast<std::size_t>(n % L)], jp = c.order[static_cast<std::size_t>((n + L - 1) % L)];
  const RS q = rail_of(j), qp = n == 0 ? q : rail_of(jp);
  const int X = tops0[static_cast<std::size_t>(j)], Y = s0;
  const double sU = q.s, sL = q.s + js::sign(js::orv(c.sJ - q.s, 1)) * kLOffset, sLp = qp.s + js::sign(js::orv(c.sJ - qp.s, 1)) * kLOffset;
  const Path pU = truck_path(c, c.uStart, sU), pL = truck_path(c, c.lStart, sL), pLp = truck_path(c, c.lStart, sLp);
  double sc = q.s, r = q.r, y = hover;
  int carry = -1;
  if (F < K.gantry) { const double w = ease(F / K.gantry); sc = lerp(qp.s, q.s, w); r = lerp(qp.r, q.r, w); }
  else if (F < K.lowered) { y = lerp(hover, top_y(j), ease((F - K.gantry) / (K.lowered - K.gantry))); }
  else if (F < K.lock) y = top_y(j);
  else if (F < K.lifted) { y = lerp(top_y(j), hover, ease((F - K.lock) / (K.lifted - K.lock))); carry = X; }
  else if (F < K.lane) { r = lerp(q.r, 0, ease((F - K.lifted) / (K.lane - K.lifted))); carry = X; }
  else if (F < K.onTruck) { r = 0; y = lerp(hover, truckTop, ease((F - K.lane) / (K.onTruck - K.lane))); carry = X; }
  else if (F < K.release) { r = 0; y = truckTop; carry = X; }
  else if (F < K.up) { r = 0; y = lerp(truckTop, hover, ease((F - K.release) / (K.up - K.release))); }
  else if (F < K.toL) { r = 0; sc = lerp(sU, sL, ease((F - K.up) / (K.toL - K.up))); }
  else if (F < K.downL) { r = 0; sc = sL; y = lerp(hover, truckTop, ease((F - K.toL) / (K.downL - K.toL))); }
  else if (F < K.lockL) { r = 0; sc = sL; y = truckTop; }
  else if (F < K.upL) { r = 0; sc = sL; y = lerp(truckTop, hover, ease((F - K.lockL) / (K.upL - K.lockL))); carry = Y; }
  else if (F < K.back) { const double w = ease((F - K.upL) / (K.back - K.upL)); sc = lerp(sL, q.s, w); r = lerp(0, q.r, w); carry = Y; }
  else if (F < K.place) { y = lerp(hover, top_y(j), ease((F - K.back) / (K.place - K.back))); carry = Y; }
  else if (F < K.done) { y = top_y(j); carry = Y; }
  else { y = lerp(top_y(j), hover, ease((F - K.done) / (K.rest - K.done))); }
  if (F >= K.done) { sc = q.s; r = q.r; }
  // 트럭 U: 28 에 칸 아래 도착, 40 에 출발해 교환 지점으로 돌아가 X 를 내려놓는다
  const double sec = F, vF = kTruckV * k, dU = pU.len / vF, dep = js::max(0, 28 - dU);
  Veh u{};
  if (sec < dep) u = veh(path_at(pU, 0), -1, false);
  else if (sec < 28) u = veh(path_at(pU, (sec - dep) * vF), -1, true);
  else if (sec < 40) u = veh(path_at(pU, pU.len), sec >= K.release ? X : -1, false);
  else if (sec < 40 + dU) u = veh(path_at(pU, pU.len - (sec - 40) * vF), X, true);
  else u = veh(path_at(pU, 0), -1, false);
  const double dropAt = 40 + dU;
  // 트럭 L: 직전 레인 위치에서 교환 지점으로 가 22 에 s 를 싣고 곧 칸 쪽으로 간다
  const double dLp = pLp.len / vF, dL = pL.len / vF, depL = js::max(0, 22 - dLp);
  Veh l{};
  if (sec < depL) l = veh(path_at(pLp, pLp.len), -1, false);
  else if (sec < 22) l = veh(path_at(pLp, pLp.len - (sec - depL) * vF), -1, true);
  else if (sec < 24) l = veh(path_at(pL, 0), Y, false);
  else if (sec < 24 + dL) l = veh(path_at(pL, (sec - 24) * vF), Y, true);
  else l = veh(path_at(pL, pL.len), sec < K.lockL ? Y : -1, false);
  const bool afterSwap = F >= K.done;
  std::vector<int> tops = afterSwap ? state_after(m, ci, n + 1).tops : tops0;
  const int swapId = F < 22 ? Y : F < dropAt ? -1 : X;
  const bool slotHidden = F >= K.lock && F < K.done;
  return {true, sc, r, y, carry, j, slotHidden, std::move(tops), swapId, u, l};
}
CraneFrame crane_at_clock(PortModel& m, int ci, double t) {
  const auto& c = m.cranes[static_cast<std::size_t>(ci)];
  const ShipS st = ship_state(m, c.ship, t);
  const bool active = st.phase == "working";
  const int nn = active ? static_cast<int>(std::floor(st.tWork / m.T)) : st.cycles;
  return crane_frame(m, ci, nn, active ? st.tWork - nn * m.T : 0, active);
}
}  // namespace prism::city::port
