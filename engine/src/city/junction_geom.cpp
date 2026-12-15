#include <algorithm>
#include <cmath>
#include <set>

#include "prism/city/junctions.hpp"

namespace prism::city {
namespace {
constexpr double kMinTrim = 0.5;
constexpr int kBezM = 8;
double radius_of(const std::string& c) { return c == "local" ? 6 : c == "collector" ? 8 : c == "expressway" ? 15 : 12; }
P2 Pn(const Arm& a) { return {-a.uz, a.ux}; }
double y_at(const RoadGeo& r, const Arm& a, double t) { return point_at(r, js::min(js::max(a.sNode + a.dir * t, 0), r.length)).y; }
P2 edge(const Arm& a, int side, double t) {
  const P2 p = Pn(a);
  const double w = side == 1 ? a.wP : -a.wM;
  return {a.ox + w * p[0] + t * a.ux, a.oz + w * p[1] + t * a.uz};
}
enum class CT { Fillet, Miter, Chord, Arc };
struct Corner { CT type; double t1, t2, tau; };

Corner corner_info(const Arm& a, const Arm& b, double phi) {
  const P2 pa = Pn(a), pb = Pn(b);
  const P2 o1{a.ox + a.wP * pa[0], a.oz + a.wP * pa[1]}, o2{b.ox - b.wM * pb[0], b.oz - b.wM * pb[1]};
  const auto hit = line_intersect(o1, {a.ux, a.uz}, o2, {b.ux, b.uz});
  if (std::fabs(phi - js::kPi) < 0.05 || !hit || hit->t < -1 || hit->u < -1 || hit->t > kTMax || hit->u > kTMax) return {CT::Chord, 0, 0, 0};
  const double t1 = js::max(hit->t, 0), t2 = js::max(hit->u, 0);
  if (phi > js::kPi) return {CT::Miter, t1, t2, 0};
  const double r = js::max(radius_of(a.cls), radius_of(b.cls)), tau = js::min(r / jsmath::tan(phi / 2), 1.6 * r);
  return {CT::Fillet, t1, t2, tau};
}
std::vector<V3> bez(const V3& a, const P2& c, const V3& b, int m) {
  std::vector<V3> out;
  for (int j = 1; j <= m; ++j) {
    const double t = static_cast<double>(j) / (m + 1), u = 1 - t;
    out.push_back({u * u * a[0] + 2 * u * t * c[0] + t * t * b[0], a[1] + (b[1] - a[1]) * t, u * u * a[2] + 2 * u * t * c[1] + t * t * b[2]});
  }
  return out;
}
std::vector<V3> lin(const V3& a, const V3& b, int m) {
  std::vector<V3> o;
  for (int j = 1; j <= m; ++j) {
    const double t = static_cast<double>(j) / (m + 1);
    o.push_back({a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t});
  }
  return o;
}
void push_tri(std::vector<double>& out, const V3& a, const V3& b, const V3& c) {
  out.insert(out.end(), {a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2]});
}
void ring_tris(std::vector<double>& out, const std::vector<V3>& outer, const std::vector<V3>& inner, double cx, double cz) {
  auto ang = [&](const V3& v) { return jsmath::atan2(v[2] - cz, v[0] - cx); };
  const double a0 = ang(outer[0]);
  std::vector<double> to;
  {
    double prev = a0;
    for (std::size_t i = 0; i < outer.size(); ++i) {
      double t = ang(outer[i]);
      while (t < prev - 1e-9) t += 2 * js::kPi;
      if (i == 0) t = a0;
      to.push_back(t);
      prev = t;
    }
  }
  std::vector<std::pair<double, std::size_t>> tj;
  for (std::size_t j = 0; j < inner.size(); ++j) {
    double t = ang(inner[j]);
    while (t < a0) t += 2 * js::kPi;
    tj.emplace_back(t, j);
  }
  std::stable_sort(tj.begin(), tj.end(), [](const auto& p, const auto& q) { return p.first < q.first; });
  std::vector<V3> inn;
  std::vector<double> tin;
  for (const auto& [t, j] : tj) { inn.push_back(inner[j]); tin.push_back(t); }
  std::size_t i = 0, j = 0;
  const std::size_t no = outer.size(), ni = inn.size();
  while (i < no || j < ni) {
    const double nextO = i < no ? (i + 1 < no ? to[i + 1] : a0 + 2 * js::kPi) : js::kInf;
    const double nextI = j < ni ? (j + 1 < ni ? tin[j + 1] : a0 + 2 * js::kPi) : js::kInf;
    if (i >= no && j >= ni) break;
    if (i < no && (nextO <= nextI || j >= ni)) { push_tri(out, outer[i], outer[(i + 1) % no], inn[j % ni]); ++i; }
    else { push_tri(out, outer[i % no], inn[(j + 1) % ni], inn[j % ni]); ++j; }
  }
}
void add_crosswalk(JunctionGeom& g, const RoadGeo& r, const Arm& a, double trim) {
  if (a.walkP < 0.01 && a.walkM < 0.01) return;
  const P2 p = Pn(a);
  const double t0 = trim + 0.5, t1 = t0 + scale::kCrosswalkW, stopT = t1 + 1.5;
  auto at = [&](double l, double t) -> V3 {
    const auto q = point_at(r, js::min(js::max(a.sNode + a.dir * t, 0), r.length));
    return {a.ox + l * p[0] + t * a.ux, q.y + 0.015, a.oz + l * p[1] + t * a.uz};
  };
  for (double l = -a.wM + 0.5; l + 0.5 <= a.wP - 0.4; l += 1.0) g.crosswalks.push_back({at(l, t0), at(l + 0.5, t0), at(l + 0.5, t1), at(l, t1)});
  if (a.oneWay && a.dir == 1) return;
  const double lo = a.oneWay ? -a.wM : -a.lM1, hi = a.oneWay ? a.wP : -a.lM0;
  g.stops.push_back({at(lo, stopT), at(hi, stopT), at(hi, stopT + 0.4), at(lo, stopT + 0.4)});
}
}  // namespace

JunctionGeom build_junction(Cluster& cl, const std::vector<RoadGeo>& roads, bool crosswalks) {
  auto& arms = cl.arms;
  const std::size_t n = arms.size();
  JunctionGeom g;
  g.id = cl.id; g.kind = cl.kind; g.layer = cl.layer; g.x = cl.x; g.y = cl.y; g.z = cl.z;
  std::set<int> distinctSet;
  for (const auto& a : arms) distinctSet.insert(a.ri);
  const std::size_t distinct = distinctSet.size();
  const bool round = cl.kind == "roundabout" && n >= 2;
  g.passThrough = !round && (n < 2 || distinct < 2);
  auto sortedOut = [&] {
    g.arms.clear();
    for (const auto& a : arms) g.arms.push_back({a.roadId, a.dir, a.sNode, a.trim});
  };
  auto R = [&](const Arm& a) -> const RoadGeo& { return roads[static_cast<std::size_t>(a.ri)]; };
  if (g.passThrough) {
    for (auto& a : arms) a.trim = 0;
    sortedOut();
    if (cl.kind == "signal" && crosswalks) for (const auto& a : arms) add_crosswalk(g, R(a), a, 0);
    return g;
  }
  double px = 0, pz = 0;
  for (const auto& a : arms) { px += a.ox; pz += a.oz; }
  px /= static_cast<double>(n); pz /= static_cast<double>(n);
  std::vector<double> phis(n);
  for (std::size_t k = 0; k < n; ++k) {
    const auto& nx = arms[(k + 1) % n];
    double d = wrap_pi(nx.angle - arms[k].angle);
    if (d <= 1e-6) d += 2 * js::kPi;
    phis[k] = n == 1 ? 2 * js::kPi : d;
  }
  std::vector<double> need(n, kMinTrim);
  std::vector<Corner> corners;
  double ro = 0;
  if (round) {
    double wmax = 0;
    for (const auto& a : arms) wmax = js::max({wmax, a.wP, a.wM});
    ro = js::max(13, wmax + 4);
    for (std::size_t k = 0; k < n; ++k) {
      const auto& a = arms[k];
      const P2 p = Pn(a);
      double t = 0;
      for (int side : {1, -1}) {
        const double w = side == 1 ? a.wP : -a.wM, wx = a.ox + w * p[0] - cl.x, wz = a.oz + w * p[1] - cl.z, dot = wx * a.ux + wz * a.uz;
        const double disc = dot * dot - (wx * wx + wz * wz) + ro * ro;
        t = js::max(t, disc > 0 ? -dot + std::sqrt(disc) : 0);
      }
      need[k] = js::max(kMinTrim, t);
    }
    corners.assign(n, {CT::Arc, 0, 0, 0});
  } else {
    for (std::size_t k = 0; k < n; ++k) {
      const Corner c = corner_info(arms[k], arms[(k + 1) % n], phis[k]);
      const std::size_t nxi = (k + 1) % n;
      if (c.type == CT::Fillet) { need[k] = js::max(need[k], c.t1 + c.tau); need[nxi] = js::max(need[nxi], c.t2 + c.tau); }
      else if (c.type == CT::Miter) { need[k] = js::max(need[k], c.t1); need[nxi] = js::max(need[nxi], c.t2); }
      corners.push_back(c);
    }
  }
  for (std::size_t k = 0; k < n; ++k) {
    arms[k].trim = js::min(need[k], kTMax);
    if (need[k] > kTMax) g.warnings.push_back("팔 " + arms[k].roadId + " 트림이 상한 " + js::num(kTMax) + "m 를 넘어 잘렸다 (예각)");
  }
  std::vector<V3> A(n), B(n);
  for (std::size_t k = 0; k < n; ++k) {
    const auto& a = arms[k];
    const P2 e1 = edge(a, 1, a.trim), e2 = edge(a, -1, a.trim);
    const double y = y_at(R(a), a, a.trim);
    A[k] = {e1[0], y, e1[1]};
    B[k] = {e2[0], y_at(R(a), a, a.trim), e2[1]};
  }
  std::vector<std::vector<V3>> inner;
  std::vector<std::optional<std::vector<V3>>> outer;
  std::vector<V3> poly3;
  for (std::size_t k = 0; k < n; ++k) {
    const std::size_t nx = (k + 1) % n;
    const auto& a = arms[k];
    const auto& b = arms[nx];
    const Corner& c = corners[k];
    poly3.push_back(B[k]);
    poly3.push_back(A[k]);
    std::vector<V3> inn{A[k], B[nx]};
    std::optional<std::vector<V3>> out;
    const double w1 = a.walkP, w2 = b.walkM;
    const P2 pa = Pn(a), pb = Pn(b);
    const V3 E{A[k][0] + w1 * pa[0], A[k][1], A[k][2] + w1 * pa[1]}, F{B[nx][0] - w2 * pb[0], B[nx][1], B[nx][2] - w2 * pb[1]};
    const bool hasBand = w1 > 0.01 && w2 > 0.01 && n > 1;
    const P2 o1{a.ox + a.wP * pa[0], a.oz + a.wP * pa[1]}, o2{b.ox - b.wM * pb[0], b.oz - b.wM * pb[1]};
    if (c.type == CT::Arc) {
      auto th = [&](const V3& v) { return jsmath::atan2(v[2] - cl.z, v[0] - cl.x); };
      auto ring = [&](const V3& s, const V3& e) {
        const double t0 = th(s);
        double t1 = th(e);
        while (t1 <= t0) t1 += 2 * js::kPi;
        if (t1 - t0 > js::kPi * 1.5) t1 = t0;
        const int m = static_cast<int>(js::max(1, std::ceil((t1 - t0) / 0.18))) - 1;
        const double r0 = js::hypot(s[0] - cl.x, s[2] - cl.z), r1 = js::hypot(e[0] - cl.x, e[2] - cl.z);
        std::vector<V3> o;
        for (int j = 1; j <= m; ++j) {
          const double f = static_cast<double>(j) / (m + 1), angv = t0 + (t1 - t0) * f, r = r0 + (r1 - r0) * f;
          o.push_back({cl.x + r * jsmath::cos(angv), s[1] + (e[1] - s[1]) * f, cl.z + r * jsmath::sin(angv)});
        }
        return o;
      };
      const auto mid = ring(A[k], B[nx]);
      inn = {A[k]};
      inn.insert(inn.end(), mid.begin(), mid.end());
      inn.push_back(B[nx]);
      if (hasBand) {
        const double t0 = th(E);
        double t1 = th(F);
        while (t1 <= t0) t1 += 2 * js::kPi;
        const std::size_t m = mid.size();
        const double r0 = js::hypot(E[0] - cl.x, E[2] - cl.z), r1 = js::hypot(F[0] - cl.x, F[2] - cl.z);
        std::vector<V3> o{E};
        for (std::size_t j = 1; j <= m; ++j) {
          const double f = static_cast<double>(j) / static_cast<double>(m + 1), angv = t0 + (t1 - t0) * f, r = r0 + (r1 - r0) * f;
          o.push_back({cl.x + r * jsmath::cos(angv), mid[j - 1][1], cl.z + r * jsmath::sin(angv)});
        }
        o.push_back(F);
        out = std::move(o);
      }
      poly3.insert(poly3.end(), mid.begin(), mid.end());
    } else if (c.type != CT::Chord && a.trim >= c.t1 - 1e-6 && b.trim >= c.t2 - 1e-6) {
      const P2 C{o1[0] + c.t1 * a.ux, o1[1] + c.t1 * a.uz};
      if (c.type == CT::Fillet) {
        const auto mid = bez(A[k], C, B[nx], kBezM);
        inn = {A[k]};
        inn.insert(inn.end(), mid.begin(), mid.end());
        inn.push_back(B[nx]);
        poly3.insert(poly3.end(), mid.begin(), mid.end());
      } else {
        const double cy = (A[k][1] + B[nx][1]) / 2;
        inn = {A[k], {C[0], cy, C[1]}, B[nx]};
        poly3.push_back(inn[1]);
      }
      if (hasBand) {
        const auto h = line_intersect({o1[0] + w1 * pa[0], o1[1] + w1 * pa[1]}, {a.ux, a.uz}, {o2[0] - w2 * pb[0], o2[1] - w2 * pb[1]}, {b.ux, b.uz});
        if (h && h->t >= 0 && h->u >= 0 && h->t < kTMax * 1.5) {
          const P2 Co{o1[0] + w1 * pa[0] + h->t * a.ux, o1[1] + w1 * pa[1] + h->t * a.uz};
          if (c.type == CT::Fillet) {
            std::vector<V3> o{E};
            const auto bz = bez(E, Co, F, kBezM);
            o.insert(o.end(), bz.begin(), bz.end());
            o.push_back(F);
            out = std::move(o);
          } else out = std::vector<V3>{E, {Co[0], inn[1][1], Co[1]}, F};
        } else {
          std::vector<V3> o{E};
          const auto l = lin(E, F, static_cast<int>(inn.size()) - 2);
          o.insert(o.end(), l.begin(), l.end());
          o.push_back(F);
          out = std::move(o);
        }
      }
    } else if (hasBand) out = std::vector<V3>{E, F};
    inner.push_back(std::move(inn));
    outer.push_back(std::move(out));
  }
  for (const auto& v : poly3) g.polygon.push_back({v[0], v[2]});
  if (std::fabs(signed_area(g.polygon)) < 1e-3) {
    g.warnings.push_back("교차로 다각형 면적이 0");
    g.passThrough = true;
    sortedOut();
    return g;
  }
  for (std::size_t k = 0; k < inner.size(); ++k) {
    const auto& inn = inner[k];
    const auto& o = outer[k];
    if (o && o->size() == inn.size()) g.bands.push_back({inn, *o});
    else if (o) g.bands.push_back({{inn.front(), inn.back()}, {o->front(), o->back()}});
  }
  const double cy = cl.y;
  if (round) {
    const double Ri = ro - 7.5;
    const int ni = static_cast<int>(js::max(24, std::ceil(2 * js::kPi * Ri / 2.5)));
    std::vector<V3> ringv;
    for (int j = 0; j < ni; ++j) {
      const double angv = (2 * js::kPi * j) / ni;
      ringv.push_back({cl.x + Ri * jsmath::cos(angv), cy, cl.z + Ri * jsmath::sin(angv)});
    }
    g.island = Island{cl.x, cl.z, Ri, cy};
    ring_tris(g.pave, poly3, ringv, cl.x, cl.z);
  } else {
    const V3 c{px, cy, pz};
    bool ok = true;
    const double s0 = js::sign(signed_area(g.polygon));
    for (std::size_t i = 0; i < poly3.size() && ok; ++i) {
      const auto& a = poly3[i];
      const auto& b = poly3[(i + 1) % poly3.size()];
      const double ar = ((a[0] - px) * (b[2] - pz) - (b[0] - px) * (a[2] - pz)) / 2;
      if (ar * s0 < -1e-9) ok = false;
    }
    g.fan = ok;
    if (ok) for (std::size_t i = 0; i < poly3.size(); ++i) push_tri(g.pave, c, poly3[i], poly3[(i + 1) % poly3.size()]);
    else {
      const auto idx = triangulate_polygon(g.polygon);
      for (std::size_t i = 0; i + 2 < idx.size(); i += 3)
        push_tri(g.pave, poly3[static_cast<std::size_t>(idx[i])], poly3[static_cast<std::size_t>(idx[i + 1])], poly3[static_cast<std::size_t>(idx[i + 2])]);
    }
  }
  for (const auto& a : arms) g.dyMax = js::max(g.dyMax, std::fabs(a.oy - cl.y));
  if (cl.kind == "signal" && crosswalks) for (const auto& a : arms) add_crosswalk(g, R(a), a, a.trim);
  sortedOut();
  return g;
}
}  // namespace prism::city
