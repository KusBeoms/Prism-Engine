// city/gen/place-ctx.ts + obb.ts + sight.ts + route.ts 이식.
#include "prism/city/place_ctx.hpp"
#include "prism/city/place_cfg.hpp"

#include <algorithm>

namespace prism::city {
namespace {
constexpr double kRad = js::kPi / 180;
}

// ───────── OBB ─────────
Axes axes_of(double rot) {
  const double c = jsmath::cos(rot * kRad), s = jsmath::sin(rot * kRad);
  return {{c, -s}, {s, c}};
}
P2 to_world(const Obb& o, double lx, double lz) {
  const auto a = axes_of(o.rot);
  return {o.cx + a.ax[0] * lx + a.az[0] * lz, o.cz + a.ax[1] * lx + a.az[1] * lz};
}
P2 to_local(const Obb& o, double x, double z) {
  const auto a = axes_of(o.rot);
  const double dx = x - o.cx, dz = z - o.cz;
  return {dx * a.ax[0] + dz * a.ax[1], dx * a.az[0] + dz * a.az[1]};
}
std::array<P2, 4> corners(const Obb& o) {
  return {to_world(o, -o.hw, -o.hd), to_world(o, o.hw, -o.hd), to_world(o, o.hw, o.hd), to_world(o, -o.hw, o.hd)};
}
std::array<double, 4> aabb_of(const Obb& o) {
  const auto a = axes_of(o.rot);
  const double ex = std::fabs(a.ax[0]) * o.hw + std::fabs(a.az[0]) * o.hd, ez = std::fabs(a.ax[1]) * o.hw + std::fabs(a.az[1]) * o.hd;
  return {o.cx - ex, o.cz - ez, o.cx + ex, o.cz + ez};
}
double dist_to_obb(const Obb& o, double x, double z) {
  const auto l = to_local(o, x, z);
  const double dx = js::max(std::fabs(l[0]) - o.hw, 0), dz = js::max(std::fabs(l[1]) - o.hd, 0);
  return js::hypot(dx, dz);
}
bool obb_overlap(const Obb& a, const Obb& b, double gap) {
  const auto A = axes_of(a.rot), B = axes_of(b.rot);
  const double dx = b.cx - a.cx, dz = b.cz - a.cz;
  for (const P2& ax : {A.ax, A.az, B.ax, B.az}) {
    const double d = std::fabs(dx * ax[0] + dz * ax[1]);
    const double ra = a.hw * std::fabs(A.ax[0] * ax[0] + A.ax[1] * ax[1]) + a.hd * std::fabs(A.az[0] * ax[0] + A.az[1] * ax[1]);
    const double rb = b.hw * std::fabs(B.ax[0] * ax[0] + B.ax[1] * ax[1]) + b.hd * std::fabs(B.az[0] * ax[0] + B.az[1] * ax[1]);
    if (d > ra + rb + gap) return false;
  }
  return true;
}
bool seg_hits_obb(const Obb& o, const P2& a, const P2& b, double gap) {
  const auto p = to_local(o, a[0], a[1]), q = to_local(o, b[0], b[1]);
  const double hw = o.hw + gap, hd = o.hd + gap;
  double t0 = 0, t1 = 1;
  const double dx = q[0] - p[0], dz = q[1] - p[1];
  const std::array<std::array<double, 4>, 2> rows{{{dx, -hw, hw, p[0]}, {dz, -hd, hd, p[1]}}};
  for (const auto& r : rows) {
    const double d = r[0], lo = r[1], hi = r[2], s = r[3];
    if (std::fabs(d) < 1e-12) { if (s < lo || s > hi) return false; continue; }
    double u0 = (lo - s) / d, u1 = (hi - s) / d;
    if (u0 > u1) std::swap(u0, u1);
    t0 = js::max(t0, u0); t1 = js::min(t1, u1);
    if (t0 > t1) return false;
  }
  return true;
}
Json placement_json(const Placement& p) {
  Json o = Json::object();
  o.set("id", p.id); o.set("asset", p.asset); o.set("kind", p.kind);
  o.set("x", p.x); o.set("y", p.y); o.set("z", p.z); o.set("rot", p.rot);
  if (p.scale) o.set("scale", *p.scale);
  o.set("owner", p.owner);
  return o;
}

// ───────── PlaceCtx ─────────
PlaceCtx::PlaceCtx(const CitySource& s, const std::vector<RoadGeo>& rs, const std::vector<JunctionGeom>& js_, const Terrain& t, const PlaceOpts& o, const PlaceCtx* prev)
    : src(s), roads(rs), juncs(js_), terrain(t), opts(o), store(prev ? prev->store : std::make_shared<ObstacleStore>()),
      own_(std::make_shared<ObUnit>()), zr_(prev ? prev->zr_ : std::make_shared<ZoneRaster>()) {
  unit = own_.get();
  bounds = s.bounds;
  box = {js::kInf, js::kInf, -js::kInf, -js::kInf};
  for (const auto& p : bounds) { box[0] = js::min(box[0], p[0]); box[1] = js::min(box[1], p[1]); box[2] = js::max(box[2], p[0]); box[3] = js::max(box[3], p[1]); }
  double mhw = 0;
  for (std::size_t ri = 0; ri < roads.size(); ++ri) {
    const auto& r = roads[ri];
    byId.emplace(r.id, static_cast<int>(ri));
    std::array<double, 4> bb{js::kInf, js::kInf, -js::kInf, -js::kInf};
    for (int i = 0; i < r.n - 1; i += kStride) {
      const int j = std::min(i + kStride, r.n - 1);
      const auto I = static_cast<std::size_t>(i), J = static_cast<std::size_t>(j);
      idx_.insert(js::min(r.x[I], r.x[J]), js::min(r.z[I], r.z[J]), js::max(r.x[I], r.x[J]), js::max(r.z[I], r.z[J]), static_cast<int>(pieces_.size()));
      bb[0] = js::min({bb[0], r.x[I], r.x[J]}); bb[1] = js::min({bb[1], r.z[I], r.z[J]}); bb[2] = js::max({bb[2], r.x[I], r.x[J]}); bb[3] = js::max({bb[3], r.z[I], r.z[J]});
      const auto e = side_edges(r.sec, I * sec::kN, true), f = side_edges(r.sec, I * sec::kN, false);
      mhw = js::max({mhw, e.e5, f.e5});
      const auto g = side_edges(r.sec, J * sec::kN, true), h = side_edges(r.sec, J * sec::kN, false);
      const double dx = r.x[J] - r.x[I], dz = r.z[J] - r.z[I];
      const double l2 = dx * dx + dz * dz;
      pieces_.push_back({r.x[I] + dx / 2, r.z[I] + dz / 2, std::sqrt(l2) / 2 + js::max({e.e5, f.e5, g.e5, h.e5}), r.x[I], r.z[I], dx, dz, l2, static_cast<int>(ri), i, j});
    }
    roadBox.push_back(bb);
  }
  maxHW = mhw;
  for (std::size_t k = 0; k < juncs.size(); ++k) {
    const auto& j = juncs[k];
    std::optional<std::vector<P2>> kp;
    if (j.polygon.size() >= 3) { auto off = offset_polygon(j.polygon, kJunctionKeep); kp = off.size() >= 3 ? off : j.polygon; }
    keep.push_back(kp);
    std::vector<P2> lk;
    if (j.polygon.size() >= 3) lk = offset_polygon(j.polygon, kLotKeep);
    if (lk.size() >= 3) lotKeep.emplace_back(lk); else lotKeep.push_back(kp);
    if (kp) {
      double x0 = js::kInf, z0 = js::kInf, x1 = -js::kInf, z1 = -js::kInf;
      for (const auto& p : *kp) { x0 = js::min(x0, p[0]); z0 = js::min(z0, p[1]); x1 = js::max(x1, p[0]); z1 = js::max(z1, p[1]); }
      jIdx_.insert(x0, z0, x1, z1, static_cast<int>(k));
    }
    for (const auto& a : j.arms) {
      const auto ri = road_index(a.roadId);
      if (!ri) continue;
      const bool cw = !j.crosswalks.empty();
      const double ext = cw ? kCrosswalkExt : 0;
      ArmIv iv{*ri, static_cast<int>(k), a.dir, a.sNode, a.trim, a.dir == 1 ? a.sNode : a.sNode - a.trim - ext, a.dir == 1 ? a.sNode + a.trim + ext : a.sNode, cw};
      arms[*ri].push_back(iv);
    }
  }
  for (auto& [ri, l] : arms)
    std::stable_sort(l.begin(), l.end(), [](const ArmIv& a, const ArmIv& b) { const double d = a.s0 - b.s0; return d != 0 ? d < 0 : a.j < b.j; });
}

int PlaceCtx::zone_at(double x, double z) const {
  constexpr double C = 2;
  auto& zr = *zr_;
  if (!zr.built) {
    const double x0 = box[0], z0 = box[1];
    const int cols = static_cast<int>(std::ceil((box[2] - x0) / C)) + 1, rows = static_cast<int>(std::ceil((box[3] - z0) / C)) + 1;
    zr.v.assign(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows), -1);
    for (std::size_t k = 0; k < src.zones.size(); ++k) {
      const auto& poly = src.zones[k].poly;
      if (poly.size() < 3) continue;
      double a = js::kInf, b = js::kInf, c = -js::kInf, d = -js::kInf;
      for (const auto& q : poly) { a = js::min(a, q[0]); b = js::min(b, q[1]); c = js::max(c, q[0]); d = js::max(d, q[1]); }
      const int i0 = static_cast<int>(js::max(0, std::floor((a - x0) / C))), i1 = static_cast<int>(js::min(cols - 1, std::ceil((c - x0) / C)));
      const int j0 = static_cast<int>(js::max(0, std::floor((b - z0) / C))), j1 = static_cast<int>(js::min(rows - 1, std::ceil((d - z0) / C)));
      for (int jj = j0; jj <= j1; ++jj)
        for (int ii = i0; ii <= i1; ++ii)
          if (point_in_polygon(x0 + ii * C, z0 + jj * C, poly)) zr.v[static_cast<std::size_t>(jj * cols + ii)] = static_cast<std::int16_t>(k);
    }
    zr.cols = cols;
    zr.built = true;
  }
  const double i = js::round((x - box[0]) / 2), j = js::round((z - box[1]) / 2);
  if (i < 0 || j < 0 || i >= zr.cols) return -1;
  const double k = j * zr.cols + i;
  if (k >= static_cast<double>(zr.v.size())) return -1;
  return zr.v[static_cast<std::size_t>(k)];
}
bool PlaceCtx::buildable_at(double x, double z) const {
  const int k = zone_at(x, z);
  return k >= 0 && buildable(src.zones[static_cast<std::size_t>(k)].use);
}
bool PlaceCtx::in_bounds(double x, double z) const {
  return x >= box[0] && x <= box[2] && z >= box[1] && z <= box[3] && point_in_polygon(x, z, bounds);
}
Edges PlaceCtx::edges_at(int ri, int i, bool right) const {
  return side_edges(roads[static_cast<std::size_t>(ri)].sec, static_cast<std::size_t>(i) * sec::kN, right);
}
std::vector<Hit> PlaceCtx::hits(double x, double z, double rad) const {
  const double R = rad + maxHW + 2;
  read_roads(x, z, rad);
  std::vector<Hit> out;  // 도로마다 하나, 도로 번호 차례
  seenP_.begin(pieces_.size());
  idx_.visit(x - R, z - R, x + R, z + R, [&](int n) {
    const auto& g = pieces_[static_cast<std::size_t>(n)];
    // 아래의 d - rad >= e5 에서 어차피 버려질 먼 조각을 나눗셈 없이 먼저 버린다 (반올림 여유 1 mm)
    const double ex = x - g.mx, ez = z - g.mz, far = rad + g.reach + 1e-3;
    if (ex * ex + ez * ez > far * far || !seenP_.first(n) || g.l2 < 1e-12) return true;
    const double f = js::min(1, js::max(0, ((x - g.x) * g.dx + (z - g.z) * g.dz) / g.l2)), px = g.x + g.dx * f, pz = g.z + g.dz * f;
    const double d = js::hypot(x - px, z - pz);
    const auto cur = std::lower_bound(out.begin(), out.end(), g.ri, [](const Hit& h, int ri) { return h.ri < ri; });
    const bool known = cur != out.end() && cur->ri == g.ri;
    if (known && cur->dist <= d) return true;
    const auto& r = roads[static_cast<std::size_t>(g.ri)];
    const auto I = static_cast<std::size_t>(g.i), J = static_cast<std::size_t>(g.j);
    const double l = std::sqrt(g.l2), lat = ((x - px) * -g.dz + (z - pz) * g.dx) / l;
    const int k = f < 0.5 ? g.i : g.j;
    const auto e = side_edges(r.sec, static_cast<std::size_t>(k) * sec::kN, lat >= 0);
    if (d - rad >= e.e5) return true;
    const Hit h{g.ri, r.s[I] + f * (r.s[J] - r.s[I]), lat >= 0 ? d : -d, d, e.e3, e.e4, e.e5, layer_of(g.ri, k), r.y[I] + (r.y[J] - r.y[I]) * f};
    if (known) *cur = h; else out.insert(cur, h);
    return true;
  });
  return out;
}
std::optional<Hit> PlaceCtx::on_pavement(double x, double z, double rad, int layer) const {
  for (const auto& h : hits(x, z, rad)) if (h.layer == layer && h.dist - rad < h.e3 + kCurbClear) return h;
  return std::nullopt;
}
bool PlaceCtx::under_deck(double x, double z, double y, double h, int layer) const {
  for (const auto& t : hits(x, z, 0)) if (t.layer != layer && t.y > y - 0.2 && t.y - y < h + 0.6) return true;
  return false;
}
int PlaceCtx::in_junction(double x, double z, double extra) const {
  int found = -1;
  read_roads(x, z, extra);
  near_junctions(x - extra, z - extra, x + extra, z + extra, [&](int k) {
    const auto& p = keep[static_cast<std::size_t>(k)];
    if (p && point_in_polygon(x, z, *p)) found = k;
    return found < 0;
  });
  return found;
}
int PlaceCtx::in_junction_lot(double x, double z) const {
  int found = -1;
  read_roads(x, z, 0);
  near_junctions(x, z, x, z, [&](int k) {
    const auto& p = lotKeep[static_cast<std::size_t>(k)];
    if (p && point_in_polygon(x, z, *p)) found = k;
    return found < 0;
  });
  return found;
}
std::vector<int> PlaceCtx::junctions_near(double x, double z, double r) const {
  std::vector<int> out;
  read_roads(x, z, r);
  near_junctions(x - r, z - r, x + r, z + r, [&](int k) { out.push_back(k); return true; });
  return out;
}
int PlaceCtx::junction_near(double x, double z, double r) const {
  int found = -1;
  read_roads(x, z, r);
  near_junctions(x - r, z - r, x + r, z + r, [&](int k) {
    const auto& p = keep[static_cast<std::size_t>(k)];
    if (!p) return true;
    for (const auto& q : *p) if (js::hypot(q[0] - x, q[1] - z) < r) { found = k; return false; }
    if (point_in_polygon(x, z, *p)) found = k;
    return found < 0;
  });
  return found;
}
SiteReport PlaceCtx::site(double cx, double cz, double w, double d, double rot, double maxSlope, double maxAlt) const {
  if (track) {
    const auto b = aabb_of({cx, cz, w / 2 + terrain.cell / 2, d / 2 + terrain.cell / 2, rot});
    read_ground((b[0] + b[2]) / 2, (b[1] + b[3]) / 2, js::max(b[2] - b[0], b[3] - b[1]) / 2 + terrain.cell / 2);
  }
  return site_report(terrain, cx, cz, w, d, rot, maxSlope, maxAlt);
}
std::array<double, 4> ObstacleStore::box(const Obstacle& o) {
  if (o.obb) return aabb_of(*o.obb);
  return {o.cx - o.r, o.cz - o.r, o.cx + o.r, o.cz + o.r};
}
void ObstacleStore::add(ObUnit& u, Obstacle o) {
  const auto b = box(o);
  Slot s{std::move(o), &u, u.obs.empty() ? 0 : list_[static_cast<std::size_t>(u.obs.back())].k + 1};
  int n;
  if (free_.empty()) { n = static_cast<int>(list_.size()); list_.push_back(std::move(s)); }
  else { n = free_.back(); free_.pop_back(); list_[static_cast<std::size_t>(n)] = std::move(s); }
  u.obs.push_back(n);
  idx_.insert_sorted(b[0], b[1], b[2], b[3], n, [&](int p, int q) {
    const auto &P = list_[static_cast<std::size_t>(p)], &Q = list_[static_cast<std::size_t>(q)];
    return P.unit->ord != Q.unit->ord ? P.unit->ord < Q.unit->ord : P.k < Q.k;
  });
}
std::vector<Obstacle> ObstacleStore::take(ObUnit& u) {
  std::vector<Obstacle> out;
  out.reserve(u.obs.size());
  for (const int n : u.obs) {
    auto& s = list_[static_cast<std::size_t>(n)];
    const auto b = box(s.o);
    idx_.remove(b[0], b[1], b[2], b[3], n);
    out.push_back(std::move(s.o));
    free_.push_back(n);
  }
  u.obs.clear();
  return out;
}
void PlaceCtx::remove_owner(const std::string& owner) {
  for (const int n : unit->obs) if (auto& o = store->at(n); o.owner == owner) o.owner.clear();
  if (std::any_of(src.buildings.begin(), src.buildings.end(), [&](const Json& b) { return b.str("id") == owner; })) foreign_owner = true;
}
std::vector<const Obstacle*> PlaceCtx::obstacles(double x, double z, double r, double y0, double y1, std::initializer_list<std::string_view> kinds) const {
  if (track) {
    track->things.mark(x - r, z - r, x + r, z + r);
    if (y0 > -1e9 || y1 < 1e9) track->heights.mark(x - r, z - r, x + r, z + r);
  }
  std::vector<const Obstacle*> out;
  seenO_.begin(store->size());
  store->visit(x - r, z - r, x + r, z + r, [&](int n) {
    if (store->ord(n) > unit->ord || !seenO_.first(n)) return true;
    const auto& o = store->at(n);
    if (o.owner.empty() || o.y1 < y0 || o.y0 > y1) return true;
    if (kinds.size() && std::find(kinds.begin(), kinds.end(), std::string_view(o.kind)) == kinds.end()) return true;
    if (o.obb ? circle_hits_obb(*o.obb, x, z, r) : js::hypot(x - o.cx, z - o.cz) < r + o.r) out.push_back(&o);
    return true;
  });
  return out;
}
const ArmIv* PlaceCtx::arm_hit(int ri, double s0, double s1, double pad) const {
  const auto it = arms.find(ri);
  if (it == arms.end()) return nullptr;
  for (const auto& a : it->second) if (a.s1 + pad > s0 && a.s0 - pad < s1) return &a;
  return nullptr;
}
AtPt PlaceCtx::at(int ri, double s, double lat) const {
  const auto p = point_at(roads[static_cast<std::size_t>(ri)], s);
  return {p.x - p.tz * lat, p.y, p.z + p.tx * lat, p.tx, p.tz};
}

// ───────── 시선 축 ─────────
std::vector<SightAxis> sight_axes_of(const CitySource& src, const std::optional<std::vector<SightAxis>>& override) {
  if (override) return *override;
  std::vector<SightAxis> out;
  for (const auto& a : src.anchors)
    if (a.kind == "base") { SightAxis s; s.id = a.id; s.x = a.x; s.z = a.z; s.y = a.y; out.push_back(s); }
  return out;
}
bool point_blocks(const SightAxis& ax, double eyeY, double x, double z, double top) {
  const double dx = x - ax.x, dz = z - ax.z, dist = js::hypot(dx, dz);
  if (dist < 0.5) return false;
  const double az = jsmath::atan2(dx, -dz), diff = std::fabs(wrap_pi(az - ax.azimuthDeg * kRad));
  return diff <= ax.halfDeg * kRad && (top - eyeY) / dist > jsmath::tan(ax.elevDeg * kRad);
}
std::optional<std::string> sight_block(const PlaceCtx& ctx, const std::vector<SightAxis>& axes, const Obb& o, double top) {
  if (axes.empty()) return std::nullopt;
  const auto A = axes_of(o.rot);
  const int nx = static_cast<int>(js::max(2, std::ceil((o.hw * 2) / 2))), nz = static_cast<int>(js::max(2, std::ceil((o.hd * 2) / 2)));
  for (const auto& a : axes) {
    const double eye = (a.y ? *a.y : ctx.ground_y(a.x, a.z)) + a.eye;
    for (int i = 0; i <= nx; ++i)
      for (int j = 0; j <= nz; ++j) {
        const double lx = -o.hw + (2 * o.hw * i) / nx, lz = -o.hd + (2 * o.hd * j) / nz;
        if (point_blocks(a, eye, o.cx + A.ax[0] * lx + A.az[0] * lz, o.cz + A.ax[1] * lx + A.az[1] * lz, top)) return a.id;
      }
  }
  return std::nullopt;
}
bool tree_blocks(const PlaceCtx& ctx, const std::vector<SightAxis>& axes, double x, double z, double top) {
  for (const auto& a : axes) if (point_blocks(a, (a.y ? *a.y : ctx.ground_y(a.x, a.z)) + a.eye, x, z, top)) return true;
  return false;
}
double sight_cap(const PlaceCtx& ctx, const std::vector<SightAxis>& axes, const Obb& o) {
  double cap = js::kInf;
  if (axes.empty()) return cap;
  const auto A = axes_of(o.rot);
  const int nx = static_cast<int>(js::max(2, std::ceil((o.hw * 2) / 1.5))), nz = static_cast<int>(js::max(2, std::ceil((o.hd * 2) / 1.5)));
  for (const auto& a : axes) {
    const double eye = (a.y ? *a.y : ctx.ground_y(a.x, a.z)) + a.eye, tn = jsmath::tan(a.elevDeg * kRad), hw = a.halfDeg * kRad, az0 = a.azimuthDeg * kRad;
    for (int i = 0; i <= nx; ++i)
      for (int j = 0; j <= nz; ++j) {
        const double lx = -o.hw + (2 * o.hw * i) / nx, lz = -o.hd + (2 * o.hd * j) / nz;
        const double dx = o.cx + A.ax[0] * lx + A.az[0] * lz - a.x, dz = o.cz + A.ax[1] * lx + A.az[1] * lz - a.z, dist = js::hypot(dx, dz);
        if (dist < 0.5 || std::fabs(wrap_pi(jsmath::atan2(dx, -dz) - az0)) > hw) continue;
        const double along = dist * jsmath::cos(wrap_pi(jsmath::atan2(dx, -dz) - az0));
        cap = js::min(cap, eye + along * tn - 0.3);
      }
  }
  return cap;
}

// ───────── 보행 경로 ─────────
std::optional<std::vector<P2>> route_around(const PlaceCtx& ctx, const P2& from, const P2& to, const Obb& own) {
  constexpr double INFL = 1.2, CLEAR = 0.6;
  constexpr std::size_t MAX_NODES = 48;
  const double mx = (from[0] + to[0]) / 2, mz = (from[1] + to[1]) / 2, R = js::hypot(from[0] - to[0], from[1] - to[1]) / 2 + 8;
  std::vector<Obb> bl;
  for (const auto* o : ctx.obstacles(mx, mz, R, -1e9, 1e9, {"building"}))
    if (o->obb && !(std::fabs(o->obb->cx - own.cx) < 1e-6 && std::fabs(o->obb->cz - own.cz) < 1e-6)) bl.push_back(*o->obb);
  const auto free = [&](const P2& a, const P2& b) { for (const auto& o : bl) if (seg_hits_obb(o, a, b, CLEAR)) return false; return true; };
  if (free(from, to)) return std::vector<P2>{};
  std::vector<P2> pts{from, to};
  for (const auto& o : bl) {
    const double cr = jsmath::cos(o.rot * js::kPi / 180), sr = jsmath::sin(o.rot * js::kPi / 180);
    for (const auto& c : std::array<std::array<double, 2>, 4>{{{-1, -1}, {1, -1}, {1, 1}, {-1, 1}}}) {
      const double lx = c[0] * (o.hw + INFL), lz = c[1] * (o.hd + INFL);
      const P2 w{o.cx + cr * lx + sr * lz, o.cz - sr * lx + cr * lz};
      bool blocked = false;
      for (const auto& q : bl) if (seg_hits_obb(q, w, w, 0.2)) { blocked = true; break; }
      if (!blocked) pts.push_back(w);
    }
  }
  if (pts.size() > MAX_NODES) {
    std::vector<P2> rest(pts.begin() + 2, pts.end());
    std::stable_sort(rest.begin(), rest.end(), [&](const P2& a, const P2& b) { return js::hypot(a[0] - mx, a[1] - mz) - js::hypot(b[0] - mx, b[1] - mz) < 0; });
    rest.resize(MAX_NODES - 2);
    pts.resize(2);
    pts.insert(pts.end(), rest.begin(), rest.end());
  }
  const std::size_t n = pts.size();
  std::vector<double> dist(n, js::kInf);
  std::vector<int> prev(n, -1);
  std::vector<bool> done(n, false);
  dist[0] = 0;
  for (std::size_t it = 0; it < n; ++it) {
    int u = -1;
    for (std::size_t i = 0; i < n; ++i) if (!done[i] && (u < 0 || dist[i] < dist[static_cast<std::size_t>(u)])) u = static_cast<int>(i);
    if (u < 0 || dist[static_cast<std::size_t>(u)] == js::kInf) break;
    const auto U = static_cast<std::size_t>(u);
    done[U] = true;
    if (u == 1) break;
    for (std::size_t v = 0; v < n; ++v) {
      if (done[v]) continue;
      const double d = dist[U] + js::hypot(pts[U][0] - pts[v][0], pts[U][1] - pts[v][1]);
      if (d < dist[v] && free(pts[U], pts[v])) { dist[v] = d; prev[v] = u; }
    }
  }
  if (dist[1] == js::kInf) return std::nullopt;
  std::vector<P2> out;
  for (int v = prev[1]; v > 0; v = prev[static_cast<std::size_t>(v)]) out.push_back(pts[static_cast<std::size_t>(v)]);
  std::reverse(out.begin(), out.end());
  return out;
}
std::optional<DoorTarget> door_target(const PlaceCtx& ctx, double x, double z, double reach) {
  std::optional<Hit> best;
  double bd = js::kInf;
  for (const auto& h : ctx.hits(x, z, reach)) {
    const double d = h.dist - h.e5;
    if (h.layer == 0 && h.e4 - h.e3 >= 1.0 && ctx.roads[static_cast<std::size_t>(h.ri)].cls != "expressway" && d < bd) { bd = d; best = h; }
  }
  if (!best) return std::nullopt;
  const bool right = best->lat >= 0;
  const auto p = point_at(ctx.roads[static_cast<std::size_t>(best->ri)], best->s);
  const auto e = side_edges(p.sec.data(), right);
  const double lat = (e.e3 + e.e4) / 2;
  const auto c = ctx.at(best->ri, best->s, right ? lat : -lat);
  return DoorTarget{best->ri, right ? "right" : "left", best->s, c.x, c.z};
}
}  // namespace prism::city
