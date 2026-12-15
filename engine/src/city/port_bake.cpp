// city/gen/port-bake.ts 이식.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "prism/city/bytes.hpp"
#include "prism/city/js.hpp"
#include "prism/city/port.hpp"

namespace prism::city {
namespace {
constexpr double kPortEps = 1e-6, kWall = 0.35;
using Iv = std::pair<double, double>;

std::vector<Iv> sub(double lo, double hi, const std::vector<Iv>& cut) {
  std::vector<Iv> parts{{lo, hi}};
  for (const auto& [a, b] : cut) {
    std::vector<Iv> next;
    for (const auto& [p, q] : parts) {
      if (b <= p + kPortEps || a >= q - kPortEps) { next.emplace_back(p, q); continue; }
      if (a > p + kPortEps) next.emplace_back(p, a);
      if (b < q - kPortEps) next.emplace_back(b, q);
    }
    parts = std::move(next);
  }
  std::vector<Iv> out;
  for (const auto& iv : parts)
    if (iv.second - iv.first > 0.05) out.push_back(iv);
  return out;
}
Json nums(std::initializer_list<double> v) { return Json::numbers(v.begin(), v.end()); }
Json aabb(const std::string& owner, double x0, double z0, double x1, double z1, double y0, double y1) {
  Json s = Json::object();
  s.set("t", "aabb"); s.set("x0", rnd(x0)); s.set("z0", rnd(z0)); s.set("x1", rnd(x1)); s.set("z1", rnd(z1));
  Json c = Json::object();
  c.set("owner", owner); c.set("shape", std::move(s)); c.set("y0", rnd(y0)); c.set("y1", rnd(y1)); c.set("required", true);
  return c;
}
double n(const Json& j, std::string_view k) { return j[k].as_num(); }
PortEdge rect_of(const Json& r) { return {n(r, "x0"), n(r, "z0"), n(r, "x1"), n(r, "z1")}; }
}  // namespace

std::vector<PortEdge> port_edges(const std::vector<PortEdge>& rects) {
  std::vector<PortEdge> out;
  for (std::size_t ri = 0; ri < rects.size(); ++ri) {
    const auto& r = rects[ri];
    std::vector<Iv> north, south, west, east;
    for (std::size_t qi = 0; qi < rects.size(); ++qi) {
      if (qi == ri) continue;
      const auto& q = rects[qi];
      // r = [x0,z0,x1,z1]
      if ((q[1] < r[1] - kPortEps && q[3] > r[1] - kPortEps) || std::fabs(q[3] - r[1]) < kPortEps) {
        if (q[1] <= r[1] + kPortEps && q[3] >= r[1] - kPortEps) north.emplace_back(js::max(r[0], q[0]), js::min(r[2], q[2]));
      }
      if (q[1] <= r[3] + kPortEps && q[3] > r[3] + kPortEps) south.emplace_back(js::max(r[0], q[0]), js::min(r[2], q[2]));
      if (q[0] <= r[0] + kPortEps && q[2] >= r[0] - kPortEps && (q[0] < r[0] - kPortEps || std::fabs(q[2] - r[0]) < kPortEps)) west.emplace_back(js::max(r[1], q[1]), js::min(r[3], q[3]));
      if (q[0] <= r[2] + kPortEps && q[2] > r[2] + kPortEps) east.emplace_back(js::max(r[1], q[1]), js::min(r[3], q[3]));
    }
    for (const auto& [a, b] : sub(r[0], r[2], north)) out.push_back({a, r[1], b, r[1]});
    for (const auto& [a, b] : sub(r[0], r[2], south)) out.push_back({a, r[3], b, r[3]});
    for (const auto& [a, b] : sub(r[1], r[3], west)) out.push_back({r[0], a, r[0], b});
    for (const auto& [a, b] : sub(r[1], r[3], east)) out.push_back({r[2], a, r[2], b});
  }
  return out;
}

std::optional<Json> bake_port(const Json& source, const Terrain& terrain) {
  const Json& port = source["facilities"]["port"];
  if (!port.is_obj()) return std::nullopt;
  const double dy = n(port, "deckY");
  struct Deck { std::string id; double ax, az, bx, bz, hw, h0, h1; };
  std::vector<Deck> decks;
  Json colliders = Json::array();
  std::vector<PortEdge> rects;
  for (const auto& r : port["platforms"].arr()) {
    const auto e = rect_of(r);
    rects.push_back(e);
    const double w = e[2] - e[0], d = e[3] - e[1], cx = (e[0] + e[2]) / 2, cz = (e[1] + e[3]) / 2;
    const std::string id = "port:" + r["id"].as_str();
    if (w >= d) decks.push_back({id, e[0], cz, e[2], cz, d / 2, dy, dy});
    else decks.push_back({id, cx, e[1], cx, e[3], w / 2, dy, dy});
  }
  // 진입 도로: 첫 점은 도로 지면, 정문(마지막 점)에서 상판 높이
  const auto& ap = port["access"]["pts"].arr();
  std::vector<double> cum{0};
  for (std::size_t i = 1; i < ap.size(); ++i) cum.push_back(cum[i - 1] + js::hypot(ap[i][0].as_num() - ap[i - 1][0].as_num(), ap[i][1].as_num() - ap[i - 1][1].as_num()));
  const double y0 = sample_bilinear(terrain, ap[0][0].as_num(), ap[0][1].as_num()), total = js::orv(cum.back(), 1);
  std::vector<std::array<double, 3>> pts;
  for (std::size_t i = 0; i < ap.size(); ++i) pts.push_back({ap[i][0].as_num(), ap[i][1].as_num(), rnd(y0 + (dy - y0) * (cum[i] / total))});
  const double aw = n(port["access"], "width");
  for (std::size_t i = 0; i + 1 < pts.size(); ++i)
    decks.push_back({"port:access#" + std::to_string(i), pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], aw / 2, pts[i][2], pts[i + 1][2]});
  // 외곽 변 → 울타리. 정문 개구는 비우고 차단기 충돌체로 막는다
  const Json& g = port["gate"];
  const double gx = n(g, "x"), gz = n(g, "z"), gw = n(g, "width");
  const PortEdge gap{gx - gw / 2, gz, gx + gw / 2, gz};
  std::vector<PortEdge> edges;
  for (const auto& e : port_edges(rects)) {
    if (std::fabs(e[1] - gz) < kPortEps && std::fabs(e[3] - gz) < kPortEps && e[0] < gap[2] && e[2] > gap[0]) {
      if (e[0] < gap[0] - kPortEps) edges.push_back({e[0], e[1], gap[0], e[3]});
      if (e[2] > gap[2] + kPortEps) edges.push_back({gap[2], e[1], e[2], e[3]});
    } else edges.push_back(e);
  }
  const double lo = n(port, "baseY"), hi = dy + 4;
  for (std::size_t i = 0; i < edges.size(); ++i) {
    const auto& e = edges[i];
    colliders.push(aabb("port:edge:" + std::to_string(i), js::min(e[0], e[2]) - kWall, js::min(e[1], e[3]) - kWall, js::max(e[0], e[2]) + kWall, js::max(e[1], e[3]) + kWall, lo, hi));
  }
  colliders.push(aabb("port:gate", gap[0], gz - kWall, gap[2], gz + kWall, lo, hi));
  for (const auto& b : port["buildings"].arr())
    colliders.push(aabb("port:bld:" + b["id"].as_str(), n(b, "x0"), n(b, "z0"), n(b, "x1"), n(b, "z1"), dy - 0.5, dy + n(b, "h")));
  for (const auto& bl : port["yard"]["blocks"].arr())
    colliders.push(aabb("port:yard:" + bl["id"].as_str(), n(bl, "x0"), n(bl, "z0"), n(bl, "x0") + n(bl, "cols") * 12, n(bl, "z0") + n(bl, "rows") * 2.4, dy - 0.5, dy + n(bl, "maxTiers") * 2.6));
  // 안벽 길이 = 정문 선(북변)을 뺀 외곽 변 길이 합
  double quay = 0;
  for (const auto& e : edges)
    if (!(std::fabs(e[1] - e[3]) < kPortEps && std::fabs(e[1] - gz) < kPortEps)) quay = quay + js::hypot(e[2] - e[0], e[3] - e[1]);

  Json out = Json::object();
  out.set("source", port);
  Json dj = Json::array();
  for (const auto& d : decks) {
    Json o = Json::object();
    o.set("id", d.id); o.set("ax", rnd(d.ax)); o.set("az", rnd(d.az)); o.set("bx", rnd(d.bx)); o.set("bz", rnd(d.bz));
    o.set("hw", rnd(d.hw)); o.set("h0", rnd(d.h0)); o.set("h1", rnd(d.h1));
    dj.push(std::move(o));
  }
  out.set("decks", std::move(dj));
  Json acc = Json::object();
  Json pj = Json::array();
  for (const auto& p : pts) pj.push(nums({p[0], p[1], p[2]}));
  acc.set("pts", std::move(pj));
  acc.set("width", aw);
  out.set("access", std::move(acc));
  Json ej = Json::array();
  for (const auto& e : edges) ej.push(nums({rnd(e[0]), rnd(e[1]), rnd(e[2]), rnd(e[3])}));
  out.set("edges", std::move(ej));
  out.set("gateGap", nums({rnd(gap[0]), rnd(gap[1]), rnd(gap[2]), rnd(gap[3])}));
  out.set("colliders", std::move(colliders));
  Json cj = Json::array();
  for (const auto& r : rects) cj.push(nums({r[0], r[1], r[2], r[3]}));
  out.set("controlled", std::move(cj));
  out.set("quayLength", rnd(quay));
  return out;
}
}  // namespace prism::city
