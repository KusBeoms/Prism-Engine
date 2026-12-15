#include "prism/city/roads.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>

#include "prism/city/bytes.hpp"

namespace prism::city {
namespace {
std::vector<double> box_run(const std::vector<double>& y, int a, int b, int m, bool leftOdd, bool rightOdd, int pl, int pr) {
  std::vector<double> out = y;
  if (m < 1) return out;
  auto Y = [&](int j) { return y[static_cast<std::size_t>(j)]; };
  auto get = [&](int j) -> double {
    if (j < a) { if (leftOdd) return 2 * Y(pl) - Y(std::min(2 * pl - j, b)); return Y(std::min(2 * a - j, b)); }
    if (j > b) { if (rightOdd) return 2 * Y(pr) - Y(std::max(2 * pr - j, a)); return Y(std::max(2 * b - j, a)); }
    return Y(j);
  };
  for (int i = a; i <= b; ++i) {
    double sum = 0;
    for (int j = i - m; j <= i + m; ++j) sum += get(j);
    out[static_cast<std::size_t>(i)] = sum / (2 * m + 1);
  }
  return out;
}
std::vector<std::pair<int, int>> runs(const std::vector<std::uint8_t>& mode, int want) {
  std::vector<std::pair<int, int>> out;
  const int n = static_cast<int>(mode.size());
  int i = 0;
  while (i < n) {
    if (mode[static_cast<std::size_t>(i)] != want) { ++i; continue; }
    int j = i;
    while (j + 1 < n && mode[static_cast<std::size_t>(j + 1)] == want) ++j;
    out.emplace_back(i, j);
    i = j + 1;
  }
  return out;
}
struct GradeViolation { double s, grade; };
std::optional<GradeViolation> grade_violation(const std::vector<double>& s, const std::vector<double>& g, double maxGrade, double tol = 1.02) {
  std::optional<GradeViolation> worst;
  for (std::size_t i = 0; i < g.size(); ++i) {
    const double a = std::fabs(g[i]);
    if (a > maxGrade * tol + 1e-4 && (!worst || a > std::fabs(worst->grade))) worst = GradeViolation{s[i], g[i]};
  }
  return worst;
}
std::vector<double> sec_of(const RoadProfile& p, bool oneWay) {
  std::vector<double> a(sec::kN, 0);
  a[sec::kMed] = oneWay ? 0 : p.median;
  a[sec::kLanesW] = p.lanes * p.laneW;
  a[sec::kLanesN] = p.lanes;
  a[sec::kParkL] = p.parkL; a[sec::kParkR] = p.parkR; a[sec::kShoulder] = p.shoulder; a[sec::kWalk] = p.walk; a[sec::kPlant] = p.plant;
  a[sec::kOneWay] = oneWay ? 1 : 0;
  return a;
}
struct SegsResult { std::vector<SegGeo> segs; std::optional<std::string> err; };
SegsResult resolve_segments(const RoadSource& src, const std::vector<int>& ctrl, int n) {
  std::vector<const RoadSegment*> list;
  RoadSegment whole;
  if (!src.segments.empty()) {
    for (const auto& g : src.segments) list.push_back(&g);
    std::stable_sort(list.begin(), list.end(), [](const RoadSegment* a, const RoadSegment* b) { return a->from < b->from; });
  } else {
    whole.id = src.id + "#0"; whole.from = 0; whole.to = static_cast<int>(src.pts.size()) - 1; whole.layer = 0; whole.kind = "ground";
    list.push_back(&whole);
  }
  SegsResult r;
  int cur = 0;
  const int nc = static_cast<int>(ctrl.size());
  auto push = [&](const std::string& id, int from, int to, const RoadSegment* seg) {
    static const LanesOverride none;
    const RoadProfile p = merge_profile(road_class_defaults(src.cls), src.lanes, seg ? seg->lanes : none);
    const bool one = seg && seg->oneWay ? *seg->oneWay : src.oneWay ? *src.oneWay : false;
    SegGeo g;
    g.id = id; g.i0 = ctrl[static_cast<std::size_t>(from)]; g.i1 = ctrl[static_cast<std::size_t>(to)];
    g.layer = seg ? seg->layer : 0; g.kind = seg ? seg->kind : "ground";
    g.isExplicit = seg && seg->hasHeights;
    if (seg) g.keys = seg->heights;
    g.sec = sec_of(p, one); g.oneWay = one;
    r.segs.push_back(std::move(g));
  };
  for (const RoadSegment* g : list) {
    if (g->from < cur) { r.err = "구간 " + g->id + " 가 앞 구간과 겹친다"; return r; }
    if (g->to >= nc || g->from < 0) { r.err = "구간 " + g->id + " 의 제어점 인덱스가 범위를 벗어났다"; return r; }
    if (g->from > cur) push(src.id + "~gap" + std::to_string(cur), cur, g->from, nullptr);
    push(g->id, g->from, g->to, g == &whole ? (src.segments.empty() ? g : g) : g);
    cur = g->to;
  }
  if (cur < nc - 1) push(src.id + "~gap" + std::to_string(cur), cur, nc - 1, nullptr);
  r.segs.back().i1 = n - 1;
  return r;
}
}  // namespace

double key_y(const std::vector<HeightKey>& keys, double s) {
  if (s <= keys[0].s) return keys[0].y;
  const std::size_t n = keys.size();
  if (s >= keys[n - 1].s) return keys[n - 1].y;
  std::size_t lo = 0, hi = n - 1;
  while (hi - lo > 1) { const std::size_t m = (lo + hi) >> 1; if (keys[m].s <= s) lo = m; else hi = m; }
  const double f = (s - keys[lo].s) / js::orv(keys[hi].s - keys[lo].s, 1);
  return keys[lo].y + (keys[hi].y - keys[lo].y) * f;
}

ProfileResult solve_profile(const ProfileInput& inp) {
  const auto& s = *inp.s;
  const auto& mode = inp.mode;
  const auto& terrainY = inp.terrainY;
  const int n = static_cast<int>(s.size());
  auto S = [&](int i) { return s[static_cast<std::size_t>(i)]; };
  const double ds = n > 1 ? (S(n - 1) - S(0)) / (n - 1) : 1;
  auto win = [&](double w) { return static_cast<int>(js::max(0, js::round(w / 2 / ds))); };
  std::vector<double> y(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) y[static_cast<std::size_t>(i)] = mode[static_cast<std::size_t>(i)] == 1 ? inp.fixedY[static_cast<std::size_t>(i)] : terrainY[static_cast<std::size_t>(i)];
  auto Y = [&](int i) -> double& { return y[static_cast<std::size_t>(i)]; };
  for (auto [a, b] : runs(mode, 1)) {
    if (b - a < 2) continue;
    const int m = std::min(win(inp.curveWin), (b - a) / 2);
    const auto sm = box_run(y, a, b, m, true, true, a, b);
    for (int i = a; i <= b; ++i) Y(i) = sm[static_cast<std::size_t>(i)];
  }
  double limitedLen = 0, earthwork = 0;
  for (auto [a, b] : runs(mode, 0)) {
    const bool hasL = a > 0 && mode[static_cast<std::size_t>(a - 1)] == 1, hasR = b < n - 1 && mode[static_cast<std::size_t>(b + 1)] == 1;
    std::vector<double> u = box_run(terrainY, a, b, win(inp.terrainWin), false, false, a, b);
    auto U = [&](int i) -> double& { return u[static_cast<std::size_t>(i)]; };
    const double len = S(b) - S(a), Lb = js::max(1, js::min(js::max(40, inp.terrainWin), len));
    const double dl = hasL ? Y(a - 1) - U(a) : 0, dr = hasR ? Y(b + 1) - U(b) : 0;
    for (int i = a; i <= b; ++i) U(i) += dl * (1 - smooth01((S(i) - S(a)) / Lb)) + dr * (1 - smooth01((S(b) - S(i)) / Lb));
    const double g = inp.maxGrade * 0.97;
    const std::vector<double> pre = u;
    const int lo = hasL ? a - 1 : a, hi = hasR ? b + 1 : b;
    std::vector<double> w = u;
    auto W = [&](int i) -> double& { return w[static_cast<std::size_t>(i)]; };
    if (hasL) W(a - 1) = Y(a - 1);
    if (hasR) W(b + 1) = Y(b + 1);
    for (int i = lo + 1; i <= b; ++i) W(i) = clamp(W(i), W(i - 1) - g * (S(i) - S(i - 1)), W(i - 1) + g * (S(i) - S(i - 1)));
    for (int i = hi - 1; i >= a; --i) W(i) = clamp(W(i), W(i + 1) - g * (S(i + 1) - S(i)), W(i + 1) + g * (S(i + 1) - S(i)));
    for (int i = a; i <= b; ++i) {
      if (std::fabs(W(i) - pre[static_cast<std::size_t>(i)]) > 1e-6 && i > a) limitedLen += S(i) - S(i - 1);
      U(i) = W(i);
    }
    const int m2 = std::min(win(20), (b - a) / 2);
    if (hasL) U(a - 1) = Y(a - 1);
    if (hasR) U(b + 1) = Y(b + 1);
    u = box_run(u, a, b, m2, hasL, hasR, hasL ? a - 1 : a, hasR ? b + 1 : b);
    for (int i = a; i <= b; ++i) { Y(i) = U(i); earthwork = js::max(earthwork, std::fabs(U(i) - terrainY[static_cast<std::size_t>(i)])); }
  }
  for (auto [a, b] : runs(mode, 2)) {
    const double ya = a > 0 ? Y(a - 1) : b < n - 1 ? Y(b + 1) : Y(a), yb = b < n - 1 ? Y(b + 1) : ya, sa = a > 0 ? S(a - 1) : S(a), sb = b < n - 1 ? S(b + 1) : S(b);
    for (int i = a; i <= b; ++i) Y(i) = sb > sa ? ya + ((yb - ya) * (S(i) - sa)) / (sb - sa) : ya;
  }
  return {std::move(y), earthwork, limitedLen};
}

std::vector<double> grades_of(const std::vector<double>& s, const std::vector<double>& y, int span) {
  const int n = static_cast<int>(s.size());
  std::vector<double> g(s.size());
  for (int i = 0; i < n; ++i) {
    const auto a = static_cast<std::size_t>(std::max(0, i - span)), b = static_cast<std::size_t>(std::min(n - 1, i + span));
    g[static_cast<std::size_t>(i)] = s[b] > s[a] ? (y[b] - y[a]) / (s[b] - s[a]) : 0;
  }
  return g;
}

int kind_code(const std::string& k) { return k == "bridge" ? 1 : k == "tunnel" ? 2 : k == "ramp" ? 3 : 0; }

Edges side_edges(const double* sec, bool right) {
  const bool one = sec[sec::kOneWay] > 0.5;
  const double lanesW = sec[sec::kLanesW];
  const double e0 = one ? 0 : sec[sec::kMed] / 2, e1 = one ? js::max(3.5, lanesW) / 2 : e0 + lanesW;
  const double e2 = e1 + (right ? sec[sec::kParkR] : sec[sec::kParkL]), e3 = e2 + sec[sec::kShoulder], e4 = e3 + sec[sec::kWalk];
  return {e0, e1, e2, e3, e4, e4 + sec[sec::kPlant]};
}

ResolveResult resolve_road(const RoadSource& src, const Terrain& terrain, const BuildOpts& o) {
  ResolveResult res;
  const Dense d = sample_control_path(src.pts, src.curve == "catmull", limits::kCurveMaxErr, o.step, limits::kSamplesPerRoad);
  if (d.capped) res.warnings.push_back({src.id, "sample-cap", "표본 수 상한(" + js::num(limits::kSamplesPerRoad) + ")에 걸려 간격을 늘렸다"});
  const int n = d.n;
  auto rs = resolve_segments(src, d.ctrl, n);
  if (rs.err) { res.rejected = {{src.id, "segment-overlap", *rs.err}}; return res; }
  auto& segs = rs.segs;
  for (auto& g : segs) { g.s0 = d.s[static_cast<std::size_t>(g.i0)]; g.s1 = d.s[static_cast<std::size_t>(g.i1)]; }
  std::vector<std::uint16_t> segIdx(static_cast<std::size_t>(n), 0);
  for (std::size_t k = 0; k < segs.size(); ++k)
    for (int i = segs[k].i0; i <= segs[k].i1; ++i) segIdx[static_cast<std::size_t>(i)] = static_cast<std::uint16_t>(k);
  for (std::size_t k = 1; k < segs.size(); ++k) segIdx[static_cast<std::size_t>(segs[k].i0)] = static_cast<std::uint16_t>(k);
  std::vector<double> tx, tz;
  tangents(d.x, d.z, tx, tz);
  auto kappa = curvatures(d.x, d.z, d.s, tx, tz, 6);
  const RoadProfile& cp = road_class_defaults(src.cls);
  ProfileInput pin;
  pin.s = &d.s;
  pin.mode.assign(static_cast<std::size_t>(n), 0);
  pin.fixedY.assign(static_cast<std::size_t>(n), 0);
  pin.terrainY.assign(static_cast<std::size_t>(n), 0);
  for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) {
    const auto& g = segs[segIdx[i]];
    pin.terrainY[i] = sample_bilinear(terrain, d.x[i], d.z[i]);
    if (g.isExplicit) { pin.mode[i] = 1; pin.fixedY[i] = key_y(g.keys, d.s[i]); }
    else pin.mode[i] = g.kind == "ground" ? 0 : 2;
  }
  pin.maxGrade = cp.maxGrade;
  pin.terrainWin = src.cls == "expressway" ? 80 : (src.cls == "local" || src.cls == "collector") ? 30 : 50;
  pin.curveWin = 16;
  auto prof = solve_profile(pin);
  auto grade = grades_of(d.s, prof.y);
  if (auto gv = grade_violation(d.s, grade, cp.maxGrade))
    res.rejected.push_back({src.id, "grade-exceeded", "종단 경사 " + js::to_fixed(std::fabs(gv->grade) * 100, 1) + "% 가 " + src.cls + " 한도 " +
                                                        js::to_fixed(cp.maxGrade * 100, 0) + "% 를 넘는다 (s=" + js::to_fixed(gv->s, 0) +
                                                        "m). 제어점·높이 키를 조정하거나 우회하라"});
  if (prof.earthwork > o.maxEarthwork)
    res.rejected.push_back({src.id, "earthwork-exceeded", "지형을 따르려면 절토·성토 " + js::to_fixed(prof.earthwork, 1) + "m 가 필요하다 (한도 " +
                                                            js::num(o.maxEarthwork) + "m). 경사 한도 때문에 도로가 지형에서 너무 멀어진다"});
  if (!res.rejected.empty()) return res;
  if (prof.limitedLen > 0)
    res.warnings.push_back({src.id, "grade-limited", "지형 추종 종단을 등급 한도로 " + js::to_fixed(prof.limitedLen, 0) + "m 구간 제한했다 (절토·성토 최대 " +
                                                       js::to_fixed(prof.earthwork, 1) + "m)"});
  std::vector<double> secv(static_cast<std::size_t>(n) * sec::kN);
  auto half = [&](std::size_t k) {
    const auto& a = segs[k - 1];
    const auto& b = segs[k];
    return js::max(0, js::min({o.sectionBlend / 2, (a.s1 - a.s0) / 2, (b.s1 - b.s0) / 2}));
  };
  for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i) {
    const std::size_t k = segIdx[i];
    const auto& g = segs[k];
    const double s = d.s[i];
    const std::vector<double>* base = &g.sec;
    const std::vector<double>* other = nullptr;
    double w = 0;
    if (k > 0 && half(k) > 0 && s < g.s0 + half(k)) {
      other = &segs[k - 1].sec;
      w = smooth01((s - (g.s0 - half(k))) / (2 * half(k)));
      base = other; other = &g.sec;
    } else if (k < segs.size() - 1 && half(k + 1) > 0 && s > g.s1 - half(k + 1)) {
      other = &segs[k + 1].sec;
      w = smooth01((s - (g.s1 - half(k + 1))) / (2 * half(k + 1)));
    }
    for (int f = 0; f < sec::kN; ++f) {
      const auto fi = static_cast<std::size_t>(f);
      double v = (*base)[fi];
      if (other) v = (f == sec::kLanesN || f == sec::kOneWay) ? (w < 0.5 ? (*base)[fi] : (*other)[fi]) : lerp((*base)[fi], (*other)[fi], w);
      secv[i * sec::kN + fi] = v;
    }
  }
  double minR = js::kInf;
  for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i)
    if (std::fabs(kappa[i]) > 1e-6) minR = js::min(minR, 1 / std::fabs(kappa[i]) - side_edges(secv, i * sec::kN, kappa[i] > 0).e3);
  if (minR < 0) res.warnings.push_back({src.id, "tight-curve", "곡률 반경이 포장 반폭보다 작은 곳이 있다 (여유 " + js::to_fixed(minR, 1) + "m). 안쪽 가장자리가 좁게 눌린다"});
  RoadGeo road;
  road.id = src.id; road.cls = src.cls; road.src = &src; road.n = n; road.length = d.s[static_cast<std::size_t>(n - 1)];
  road.s = d.s; road.x = d.x; road.z = d.z; road.y = std::move(prof.y); road.tx = std::move(tx); road.tz = std::move(tz);
  road.grade = std::move(grade); road.kappa = std::move(kappa); road.sec = std::move(secv); road.segIdx = std::move(segIdx);
  road.segs = std::move(segs); road.maxGrade = cp.maxGrade; road.ctrl = d.ctrl; road.limitedLen = prof.limitedLen; road.earthwork = prof.earthwork;
  res.road = std::move(road);
  return res;
}

Loc locate(const RoadGeo& r, double s) {
  const double t = js::min(js::max(s, 0), r.length);
  int lo = 0, hi = r.n - 1;
  while (hi - lo > 1) { const int m = (lo + hi) >> 1; if (r.s[static_cast<std::size_t>(m)] <= t) lo = m; else hi = m; }
  const double span = r.s[static_cast<std::size_t>(hi)] - r.s[static_cast<std::size_t>(lo)];
  return {lo, span > 1e-12 ? (t - r.s[static_cast<std::size_t>(lo)]) / span : 0};
}
PointAt point_at(const RoadGeo& r, double s) {
  const auto [i, f] = locate(r, s);
  const auto I = static_cast<std::size_t>(i), J = static_cast<std::size_t>(std::min(i + 1, r.n - 1));
  double tx = lerp(r.tx[I], r.tx[J], f), tz = lerp(r.tz[I], r.tz[J], f);
  const double l = js::orv(js::hypot(tx, tz), 1);
  tx /= l; tz /= l;
  PointAt p;
  p.sec.resize(sec::kN);
  for (std::size_t k = 0; k < sec::kN; ++k)
    p.sec[k] = (k == sec::kLanesN || k == sec::kOneWay) ? r.sec[(f < 0.5 ? I : J) * sec::kN + k] : lerp(r.sec[I * sec::kN + k], r.sec[J * sec::kN + k], f);
  p.s = js::min(js::max(s, 0), r.length);
  p.x = lerp(r.x[I], r.x[J], f); p.y = lerp(r.y[I], r.y[J], f); p.z = lerp(r.z[I], r.z[J], f);
  p.tx = tx; p.tz = tz;
  p.seg = r.segIdx[f < 0.5 ? I : J];
  return p;
}
std::pair<double, double> half_widths(const RoadGeo& r, int i) {
  const auto o = static_cast<std::size_t>(i) * sec::kN;
  return {side_edges(r.sec, o, false).e5, side_edges(r.sec, o, true).e5};
}
Nearest nearest_on_road(const RoadGeo& r, double x, double z, double s0, double s1) {
  double best = js::kInf, bs = 0;
  const int a = locate(r, s0).i, b = std::min(r.n - 2, locate(r, js::min(s1, r.length)).i);
  for (int ii = a; ii <= b; ++ii) {
    const auto i = static_cast<std::size_t>(ii);
    const double dx = r.x[i + 1] - r.x[i], dz = r.z[i + 1] - r.z[i], l2 = dx * dx + dz * dz;
    const double f = l2 > 1e-12 ? js::min(1, js::max(0, ((x - r.x[i]) * dx + (z - r.z[i]) * dz) / l2)) : 0;
    const double d = js::hypot(x - (r.x[i] + dx * f), z - (r.z[i] + dz * f));
    if (d < best) { best = d; bs = r.s[i] + f * std::sqrt(l2); }
  }
  return {bs, best};
}

std::vector<int> thin_indices(const RoadGeo& r, int a, int b, const ThinTol& tol) {
  std::set<int> must{a, b};
  for (int i = a + 1; i <= b; ++i) {
    const auto I = static_cast<std::size_t>(i);
    if (r.segIdx[I] != r.segIdx[I - 1]) { must.insert(i); must.insert(i - 1); }
    if (r.sec[I * sec::kN + sec::kLanesN] != r.sec[(I - 1) * sec::kN + sec::kLanesN]) must.insert(i);
  }
  for (int c : r.ctrl) if (c > a && c < b) must.insert(c);
  const std::vector<int> marks(must.begin(), must.end());
  std::vector<int> keep;
  auto S = [&](int i) { return r.s[static_cast<std::size_t>(i)]; };
  for (std::size_t m = 0; m < marks.size(); ++m) {
    keep.push_back(marks[m]);
    if (m == marks.size() - 1) break;
    std::vector<std::pair<int, int>> stack{{marks[m], marks[m + 1]}};
    std::vector<int> found;
    while (!stack.empty()) {
      const auto [p, q] = stack.back();
      stack.pop_back();
      if (q - p < 2) continue;
      const double sp = S(p), sq = S(q), span = sq - sp;
      double worst = 0;
      int wk = -1;
      const auto P = static_cast<std::size_t>(p), Q = static_cast<std::size_t>(q);
      for (int k = p + 1; k < q; ++k) {
        const auto K = static_cast<std::size_t>(k);
        const double f = (S(k) - sp) / span;
        double dev = js::max(js::hypot(r.x[K] - lerp(r.x[P], r.x[Q], f), r.z[K] - lerp(r.z[P], r.z[Q], f)) / tol.pos,
                             std::fabs(r.y[K] - lerp(r.y[P], r.y[Q], f)) / tol.y);
        for (std::size_t c = 0; c < sec::kN; ++c)
          if (c != sec::kLanesN && c != sec::kOneWay)
            dev = js::max(dev, std::fabs(r.sec[K * sec::kN + c] - lerp(r.sec[P * sec::kN + c], r.sec[Q * sec::kN + c], f)) / tol.w);
        if (dev > worst) { worst = dev; wk = k; }
      }
      if (span > tol.maxStep && worst <= 1) { wk = static_cast<int>(js::round((p + q) / 2.0)); worst = 2; }
      if (worst > 1 && wk > p && wk < q) { found.push_back(wk); stack.emplace_back(p, wk); stack.emplace_back(wk, q); }
    }
    std::sort(found.begin(), found.end());
    keep.insert(keep.end(), found.begin(), found.end());
  }
  return keep;
}

Json to_compiled_road(const RoadGeo& r, const ThinTol& tol) {
  const auto idx = thin_indices(r, 0, r.n - 1, tol);
  Json samples = Json::array();
  for (int ii : idx) {
    const auto i = static_cast<std::size_t>(ii);
    const auto [hl, hr] = half_widths(r, ii);
    Json o = Json::object();
    o.set("s", rnd(r.s[i])); o.set("x", rnd(r.x[i])); o.set("y", rnd(r.y[i])); o.set("z", rnd(r.z[i]));
    o.set("yaw", rnd(jsmath::atan2(r.tx[i], r.tz[i]), 3)); o.set("hwL", rnd(hl)); o.set("hwR", rnd(hr)); o.set("grade", rnd(r.grade[i], 4));
    samples.push(std::move(o));
  }
  auto nearest = [&](int di) {
    std::size_t lo = 0, hi = idx.size() - 1;
    while (lo < hi) { const std::size_t m = (lo + hi) >> 1; if (idx[m] < di) lo = m + 1; else hi = m; }
    return static_cast<double>(lo);
  };
  Json segs = Json::array();
  for (const auto& g : r.segs) {
    Json o = Json::object();
    o.set("id", g.id); o.set("i0", nearest(g.i0)); o.set("i1", nearest(g.i1)); o.set("layer", g.layer); o.set("kind", g.kind);
    segs.push(std::move(o));
  }
  Json out = Json::object();
  out.set("id", r.id); out.set("cls", r.cls); out.set("curve", r.src->curve); out.set("length", rnd(r.length));
  out.set("samples", std::move(samples)); out.set("segments", std::move(segs));
  return out;
}
}  // namespace prism::city
