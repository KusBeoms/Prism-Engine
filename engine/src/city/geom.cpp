#include "prism/city/geom.hpp"

namespace prism::city {
namespace {
double kn(const P2& a, const P2& b) { return std::sqrt(js::max(hyp(b[0] - a[0], b[1] - a[1]), 1e-6)); }
double dist_to_chord(const P2& p, const P2& a, const P2& b) {
  const double dx = b[0] - a[0], dz = b[1] - a[1], l2 = dx * dx + dz * dz;
  if (l2 < kEps) return hyp(p[0] - a[0], p[1] - a[1]);
  const double t = clamp(((p[0] - a[0]) * dx + (p[1] - a[1]) * dz) / l2, 0, 1);
  return hyp(p[0] - (a[0] + dx * t), p[1] - (a[1] + dz * t));
}
}  // namespace

P2 cr_point(const P2& p0, const P2& p1, const P2& p2, const P2& p3, double u) {
  const double t0 = 0, t1 = t0 + kn(p0, p1), t2 = t1 + kn(p1, p2), t3 = t2 + kn(p2, p3);
  const double t = t1 + (t2 - t1) * u;
  auto mix = [&](const P2& a, const P2& b, double ta, double tb) -> P2 {
    const double w = (t - ta) / (tb - ta);
    return {a[0] + (b[0] - a[0]) * w, a[1] + (b[1] - a[1]) * w};
  };
  const P2 a1 = mix(p0, p1, t0, t1), a2 = mix(p1, p2, t1, t2), a3 = mix(p2, p3, t2, t3);
  const P2 b1 = mix(a1, a2, t0, t2), b2 = mix(a2, a3, t1, t3);
  return mix(b1, b2, t1, t2);
}

std::vector<P2> flatten_catmull_span(const P2& p0, const P2& p1, const P2& p2, const P2& p3, double max_err, int& budget) {
  std::vector<P2> out{p1};
  auto rec = [&](auto&& self, double ua, double ub, const P2& pa, const P2& pb, int depth) -> void {
    const double um = (ua + ub) / 2;
    const P2 pm = cr_point(p0, p1, p2, p3, um);
    const P2 q1 = cr_point(p0, p1, p2, p3, (ua + um) / 2), q3 = cr_point(p0, p1, p2, p3, (um + ub) / 2);
    const double err = js::max({dist_to_chord(pm, pa, pb), dist_to_chord(q1, pa, pb), dist_to_chord(q3, pa, pb)});
    if ((err > max_err || depth < 2) && depth < 14 && budget > 0) {
      budget--;
      self(self, ua, um, pa, pm, depth + 1);
      self(self, um, ub, pm, pb, depth + 1);
    } else {
      out.push_back(pb);
    }
  };
  rec(rec, 0, 1, p1, p2, 0);
  return out;
}

Dense sample_control_path(const std::vector<P2>& pts, bool catmull, double max_err, double step, double cap) {
  std::vector<std::vector<P2>> spans;
  const int nseg = static_cast<int>(pts.size()) - 1;
  int budget = static_cast<int>(cap * 4);
  for (int i = 0; i < nseg; ++i) {
    const auto ui = static_cast<std::size_t>(i);
    if (!catmull || pts.size() == 2) { spans.push_back({pts[ui], pts[ui + 1]}); continue; }
    const P2 p0 = i > 0 ? pts[ui - 1] : P2{2 * pts[0][0] - pts[1][0], 2 * pts[0][1] - pts[1][1]};
    const P2 p3 = ui + 2 < pts.size() ? pts[ui + 2] : P2{2 * pts[ui + 1][0] - pts[ui][0], 2 * pts[ui + 1][1] - pts[ui][1]};
    spans.push_back(flatten_catmull_span(p0, pts[ui], pts[ui + 1], p3, max_err, budget));
  }
  std::vector<double> lens;
  for (const auto& sp : spans) {
    double l = 0;
    for (std::size_t k = 1; k < sp.size(); ++k) l += hyp(sp[k][0] - sp[k - 1][0], sp[k][1] - sp[k - 1][1]);
    lens.push_back(l);
  }
  double total = 0;
  for (double l : lens) total += l;
  double st = step;
  bool capped = false;
  if (total / st + nseg + 1 > cap) { st = total / js::max(1, cap - nseg - 2); capped = true; }
  Dense d;
  for (int i = 0; i < nseg; ++i) {
    const auto& sp = spans[static_cast<std::size_t>(i)];
    const double L = lens[static_cast<std::size_t>(i)];
    const int m = static_cast<int>(js::max(1, std::ceil(L / st - 1e-9)));
    std::vector<double> cum{0};
    for (std::size_t k = 1; k < sp.size(); ++k) cum.push_back(cum[k - 1] + hyp(sp[k][0] - sp[k - 1][0], sp[k][1] - sp[k - 1][1]));
    std::size_t k = 1;
    if (i == 0) { d.ctrl.push_back(0); d.x.push_back(sp[0][0]); d.z.push_back(sp[0][1]); }
    for (int j = 1; j <= m; ++j) {
      if (j == m) { d.x.push_back(sp.back()[0]); d.z.push_back(sp.back()[1]); continue; }
      const double target = (L * j) / m;
      while (k < sp.size() - 1 && cum[k] < target) ++k;
      const double seg = cum[k] - cum[k - 1], w = seg > kEps ? (target - cum[k - 1]) / seg : 0;
      d.x.push_back(lerp(sp[k - 1][0], sp[k][0], w));
      d.z.push_back(lerp(sp[k - 1][1], sp[k][1], w));
    }
    d.ctrl.push_back(static_cast<int>(d.x.size()) - 1);
  }
  d.n = static_cast<int>(d.x.size());
  d.s.assign(d.x.size(), 0.0);
  for (std::size_t i = 1; i < d.x.size(); ++i) d.s[i] = d.s[i - 1] + hyp(d.x[i] - d.x[i - 1], d.z[i] - d.z[i - 1]);
  d.capped = capped;
  return d;
}

void tangents(const std::vector<double>& x, const std::vector<double>& z, std::vector<double>& tx, std::vector<double>& tz) {
  const std::size_t n = x.size();
  tx.assign(n, 0.0);
  tz.assign(n, 0.0);
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t a = i > 0 ? i - 1 : 0, b = i + 1 < n ? i + 1 : n - 1;
    const double dx = x[b] - x[a], dz = z[b] - z[a], l = js::orv(hyp(dx, dz), 1);
    tx[i] = dx / l;
    tz[i] = dz / l;
  }
}

std::vector<double> curvatures(const std::vector<double>& x, const std::vector<double>& /*z*/, const std::vector<double>& s,
                               const std::vector<double>& tx, const std::vector<double>& tz, double win) {
  const std::size_t n = x.size();
  std::vector<double> k(n, 0.0);
  std::size_t a = 0, b = 0;
  for (std::size_t i = 0; i < n; ++i) {
    while (a < i && s[i] - s[a] > win) ++a;
    if (b < i) b = i;
    while (b < n - 1 && s[b] - s[i] < win) ++b;
    const double ds = s[b] - s[a];
    if (ds < kEps) continue;
    const double ang = wrap_pi(jsmath::atan2(tz[b], tx[b]) - jsmath::atan2(tz[a], tx[a]));
    k[i] = ang / ds;
  }
  return k;
}

std::optional<SegHit> seg_intersect(const P2& a, const P2& b, const P2& c, const P2& d, double tol) {
  const double rx = b[0] - a[0], rz = b[1] - a[1], sx = d[0] - c[0], sz = d[1] - c[1];
  const double den = rx * sz - rz * sx;
  if (std::fabs(den) < 1e-12) return std::nullopt;
  const double qx = c[0] - a[0], qz = c[1] - a[1];
  const double t = (qx * sz - qz * sx) / den, u = (qx * rz - qz * rx) / den;
  if (t < -tol || t > 1 + tol || u < -tol || u > 1 + tol) return std::nullopt;
  return SegHit{t, u, a[0] + rx * t, a[1] + rz * t};
}
std::optional<LineHit> line_intersect(const P2& o1, const P2& d1, const P2& o2, const P2& d2) {
  const double den = d1[0] * d2[1] - d1[1] * d2[0];
  if (std::fabs(den) < 1e-9) return std::nullopt;
  const double qx = o2[0] - o1[0], qz = o2[1] - o1[1];
  return LineHit{(qx * d2[1] - qz * d2[0]) / den, (qx * d1[1] - qz * d1[0]) / den};
}
double signed_area(const std::vector<P2>& p) {
  double a = 0;
  const std::size_t n = p.size();
  for (std::size_t i = 0; i < n; ++i) {
    const P2& q = p[(i + 1) % n];
    a += p[i][0] * q[1] - q[0] * p[i][1];
  }
  return a / 2;
}
bool point_in_polygon(double x, double z, const std::vector<P2>& p) {
  bool inside = false;
  if (p.empty()) return false;
  for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
    const double zi = p[i][1], zj = p[j][1];
    if ((zi > z) != (zj > z) && x < ((p[j][0] - p[i][0]) * (z - zi)) / (zj - zi) + p[i][0]) inside = !inside;
  }
  return inside;
}
P2 polygon_centroid(const std::vector<P2>& p) {
  double a = 0, cx = 0, cz = 0;
  const std::size_t n = p.size();
  for (std::size_t i = 0; i < n; ++i) {
    const P2& q = p[(i + 1) % n];
    const double f = p[i][0] * q[1] - q[0] * p[i][1];
    a += f;
    cx += (p[i][0] + q[0]) * f;
    cz += (p[i][1] + q[1]) * f;
  }
  if (std::fabs(a) < kEps) {
    double mx = 0, mz = 0;
    for (const auto& v : p) { mx += v[0]; mz += v[1]; }
    return {mx / static_cast<double>(n), mz / static_cast<double>(n)};
  }
  return {cx / (3 * a), cz / (3 * a)};
}
double dist_point_seg(double px, double pz, const P2& a, const P2& b) { return dist_to_chord({px, pz}, a, b); }
double dist_to_polyline(double px, double pz, const std::vector<P2>& pts) {
  double m = js::kInf;
  for (std::size_t i = 1; i < pts.size(); ++i) m = js::min(m, dist_to_chord({px, pz}, pts[i - 1], pts[i]));
  return m;
}

std::vector<P2> trim_loops(std::vector<P2> p, bool closed) {
  for (int pass = 0; pass < 64; ++pass) {
    const std::size_t n = p.size();
    const std::size_t segn = closed ? n : (n > 0 ? n - 1 : 0);
    bool found = false;
    for (std::size_t i = 0; i < segn && !found; ++i) {
      for (std::size_t j = i + 2; j < segn; ++j) {
        if (closed && i == 0 && j == segn - 1) continue;
        const auto h = seg_intersect(p[i], p[(i + 1) % n], p[j], p[(j + 1) % n], -1e-9);
        if (!h) continue;
        std::vector<P2> q(p.begin(), p.begin() + static_cast<std::ptrdiff_t>(i + 1));
        q.push_back({h->x, h->z});
        q.insert(q.end(), p.begin() + static_cast<std::ptrdiff_t>(j + 1), p.end());
        p = std::move(q);
        found = true;
        break;
      }
    }
    if (!found) break;
  }
  return p;
}

std::vector<P2> offset_polyline(const std::vector<P2>& pts, double d, double miter) {
  const std::size_t n = pts.size();
  if (n < 2) return pts;
  std::vector<P2> dirs;
  for (std::size_t i = 0; i + 1 < n; ++i) {
    const double dx = pts[i + 1][0] - pts[i][0], dz = pts[i + 1][1] - pts[i][1], l = js::orv(hyp(dx, dz), 1);
    dirs.push_back({dx / l, dz / l});
  }
  std::vector<P2> out{{pts[0][0] - dirs[0][1] * d, pts[0][1] + dirs[0][0] * d}};
  for (std::size_t i = 1; i + 1 < n; ++i) {
    const P2 &a = dirs[i - 1], &b = dirs[i];
    const P2 na{-a[1], a[0]}, nb{-b[1], b[0]};
    const double mx = na[0] + nb[0], mz = na[1] + nb[1], ml = hyp(mx, mz);
    if (ml < 1e-6) { out.push_back({pts[i][0] + na[0] * d, pts[i][1] + na[1] * d}); continue; }
    const double cos_h = ml / 2, k = 1 / cos_h;
    if (k > miter) {
      out.push_back({pts[i][0] + na[0] * d, pts[i][1] + na[1] * d});
      out.push_back({pts[i][0] + nb[0] * d, pts[i][1] + nb[1] * d});
    } else {
      out.push_back({pts[i][0] + (mx / ml) * d * k, pts[i][1] + (mz / ml) * d * k});
    }
  }
  const P2& L = dirs[n - 2];
  out.push_back({pts[n - 1][0] - L[1] * d, pts[n - 1][1] + L[0] * d});
  return trim_loops(std::move(out), false);
}

std::vector<P2> offset_polygon(const std::vector<P2>& poly, double d, double miter) {
  const std::size_t n = poly.size();
  if (n < 3) return {};
  const double sgn = signed_area(poly) >= 0 ? 1 : -1, off = -d * sgn;
  std::vector<P2> out;
  for (std::size_t i = 0; i < n; ++i) {
    const P2 &p = poly[(i + n - 1) % n], &c = poly[i], &q = poly[(i + 1) % n];
    const double ax = c[0] - p[0], az = c[1] - p[1], al = js::orv(hyp(ax, az), 1), bx = q[0] - c[0], bz = q[1] - c[1],
                 bl = js::orv(hyp(bx, bz), 1);
    const P2 na{-az / al, ax / al}, nb{-bz / bl, bx / bl};
    const double mx = na[0] + nb[0], mz = na[1] + nb[1], ml = hyp(mx, mz);
    if (ml < 1e-6) { out.push_back({c[0] + na[0] * off, c[1] + na[1] * off}); continue; }
    const double k = 2 / ml;
    if (k > miter) {
      out.push_back({c[0] + na[0] * off, c[1] + na[1] * off});
      out.push_back({c[0] + nb[0] * off, c[1] + nb[1] * off});
    } else {
      out.push_back({c[0] + (mx / ml) * off * k, c[1] + (mz / ml) * off * k});
    }
  }
  auto res = trim_loops(std::move(out), true);
  return res.size() >= 3 && signed_area(res) * sgn > 0 ? res : std::vector<P2>{};
}

std::vector<int> triangulate_polygon(const std::vector<P2>& poly) {
  const int n = static_cast<int>(poly.size());
  std::vector<int> idx, out;
  if (n < 3) return out;
  for (int i = 0; i < n; ++i) idx.push_back(i);
  const double sgn = signed_area(poly) >= 0 ? 1 : -1;
  auto cross = [&](const P2& a, const P2& b, const P2& c) {
    return ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) * sgn;
  };
  int guard = n * n + 10;
  while (idx.size() > 3 && guard-- > 0) {
    bool cut = false;
    const std::size_t m = idx.size();
    for (std::size_t i = 0; i < m; ++i) {
      const int ia = idx[(i + m - 1) % m], ib = idx[i], ic = idx[(i + 1) % m];
      const P2 &a = poly[static_cast<std::size_t>(ia)], &b = poly[static_cast<std::size_t>(ib)], &c = poly[static_cast<std::size_t>(ic)];
      if (cross(a, b, c) <= 1e-12) continue;
      bool ear = true;
      for (const int j : idx) {
        if (j == ia || j == ib || j == ic) continue;
        const P2& p = poly[static_cast<std::size_t>(j)];
        if (cross(a, b, p) >= -1e-12 && cross(b, c, p) >= -1e-12 && cross(c, a, p) >= -1e-12) { ear = false; break; }
      }
      if (!ear) continue;
      out.insert(out.end(), {ia, ib, ic});
      idx.erase(idx.begin() + static_cast<std::ptrdiff_t>(i));
      cut = true;
      break;
    }
    if (!cut) idx.erase(idx.begin());
  }
  if (idx.size() == 3) out.insert(out.end(), {idx[0], idx[1], idx[2]});
  return out;
}
}  // namespace prism::city
