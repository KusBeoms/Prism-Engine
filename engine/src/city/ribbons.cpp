#include "prism/city/ribbons.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "prism/city/bytes.hpp"

namespace prism::city {
namespace {
constexpr const char* kSurfaceOrder[] = {"asphalt", "shoulder", "median", "sidewalk", "curb", "marking", "crosswalk", "deck"};
int surface_rank(const std::string& s) {
  for (int i = 0; i < 8; ++i) if (s == kSurfaceOrder[i]) return i;
  return -1;
}
std::vector<V5> clip_axis(const std::vector<V5>& poly, std::size_t axis, double edge, bool keepGE) {
  std::vector<V5> out;
  for (std::size_t i = 0; i < poly.size(); ++i) {
    const V5& a = poly[i];
    const V5& b = poly[(i + 1) % poly.size()];
    const double da = keepGE ? a[axis] - edge : edge - a[axis], db = keepGE ? b[axis] - edge : edge - b[axis];
    if (da >= 0) out.push_back(a);
    if ((da >= 0) != (db >= 0)) {
      const double t = da / (da - db);
      V5 v{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t, a[4] + (b[4] - a[4]) * t};
      v[axis] = edge;
      out.push_back(v);
    }
  }
  return out;
}
}  // namespace

MeshSet::Bucket& MeshSet::bucket(int layer, const char* surface, double cx, double cz) {
  const std::tuple<int, std::string_view, double, double> k{layer, surface, cx, cz};
  const auto it = index_.find(k);
  if (it != index_.end()) return buckets_[it->second];
  index_.emplace(k, buckets_.size());
  buckets_.push_back(Bucket{layer, surface, cx, cz, {}, {}, {}, {}});
  return buckets_.back();
}
double MeshSet::push(Bucket& b, const V5& v, char tag) {
  const auto q = [](double x) { return static_cast<std::int64_t>(js::round(x)); };
  const Key key{{q(v[0] * 100), q(v[1] * 100), q(v[2] * 100), withUv_ ? q(v[3] * 10) : 0, withUv_ ? q(v[4] * 10) : 0}, tag};
  const auto [it, fresh] = b.map.try_emplace(key, static_cast<double>(b.pos.size() / 3));
  if (!fresh) return it->second;
  b.pos.push_back(rnd(v[0])); b.pos.push_back(rnd(v[1])); b.pos.push_back(rnd(v[2]));
  if (withUv_) { b.uv.push_back(rnd(v[3], 1)); b.uv.push_back(rnd(v[4], 1)); }
  nv_++;
  return it->second;
}
void MeshSet::emit(Bucket& b, const V5& a, const V5& c, const V5& d, char tag) {
  const double i0 = push(b, a, tag), i1 = push(b, c, tag), i2 = push(b, d, tag);
  b.idx.push_back(i0); b.idx.push_back(i1); b.idx.push_back(i2);
  nt_++;
}
void MeshSet::tri(int layer, const char* surface, V5 a, V5 b, V5 c, Orient o) {
  if (nv_ > maxVertices_) { overflow = true; return; }
  const double ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
  const double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
  const double dot = o.kind == Orient::Up ? ny : o.kind == Orient::Down ? -ny : nx * o.x + nz * o.z;
  if (std::fabs(dot) < 1e-12) return;
  if (dot < 0) std::swap(b, c);
  const char tag = o.kind == Orient::Up ? 'u' : o.kind == Orient::Down ? 'd' : 's';
  const double cs = chunk_;
  const double x0 = js::min({a[0], b[0], c[0]}), x1 = js::max({a[0], b[0], c[0]}), z0 = js::min({a[2], b[2], c[2]}), z1 = js::max({a[2], b[2], c[2]});
  const double i0 = std::floor(x0 / cs), i1 = std::floor(x1 / cs), j0 = std::floor(z0 / cs), j1 = std::floor(z1 / cs);
  auto wanted = [&](double i, double j) { return !only || only->count({static_cast<int>(i), static_cast<int>(j)}); };
  if (i0 == i1 && j0 == j1 && !wanted(i0, j0)) return;
  if (i0 == i1 && j0 == j1) { emit(bucket(layer, surface, i0, j0), a, b, c, tag); return; }
  for (double i = i0; i <= i1; ++i)
    for (double j = j0; j <= j1; ++j) {
      if (!wanted(i, j)) continue;
      std::vector<V5> poly{a, b, c};
      poly = clip_axis(poly, 0, i * cs, true);
      poly = clip_axis(poly, 0, (i + 1) * cs, false);
      poly = clip_axis(poly, 2, j * cs, true);
      poly = clip_axis(poly, 2, (j + 1) * cs, false);
      if (poly.size() < 3) continue;
      Bucket& bk = bucket(layer, surface, i, j);
      for (std::size_t k = 1; k + 1 < poly.size(); ++k) {
        const double ar = (poly[k][0] - poly[0][0]) * (poly[k + 1][2] - poly[0][2]) - (poly[k + 1][0] - poly[0][0]) * (poly[k][2] - poly[0][2]);
        if (std::fabs(ar) < 1e-9 && std::fabs(poly[k][1] - poly[0][1]) < 1e-9) continue;
        emit(bk, poly[0], poly[k], poly[k + 1], tag);
      }
    }
}
std::vector<MeshSet::View> MeshSet::views() const {
  std::vector<View> out;
  for (const Bucket* b : sorted()) out.push_back({b->layer, b->surface, b->cx, b->cz, b->pos, b->idx});
  return out;
}
std::vector<const MeshSet::Bucket*> MeshSet::sorted() const {
  std::vector<const Bucket*> arr;
  for (const auto& b : buckets_) if (!b.idx.empty()) arr.push_back(&b);
  std::stable_sort(arr.begin(), arr.end(), [](const Bucket* a, const Bucket* b) {
    if (a->layer != b->layer) return a->layer < b->layer;
    const int ra = surface_rank(a->surface), rb = surface_rank(b->surface);
    if (ra != rb) return ra < rb;
    if (a->cx != b->cx) return a->cx < b->cx;
    return a->cz < b->cz;
  });
  return arr;
}
Json MeshSet::chunks() const {
  Json out = Json::array();
  for (const Bucket* b : sorted()) {
    Json o = Json::object();
    o.set("key", js::num(b->cx) + "," + js::num(b->cz));
    o.set("layer", b->layer);
    o.set("surface", b->surface);
    o.set("positions", Json::numbers(b->pos.begin(), b->pos.end()));
    o.set("indices", Json::numbers(b->idx.begin(), b->idx.end()));
    if (withUv_) o.set("uv", Json::numbers(b->uv.begin(), b->uv.end()));
    out.push(std::move(o));
  }
  return out;
}
MeshStats MeshSet::stats() const {
  MeshStats s{nv_, nt_, {}, overflow};
  for (const auto& b : buckets_) if (!b.pos.empty()) s.bySurface[b.surface] += static_cast<double>(b.pos.size() / 3);
  return s;
}

// ───────── 도로 리본 ─────────
namespace {
constexpr double kMarkY = 0.012, kDashLen = 3, kDashPeriod = 9, kDeckT = 0.8;
struct Slice {
  double s, x, y, z, tx, tz;
  std::array<double, sec::kN> sec;
  double kappa;
  int kind, layer;
};
Slice slice_at(const RoadGeo& r, double s) {
  const auto p = point_at(r, s);
  const auto [i, f] = locate(r, s);
  const auto I = static_cast<std::size_t>(i), J = static_cast<std::size_t>(std::min(i + 1, r.n - 1));
  const auto& sg = r.segs[static_cast<std::size_t>(p.seg)];
  return {p.s, p.x, p.y, p.z, p.tx, p.tz, p.sec, lerp(r.kappa[I], r.kappa[J], f), kind_code(sg.kind), sg.layer};
}
std::vector<Slice> piece_slices(const RoadGeo& r, double sa, double sb, const ThinTol& tol) {
  const int ia = locate(r, sa).i, ib = std::min(r.n - 1, locate(r, sb).i + 1);
  std::vector<Slice> out{slice_at(r, sa)};
  for (int k : thin_indices(r, ia, ib, tol)) {
    const double sk = r.s[static_cast<std::size_t>(k)];
    if (sk > sa + 0.2 && sk < sb - 0.2) out.push_back(slice_at(r, sk));
  }
  out.push_back(slice_at(r, sb));
  return out;
}
V5 lat_pt(const Slice& sl, double lat, double dy, double uvu) {
  double l = lat;
  const double k = sl.kappa;
  if (std::fabs(k) > 1e-4) {
    const double lim = 0.8 / std::fabs(k);
    if ((k > 0 && l > 0) || (k < 0 && l < 0)) l = js::sign(l) * js::min(std::fabs(l), lim);
  }
  return {sl.x - sl.tz * l, sl.y + dy, sl.z + sl.tx * l, uvu, sl.s};
}
struct Lines { std::array<double, 5> l, r; double walkL, walkR, med; bool medRaised, one; };
Lines lines_of(const std::array<double, sec::kN>& sec) {
  const Edges L = side_edges(sec.data(), false), R = side_edges(sec.data(), true);
  return {{L.e0, L.e1, L.e2, L.e3, L.e4}, {R.e0, R.e1, R.e2, R.e3, R.e4}, sec[sec::kWalk], sec[sec::kWalk], sec[sec::kMed], sec[sec::kMed] >= 1.0, sec[sec::kOneWay] > 0.5};
}
void markings(MeshSet& m, const Slice& a, const Slice& b, const Lines& A, const Lines& B, double nA, double nB) {
  const double y = kMarkY, w = 0.12;
  auto strip = [&](double la, double lb) {
    m.quad(a.layer, "marking", lat_pt(a, la - w / 2, y, la), lat_pt(a, la + w / 2, y, la), lat_pt(b, lb - w / 2, y, lb), lat_pt(b, lb + w / 2, y, lb), Orient::up());
  };
  if (!A.one && !A.medRaised && !B.one && !B.medRaised) {
    const double g = js::max(0.15, A.med / 2 + 0.1), g2 = js::max(0.15, B.med / 2 + 0.1);
    strip(-g, -g2);
    strip(g, g2);
  }
  if (A.r[2] > A.r[1] + 0.01 && B.r[2] > B.r[1] + 0.01) strip(A.r[1], B.r[1]);
  if (A.l[2] > A.l[1] + 0.01 && B.l[2] > B.l[1] + 0.01) strip(-A.l[1], -B.l[1]);
  if (A.r[3] > A.r[2] + 0.01 && B.r[3] > B.r[2] + 0.01) strip(A.r[2] - 0.1, B.r[2] - 0.1);
  if (A.l[3] > A.l[2] + 0.01 && B.l[3] > B.l[2] + 0.01) strip(-A.l[2] + 0.1, -B.l[2] + 0.1);
  const double n = js::min(nA, nB);
  auto pos = [&](const Lines& L, double N) {
    std::vector<double> o;
    for (double k = 1; k < n; ++k) {
      if (L.one) o.push_back(-L.r[1] + (2 * L.r[1] * k) / N);
      else { o.push_back(-(L.l[0] + ((L.l[1] - L.l[0]) * k) / N)); o.push_back(L.r[0] + ((L.r[1] - L.r[0]) * k) / N); }
    }
    return o;
  };
  const auto pa = pos(A, nA), pb = pos(B, nB);
  for (std::size_t q = 0; q < pa.size(); ++q) {
    for (double d0 = std::floor(a.s / kDashPeriod) * kDashPeriod; d0 < b.s; d0 += kDashPeriod) {
      const double s0 = js::max(d0, a.s), s1 = js::min(d0 + kDashLen, b.s);
      if (s1 - s0 < 0.2) continue;
      const double span = js::orv(b.s - a.s, 1), f0 = (s0 - a.s) / span, f1 = (s1 - a.s) / span;
      auto pt = [&](double f, double lat) -> std::pair<V5, V5> {
        const double tx = a.tx + (b.tx - a.tx) * f, tz = a.tz + (b.tz - a.tz) * f, l = js::orv(js::hypot(tx, tz), 1), nx = -tz / l, nz = tx / l;
        const double x = a.x + (b.x - a.x) * f, z = a.z + (b.z - a.z) * f, yy = a.y + (b.y - a.y) * f + y, s = a.s + span * f;
        return {V5{x + nx * (lat - w / 2), yy, z + nz * (lat - w / 2), lat, s}, V5{x + nx * (lat + w / 2), yy, z + nz * (lat + w / 2), lat, s}};
      };
      const auto [p0, p1] = pt(f0, pa[q] + (pb[q] - pa[q]) * f0);
      const auto [q0, q1] = pt(f1, pa[q] + (pb[q] - pa[q]) * f1);
      m.quad(a.layer, "marking", p0, p1, q0, q1, Orient::up());
    }
  }
}
double deck_th(const RibbonCtx& ctx, const Slice& s) {
  return s.kind == 1 ? kDeckT : js::min(kDeckT, js::max(0, s.y - sample_bilinear(ctx.terrain, s.x, s.z) - 0.05));
}
void deck_slab(RibbonCtx& ctx, const Slice& a, const Slice& b, const Lines& A, const Lines& B) {
  const double ta = deck_th(ctx, a), tb = deck_th(ctx, b);
  MeshSet& m = ctx.mesh;
  if (ta < 0.05 && tb < 0.05) return;
  const double oa = js::max(A.l[A.walkL > 0.01 ? 4 : 3], 0), ob = js::max(B.l[B.walkL > 0.01 ? 4 : 3], 0);
  const double pa = A.r[A.walkR > 0.01 ? 4 : 3], pb = B.r[B.walkR > 0.01 ? 4 : 3];
  m.quad(a.layer, "deck", lat_pt(a, -oa, -ta, -oa), lat_pt(a, pa, -ta, pa), lat_pt(b, -ob, -tb, -ob), lat_pt(b, pb, -tb, pb), Orient::down());
  auto wallQ = [&](double la, double lb, Orient o) {
    m.quad(a.layer, "deck", lat_pt(a, la, -ta, 0), lat_pt(a, la, A.walkL > 0.01 ? scale::kCurbH : 0, 1), lat_pt(b, lb, -tb, 0),
           lat_pt(b, lb, B.walkL > 0.01 ? scale::kCurbH : 0, 1), o);
  };
  wallQ(-oa, -ob, Orient::side(a.tz, -a.tx));
  wallQ(pa, pb, Orient::side(-a.tz, a.tx));
}
void end_face(RibbonCtx& ctx, const Slice& a, int dir) {
  const Lines A = lines_of(a.sec);
  const double th = deck_th(ctx, a);
  if (th < 0.05) return;
  const double o = A.l[A.walkL > 0.01 ? 4 : 3], p = A.r[A.walkR > 0.01 ? 4 : 3], top = A.walkL > 0.01 ? scale::kCurbH : 0;
  ctx.mesh.quad(a.layer, "deck", lat_pt(a, -o, -th, 0), lat_pt(a, -o, top, 1), lat_pt(a, p, -th, 0), lat_pt(a, p, top, 1), Orient::side(a.tx * dir, a.tz * dir));
}
void cap_end(RibbonCtx& ctx, const Slice& a, int dir) {
  const Lines A = lines_of(a.sec);
  MeshSet& m = ctx.mesh;
  const double H = scale::kCurbH, e3l = A.l[3], e3r = A.r[3], ew = a.sec[sec::kWalk];
  auto at = [&](double lat, double t, double dy) -> V5 {
    const V5 q = lat_pt(a, lat, dy, lat);
    return {q[0] + a.tx * t * dir, q[1], q[2] + a.tz * t * dir, lat, a.s};
  };
  if (ew > 0.01) {
    m.quad(a.layer, "curb", at(-e3l, 0, 0), at(-e3l, 0, H), at(e3r, 0, 0), at(e3r, 0, H), Orient::side(-a.tx * dir, -a.tz * dir));
    m.quad(a.layer, "sidewalk", at(-A.l[4], 0, H), at(A.r[4], 0, H), at(-A.l[4], ew, H), at(A.r[4], ew, H), Orient::up());
  }
}
}  // namespace

std::vector<Piece> road_pieces(const std::vector<RoadGeo>& roads, const std::vector<const Cluster*>& clusters) {
  struct Cut { double s0, s1; };
  std::vector<std::vector<Cut>> cut(roads.size());
  std::vector<std::array<bool, 2>> touched(roads.size(), {false, false});
  for (const Cluster* c : clusters) {
    struct E { double back, fwd, s; };
    std::vector<int> order;
    std::unordered_map<int, E> by;
    for (const auto& a : c->arms) {
      auto it = by.find(a.ri);
      if (it == by.end()) { it = by.emplace(a.ri, E{0, 0, a.sNode}).first; order.push_back(a.ri); }
      if (a.dir == 1) it->second.fwd = a.trim; else it->second.back = a.trim;
    }
    for (int ri : order) {
      const E& e = by[ri];
      if (e.back == 0 && e.fwd == 0) continue;
      const auto& r = roads[static_cast<std::size_t>(ri)];
      cut[static_cast<std::size_t>(ri)].push_back({e.s - e.back, e.s + e.fwd});
      if (e.s - e.back <= 0.01) touched[static_cast<std::size_t>(ri)][0] = true;
      if (e.s + e.fwd >= r.length - 0.01) touched[static_cast<std::size_t>(ri)][1] = true;
    }
  }
  std::vector<Piece> out;
  for (std::size_t ri = 0; ri < roads.size(); ++ri) {
    const auto& r = roads[ri];
    auto cs = cut[ri];
    std::stable_sort(cs.begin(), cs.end(), [](const Cut& a, const Cut& b) { return a.s0 < b.s0; });
    std::vector<Cut> merged;
    for (const auto& c : cs) {
      if (!merged.empty() && c.s0 <= merged.back().s1) merged.back().s1 = js::max(merged.back().s1, c.s1);
      else merged.push_back(c);
    }
    double cur = 0;
    const int iri = static_cast<int>(ri);
    for (const auto& m : merged) {
      if (m.s0 - cur > 0.3) out.push_back({iri, cur, m.s0, cur == 0 && !touched[ri][0], false});
      cur = js::max(cur, m.s1);
    }
    if (r.length - cur > 0.3) out.push_back({iri, cur, r.length, cur == 0 && !touched[ri][0], !touched[ri][1]});
  }
  return out;
}

void emit_piece(RibbonCtx& ctx, const RoadGeo& r, const Piece& pc) {
  const auto sl = piece_slices(r, pc.sa, pc.sb, ctx.tol);
  MeshSet& m = ctx.mesh;
  const double H = scale::kCurbH;
  auto band = [&](const char* surface, const Slice& a, const Slice& b, double la, double lb, double ra, double rb, double dy, Orient o = Orient::up()) {
    if (std::fabs(ra - la) < 1e-4 && std::fabs(rb - lb) < 1e-4) return;
    m.quad(a.layer, surface, lat_pt(a, la, dy, la), lat_pt(a, ra, dy, ra), lat_pt(b, lb, dy, lb), lat_pt(b, rb, dy, rb), o);
  };
  auto wall = [&](const char* surface, const Slice& a, const Slice& b, double la, double lb, double y0a, double y1a, double y0b, double y1b, Orient o) {
    m.quad(a.layer, surface, lat_pt(a, la, y0a, y0a), lat_pt(a, la, y1a, y1a), lat_pt(b, lb, y0b, y0b), lat_pt(b, lb, y1b, y1b), o);
  };
  for (std::size_t i = 0; i + 1 < sl.size(); ++i) {
    const Slice& a = sl[i];
    const Slice& b = sl[i + 1];
    const Lines A = lines_of(a.sec), B = lines_of(b.sec);
    const double nA = a.sec[sec::kLanesN], nB = b.sec[sec::kLanesN];
    if (A.medRaised || B.medRaised) {
      band("asphalt", a, b, -A.l[2], -B.l[2], -A.l[0], -B.l[0], 0);
      band("asphalt", a, b, A.r[0], B.r[0], A.r[2], B.r[2], 0);
      band("median", a, b, -A.l[0], -B.l[0], A.r[0], B.r[0], H);
      wall("curb", a, b, -A.l[0], -B.l[0], 0, H, 0, H, Orient::side(a.tz, -a.tx));
      wall("curb", a, b, A.r[0], B.r[0], 0, H, 0, H, Orient::side(-a.tz, a.tx));
    } else band("asphalt", a, b, -A.l[2], -B.l[2], A.r[2], B.r[2], 0);
    band("shoulder", a, b, -A.l[3], -B.l[3], -A.l[2], -B.l[2], 0);
    band("shoulder", a, b, A.r[2], B.r[2], A.r[3], B.r[3], 0);
    if (A.walkL > 0.01 || B.walkL > 0.01) {
      band("sidewalk", a, b, -A.l[4], -B.l[4], -A.l[3], -B.l[3], H);
      band("sidewalk", a, b, A.r[3], B.r[3], A.r[4], B.r[4], H);
      wall("curb", a, b, -A.l[3], -B.l[3], 0, H, 0, H, Orient::side(-a.tz, a.tx));
      wall("curb", a, b, A.r[3], B.r[3], 0, H, 0, H, Orient::side(a.tz, -a.tx));
    }
    markings(m, a, b, A, B, nA, nB);
    const bool k = a.kind == 1 || a.kind == 3, k2 = b.kind == 1 || b.kind == 3;
    if (k && k2) deck_slab(ctx, a, b, A, B);
  }
  auto deck = [](const Slice& s) { return s.kind == 1 || s.kind == 3; };
  for (std::size_t i = 0; i < sl.size(); ++i) {
    const Slice& a = sl[i];
    if (!deck(a)) continue;
    const Slice* prev = i > 0 ? &sl[i - 1] : nullptr;
    const Slice* next = i + 1 < sl.size() ? &sl[i + 1] : nullptr;
    if ((!prev || !deck(*prev)) && (i == 0 ? pc.capA : true)) end_face(ctx, a, -1);
    if ((!next || !deck(*next)) && (i == sl.size() - 1 ? pc.capB : true)) end_face(ctx, a, 1);
  }
  if (pc.capA) cap_end(ctx, sl.front(), -1);
  if (pc.capB) cap_end(ctx, sl.back(), 1);
}

void emit_junction(RibbonCtx& ctx, const JunctionGeom& g) {
  MeshSet& m = ctx.mesh;
  const double H = scale::kCurbH;
  const int L = g.layer;
  auto v = [](double x, double y, double z) -> V5 { return {x, y, z, x, z}; };
  auto vu = [](double x, double y, double z, double u, double w) -> V5 { return {x, y, z, u, w}; };
  auto v3 = [](const V3& p) -> V5 { return {p[0], p[1], p[2], p[0], p[2]}; };
  for (std::size_t i = 0; i + 8 < g.pave.size(); i += 9)
    m.tri(L, "asphalt", v(g.pave[i], g.pave[i + 1], g.pave[i + 2]), v(g.pave[i + 3], g.pave[i + 4], g.pave[i + 5]), v(g.pave[i + 6], g.pave[i + 7], g.pave[i + 8]), Orient::up());
  for (const auto& b : g.bands) {
    const std::size_t n = b.inner.size();
    for (std::size_t i = 0; i + 1 < n; ++i) {
      const V3 &a0 = b.inner[i], &a1 = b.inner[i + 1], &o0 = b.outer[i], &o1 = b.outer[i + 1];
      m.quad(L, "sidewalk", v(a0[0], a0[1] + H, a0[2]), v(o0[0], o0[1] + H, o0[2]), v(a1[0], a1[1] + H, a1[2]), v(o1[0], o1[1] + H, o1[2]), Orient::up());
      const double nx = (g.x - (a0[0] + a1[0]) / 2), nz = (g.z - (a0[2] + a1[2]) / 2);
      m.quad(L, "curb", vu(a0[0], a0[1], a0[2], 0, 0), vu(a0[0], a0[1] + H, a0[2], H, 0), vu(a1[0], a1[1], a1[2], 0, 1), vu(a1[0], a1[1] + H, a1[2], H, 1), Orient::side(nx, nz));
    }
  }
  for (const auto& q : g.crosswalks) m.quad(L, "crosswalk", v3(q[0]), v3(q[1]), v3(q[3]), v3(q[2]), Orient::up());
  for (const auto& q : g.stops) m.quad(L, "marking", v3(q[0]), v3(q[1]), v3(q[3]), v3(q[2]), Orient::up());
  if (g.island) {
    const auto [cx, cz, r, y] = *g.island;
    const int n = 24;
    for (int i = 0; i < n; ++i) {
      const double a0 = (2 * js::kPi * i) / n, a1 = (2 * js::kPi * (i + 1)) / n;
      const V5 p0 = v(cx + r * jsmath::cos(a0), y + H, cz + r * jsmath::sin(a0)), p1 = v(cx + r * jsmath::cos(a1), y + H, cz + r * jsmath::sin(a1));
      m.tri(L, "median", v(cx, y + H, cz), p0, p1, Orient::up());
      m.quad(L, "curb", v(p0[0], y, p0[2]), p0, v(p1[0], y, p1[2]), p1, Orient::side(p0[0] - cx, p0[2] - cz));
    }
  }
}
}  // namespace prism::city
