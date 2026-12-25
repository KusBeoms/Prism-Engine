// city/gen/parcels.ts + lotpack.ts + lotinfill.ts 이식.
#include <algorithm>

#include "prism/city/placement.hpp"
#include "prism/city/rng.hpp"

namespace prism::city {
namespace {
constexpr double kRad = js::kPi / 180;
std::array<double, 4> bbox_of(const std::vector<P2>& p) {
  std::array<double, 4> b{js::kInf, js::kInf, -js::kInf, -js::kInf};
  for (const auto& q : p) { b[0] = js::min(b[0], q[0]); b[1] = js::min(b[1], q[1]); b[2] = js::max(b[2], q[0]); b[3] = js::max(b[3], q[1]); }
  return b;
}
}  // namespace

// ───────── parcels.ts ─────────
double rot_of_u(double ux, double uz) { return jsmath::atan2(-uz, ux) / kRad; }
Obb lot_obb(const Lot& l) { return {l.cx, l.cz, l.w / 2, l.d / 2, rot_of_u(l.ux, l.uz)}; }
std::optional<Frame> lot_frame(const PlaceCtx& ctx, int ri, const std::string& side, double s0, double s1, double depth) {
  const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
  const bool right = side == "right";
  const auto A = point_at(r, s0), B = point_at(r, s1), M = point_at(r, (s0 + s1) / 2);
  double ux = B.x - A.x, uz = B.z - A.z;
  const double w = js::hypot(ux, uz);
  if (w < 1) return std::nullopt;
  ux /= w; uz /= w;
  const double vx = right ? -uz : uz, vz = right ? ux : -ux;
  for (const auto* p : {&A, &B, &M}) ctx.read_roads(p->x, p->z, 0);
  const auto e = [&](const PointAt& p) { return side_edges(p.sec.data(), right).e5; };
  const double cmx = (A.x + B.x) / 2, cmz = (A.z + B.z) / 2, sag = (M.x - cmx) * vx + (M.z - cmz) * vz;
  const double lat0 = js::max({e(A), e(B), sag + e(M)}) + kLotFrontGap;
  return Frame{cmx + vx * (lat0 + depth / 2), cmz + vz * (lat0 + depth / 2), ux, uz, vx, vz, w, lat0, (s0 + s1) / 2};
}
std::vector<P2> lot_samples(const LotBox& l, double inset, bool skipFront) {
  const double hw = l.w / 2 - inset, hd = l.d / 2 - inset;
  std::vector<P2> out;
  for (const double a : {-1.0, 0.0, 1.0}) {
    const std::vector<double> bs = skipFront ? std::vector<double>{0, 1} : std::vector<double>{-1, 0, 1};
    for (const double b : bs) out.push_back({l.cx + l.ux * hw * a + l.vx * hd * b, l.cz + l.uz * hw * a + l.vz * hd * b});
  }
  if (!skipFront)
    for (const double a : {-0.5, 0.5}) out.push_back({l.cx + l.ux * hw * a - l.vx * hd, l.cz + l.uz * hw * a - l.vz * hd});
  return out;
}
std::optional<LotBad> check_lot(const PlaceCtx& ctx, const Lot& lot, bool needBuildable, std::optional<int> selfRoad) {
  const int self = selfRoad ? *selfRoad : lot.ri;
  const auto pts = lot_samples(box_of(lot));
  if (needBuildable)
    for (const auto& p : lot_samples(box_of(lot), 0, true)) if (!ctx.buildable_at(p[0], p[1])) return LotBad{"outside-zone", ""};
  for (const auto& p : pts) if (!ctx.in_bounds(p[0], p[1])) return LotBad{"outside-bounds", "대지가 도시 경계(bounds) 밖으로 나간다"};
  const bool capped = !sight_axes_of(ctx.src, ctx.opts.sightAxes).empty() && !ctx.opts.sightNoBuild;
  for (const auto& e : ctx.src.exceptions) {
    if (e.kind != "noBuild") continue;
    if (capped && e.id.starts_with("nb-sight")) continue;
    bool hit = false;
    for (const auto& p : pts) if (point_in_polygon(p[0], p[1], e.poly)) { hit = true; break; }
    if (!hit)
      for (const auto& q : e.poly)
        if (std::fabs((q[0] - lot.cx) * lot.ux + (q[1] - lot.cz) * lot.uz) < lot.w / 2 && std::fabs((q[0] - lot.cx) * lot.vx + (q[1] - lot.cz) * lot.vz) < lot.d / 2) { hit = true; break; }
    if (hit) return LotBad{"no-build", "건축 금지 구역 " + e.id + (e.reason && !e.reason->empty() ? " (" + *e.reason + ")" : "") + "와 겹친다"};
  }
  for (const auto& p : pts) {
    if (ctx.in_junction_lot(p[0], p[1]) >= 0) return LotBad{"junction-reserve", "교차로 금지 구역 안"};
    for (const auto& h : ctx.hits(p[0], p[1], 0.2))
      if (h.dist < h.e5 + (h.ri == self ? 0.05 : 0.3)) return LotBad{"road-overlap", "도로 " + ctx.roads[static_cast<std::size_t>(h.ri)].id + " 의 포장·보도 위에 걸친다"};
  }
  const Obb o = lot_obb(lot);
  for (const auto* ob : ctx.obstacles(lot.cx, lot.cz, js::hypot(lot.w, lot.d) / 2 + 1, -1e9, 1e9, {"lot", "building"})) {
    if (ob->owner == lot.id) continue;
    if (ob->obb && obb_overlap(o, *ob->obb)) return LotBad{"lot-overlap", ob->owner + " 와 겹친다"};
  }
  return std::nullopt;
}
LotOrRej lot_from_parcel(const PlaceCtx& ctx, const ParcelSource& p, const std::string& style) {
  const auto ri = ctx.road_index(p.road);
  if (!ri) return {std::nullopt, LotRej{p.id, "road-missing", "필지의 도로 " + p.road + " 가 없거나 거부되었다"}};
  const auto f = lot_frame(ctx, *ri, p.side, p.t0, js::min(p.t1, ctx.roads[static_cast<std::size_t>(*ri)].length), p.depth);
  if (!f) return {std::nullopt, LotRej{p.id, "zero-length", "필지 전면이 너무 짧다"}};
  Lot lot;
  lot.id = p.id; lot.zone = p.zone ? *p.zone : ""; lot.road = p.road; lot.ri = *ri; lot.side = p.side;
  lot.t0 = p.t0; lot.t1 = p.t1; lot.depth = p.depth; lot.cx = f->cx; lot.cz = f->cz; lot.ux = f->ux; lot.uz = f->uz; lot.vx = f->vx; lot.vz = f->vz;
  lot.w = f->w; lot.d = p.depth; lot.lat0 = f->lat0; lot.style = style; lot.isExplicit = true; lot.sMid = f->sMid;
  const auto bad = check_lot(ctx, lot, false);
  if (bad) return {std::nullopt, LotRej{p.id, bad->code, bad->msg}};
  return {lot, std::nullopt};
}
SiteCheck site_check(const PlaceCtx& ctx, const Obb& o) {
  const double maxS = ctx.opts.maxSlope ? *ctx.opts.maxSlope : 0.12, maxA = ctx.opts.maxAlt ? *ctx.opts.maxAlt : 40;
  const auto rep = ctx.site(o.cx, o.cz, o.hw * 2, o.hd * 2, o.rot, maxS, maxA);
  if (!rep.okAlt) return {"altitude", "발자국 최고 고도 " + js::to_fixed(rep.maxH, 1) + "m 가 건축 상한 " + js::num(maxA) + "m 를 넘는다", rep.centerH};
  if (!rep.okSlope)
    return {"slope", "대지 경사 " + js::to_fixed(rep.planeSlope * 100, 1) + "% (국지 최대 " + js::to_fixed(rep.maxSlope * 100, 1) + "%) 가 한도 " + js::to_fixed(maxS * 100, 0) + "% 를 넘는다", rep.centerH};
  return {"", "", rep.centerH};
}
PadRec make_pad(const std::string& id, const Obb& o, double y) {
  return {id, o.cx, o.cz, o.hw + kPadMargin, o.hd + kPadMargin, o.rot, js::round(y * 20) / 20};
}
int apply_pads(Terrain& t, const std::vector<PadRec>& pads) {
  int n = 0;
  std::vector<const PadRec*> list;
  for (const auto& p : pads) list.push_back(&p);
  std::stable_sort(list.begin(), list.end(), [](const PadRec* a, const PadRec* b) { return a->id < b->id; });
  for (const auto* pp : list) {
    const auto& p = *pp;
    const Obb ob{p.cx, p.cz, p.hw, p.hd, p.rot};
    const double R = js::min(30, 6 / kPadSlope);
    const auto bb = aabb_of(ob);
    const double x0 = bb[0] - R, z0 = bb[1] - R, x1 = bb[2] + R, z1 = bb[3] + R;
    const int i0 = static_cast<int>(js::max(t.window.i0, std::floor((x0 - t.x0) / t.cell))), i1 = static_cast<int>(js::min(std::min(t.cols - 1, t.window.i1), std::ceil((x1 - t.x0) / t.cell)));
    const int j0 = static_cast<int>(js::max(t.window.j0, std::floor((z0 - t.z0) / t.cell))), j1 = static_cast<int>(js::min(std::min(t.rows - 1, t.window.j1), std::ceil((z1 - t.z0) / t.cell)));
    for (int j = j0; j <= j1; ++j)
      for (int i = i0; i <= i1; ++i) {
        const auto idx = static_cast<std::size_t>(j * t.cols + i);
        if (t.road[idx] & 1) continue;
        const auto l = to_local(ob, t.x0 + i * t.cell, t.z0 + j * t.cell);
        const double dd = js::hypot(js::max(std::fabs(l[0]) - p.hw, 0), js::max(std::fabs(l[1]) - p.hd, 0));
        if (dd <= 0) { t.h[idx] = p.y; t.road[idx] = static_cast<std::uint8_t>(t.road[idx] | 2); n++; }
        else if (dd < R) {
          const double env = dd * kPadSlope, h = t.h[idx], c = js::min(js::max(h, p.y - env), p.y + env);
          if (c != h) { t.h[idx] = c; n++; }
        }
      }
  }
  return n;
}

// ───────── lotpack.ts ─────────
namespace {
constexpr double kStep = 2;
constexpr int kMaxBackRows = 3;
constexpr std::array<double, 4> kDepthF{1, 0.85, 0.7, 0.55};
constexpr std::array<std::array<double, 2>, 14> kTrims{{{0, 0}, {2, 0}, {0, 2}, {2, 2}, {4, 0}, {0, 4}, {4, 4}, {6, 0}, {0, 6}, {6, 6}, {8, 0}, {0, 8}, {10, 0}, {0, 10}}};
bool back_style(const std::string& s) { return s == "house" || s == "shop" || s == "office" || s == "highrise"; }
std::string lot_id(const std::string& zone, const std::string& road, const std::string& side, double a) {
  return "p-" + zone + "-" + road + "-" + side.substr(0, 1) + "-" + js::num(js::round(a));
}
}  // namespace
double min_front(const std::string& st) { return js::max(style_cfg(st).w[0] * 0.75, 7.2) + 3; }
double min_depth(const std::string& st) { return min_lot_d(st); }
double chain_min_depth(const std::string& st) {
  std::string s = st;
  while (auto f = fallback_style(s)) s = *f;
  return min_lot_d(s);
}
std::vector<std::array<double, 2>> free_runs(const PlaceCtx& ctx, int ri, const std::string& side, int zi, const std::string& style) {
  const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
  const bool right = side == "right";
  const double md = chain_min_depth(style), sg = right ? 1 : -1;
  std::vector<std::array<double, 2>> runs;
  const int n = static_cast<int>(std::floor(r.length / kStep));
  int a = -1;
  const auto close = [&](int i) { if (a >= 0) runs.push_back({a * kStep, js::min(r.length, i * kStep)}); a = -1; };
  for (int i = 0; i < n; ++i) {
    const double sm = (i + 0.5) * kStep;
    const auto p = point_at(r, sm);
    // ctx.at(ri, sm, lat) 와 같은 셈. 같은 자리를 여러 번 찾지 않는다
    const auto off = [&](double lat) { return P2{p.x - p.tz * lat, p.z + p.tx * lat}; };
    const auto& seg = r.segs[static_cast<std::size_t>(p.seg)];
    bool ok = seg.kind == "ground" && seg.layer == 0;
    if (ok) {
      const double e5 = side_edges(p.sec.data(), right).e5;
      // 값싼 검사 먼저: 긴 도로의 대부분은 이 구역 밖이다
      const auto mid = off(sg * (e5 + 0.3 + md / 2));
      if (md / 2 > 3 && ctx.zone_at(mid[0], mid[1]) != zi) { close(i); continue; }
      const auto fr = off(sg * (e5 + 0.6));
      if (ctx.in_junction_lot(fr[0], fr[1]) >= 0) ok = false;
      else
        for (const double d : {0.6, 3.0, md / 2}) {
          const auto q = off(sg * (e5 + 0.3 + d));
          if (d < 4) {
            bool hit = false;
            for (const auto& h : ctx.hits(q[0], q[1], 0.3)) if (h.ri != ri && h.dist < h.e5 + 0.3) { hit = true; break; }
            if (hit) { ok = false; break; }
          }
        }
      if (ok)
        for (const double d : {3.0, md / 2}) {
          const auto c = off(sg * (e5 + 0.3 + d));
          if (!ctx.in_bounds(c[0], c[1]) || (d > 3 && ctx.zone_at(c[0], c[1]) != zi)) { ok = false; break; }
        }
    }
    if (ok) { if (a < 0) a = i; } else close(i);
  }
  close(n);
  return runs;
}
std::vector<double> pack_run(double L, double pitch, double minF) {
  if (L < minF) return {};
  int n = static_cast<int>(js::max(1, js::round(L / pitch)));
  while (n > 1 && L / n < minF) n--;
  std::vector<double> out;
  for (int k = 0; k <= n; ++k) out.push_back((L * k) / n);
  return out;
}
namespace {
double free_depth(const PlaceCtx& ctx, const Frame& f, double fx, double fz, double maxD, int self, double zoneFrom) {
  double best = maxD;
  for (const double a : {-0.42, -0.2, 0.0, 0.2, 0.42}) {
    const double x0 = fx + f.ux * f.w * a, z0 = fz + f.uz * f.w * a;
    for (double t = 1.0; t <= best; t += 1.5) {
      const double x = x0 + f.vx * t, z = z0 + f.vz * t;
      bool blocked = (t >= zoneFrom && !ctx.buildable_at(x, z)) || !ctx.in_bounds(x, z) || ctx.in_junction_lot(x, z) >= 0 ||
                     !ctx.obstacles(x, z, 0.05, -1e9, 1e9, {"lot", "building"}).empty();
      if (!blocked)
        for (const auto& h : ctx.hits(x, z, 0.3)) if (h.dist < h.e5 + (h.ri == self ? 0.05 : 0.3)) { blocked = true; break; }
      if (blocked) { best = js::min(best, t - 1.0); break; }
    }
  }
  return best;
}
LotOrRej try_lot(const PlaceCtx& ctx, int ri, const std::string& side, const std::string& zone, const std::string& style, double s0, double s1, bool share) {
  const double mD = min_depth(style);
  const auto& cfg = style_cfg(style);
  const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
  const double minF = min_front(style);
  std::optional<LotRej> lastRej;
  for (const auto& tr : kTrims) {
    const double a = s0 + tr[0], b = s1 - tr[1];
    if (b - a < minF) break;
    const auto f0 = lot_frame(ctx, ri, side, a, b, cfg.depth);
    if (!f0) continue;
    const double fx = f0->cx - f0->vx * cfg.depth / 2, fz = f0->cz - f0->vz * cfg.depth / 2;
    const double fr = free_depth(ctx, *f0, fx, fz, cfg.depth * 1.6, ri, mD * 0.4);
    if (fr < mD) {
      lastRej = LotRej{lot_id(zone, r.id, side, a), "no-room", "전면에서 안쪽 여유 깊이 " + js::to_fixed(fr, 1) + "m 가 최소 " + js::to_fixed(mD, 0) + "m 미만(구역 밖·도로·교차로·다른 필지에 막힘)"};
      continue;
    }
    const double depth0 = fr >= cfg.depth * 1.59 ? cfg.depth : js::min(cfg.depth, share && fr / 2 >= mD ? fr / 2 : fr);
    for (const double df : {1.0, 0.8, 0.62, 0.0}) {
      const double depth = js::max(mD, depth0 * df);
      if (depth > depth0 + 1e-6) continue;
      const auto f = lot_frame(ctx, ri, side, a, b, depth);
      if (!f) break;
      Lot lot;
      lot.id = lot_id(zone, r.id, side, a); lot.zone = zone; lot.road = r.id; lot.ri = ri; lot.side = side; lot.t0 = a; lot.t1 = b; lot.depth = depth;
      lot.cx = f->cx; lot.cz = f->cz; lot.ux = f->ux; lot.uz = f->uz; lot.vx = f->vx; lot.vz = f->vz; lot.w = f->w; lot.d = depth; lot.lat0 = f->lat0;
      lot.style = style; lot.isExplicit = false; lot.sMid = f->sMid; lot.row = 0;
      const auto bad = check_lot(ctx, lot, true);
      if (!bad) return {lot, std::nullopt};
      if (bad->code != "outside-zone") lastRej = LotRej{lot.id, bad->code, bad->msg};
      if (bad->code != "junction-reserve" && bad->code != "road-overlap" && bad->code != "lot-overlap" && bad->code != "outside-zone") return {std::nullopt, lastRej};
    }
  }
  return {std::nullopt, lastRej};
}
void reg(PlaceCtx& ctx, const Lot& l) {
  Obb o = lot_obb(l);
  o.hw = l.w / 2 - 0.05; o.hd = l.d / 2 - 0.05;
  Obstacle ob; ob.owner = l.id; ob.kind = "lot"; ob.obb = o; ob.y0 = -1e9; ob.y1 = 1e9;
  ctx.add_obstacle(std::move(ob));
}
void fill_range(PlaceCtx& ctx, int ri, const std::string& side, const std::string& zone, const std::string& style, double a, double b, bool share, LotsOut& out) {
  const auto cuts = pack_run(b - a, style_cfg(style).pitch, min_front(style));
  const auto fb = fallback_style(style);
  for (std::size_t k = 0; k + 1 < cuts.size(); ++k) {
    out.tried++;
    auto res = try_lot(ctx, ri, side, zone, style, a + cuts[k], a + cuts[k + 1], share);
    if (res.lot) { out.lots.push_back(*res.lot); reg(ctx, *res.lot); }
    else if (fb) fill_range(ctx, ri, side, zone, *fb, a + cuts[k], a + cuts[k + 1], share, out);
    else if (res.rej) out.rej.push_back(*res.rej);
  }
}
}  // namespace

LotsOut gen_lots(PlaceCtx& ctx, const ZoneSource& zone, const std::string& style, const std::string& phase, std::vector<Lot>* prev) {
  const auto& cfg = style_cfg(style);
  LotsOut out;
  const auto zb = bbox_of(zone.poly);
  int zi = -1;
  for (std::size_t k = 0; k < ctx.src.zones.size(); ++k) if (ctx.src.zones[k].id == zone.id) { zi = static_cast<int>(k); break; }
  const double reach = cfg.depth * 1.2 + ctx.maxHW + cfg.pitch;
  if (phase == "all" || phase == "front") {
    // 둘레의 도로를 그대로 따라가며 본다
    ctx.read_roads((zb[0] + zb[2]) / 2, (zb[1] + zb[3]) / 2, js::max(zb[2] - zb[0], zb[3] - zb[1]) / 2 + reach);
    for (std::size_t ri = 0; ri < ctx.roads.size(); ++ri) {
      if (ctx.roads[ri].cls == "expressway") continue;
      const auto& bb = ctx.roadBox[ri];
      if (bb[2] < zb[0] - reach || bb[0] > zb[2] + reach || bb[3] < zb[1] - reach || bb[1] > zb[3] + reach) continue;
      for (const char* side : {"left", "right"})
        for (const auto& run : free_runs(ctx, static_cast<int>(ri), side, zi, style)) fill_range(ctx, static_cast<int>(ri), side, zone.id, style, run[0], run[1], true, out);
    }
  }
  // 앞줄 목록: 바뀌어야 하는 원래 필지(back 단계는 prev, 아니면 out.lots)를 가리킨다
  std::vector<Lot>& src = phase == "back" ? *prev : out.lots;
  std::vector<std::size_t> fronts;
  for (std::size_t i = 0; i < src.size(); ++i) if (phase != "back" || !src[i].row || *src[i].row == 0) fronts.push_back(i);
  std::vector<Lot> news;
  if ((phase == "all" || phase == "back") && zone.use != "farm") {
    for (const std::size_t fi : fronts) {
      const Lot f0 = src[fi];
      const auto& fc = style_cfg(f0.style);
      if (!back_style(f0.style) || f0.d < fc.depth * 0.84 || f0.w - fit_side(f0.style, f0.w) - kCorridorW < fc.w[0] * 0.9) continue;
      const int c = rng_for(ctx.src.seed, {"cor", f0.id}).chance(0.5) ? 1 : -1;
      // prevRow: -1 = 앞줄 f, 그 밖 = news 의 인덱스
      int prevRow = -1;
      for (int row = 1; row <= kMaxBackRows; ++row) {
        std::optional<LotRej> lastBad;
        std::optional<Lot> placed;
        const Lot& pr = prevRow < 0 ? src[fi] : news[static_cast<std::size_t>(prevRow)];
        for (const double df : kDepthF) {
          const double d2 = fc.depth * df;
          if (d2 < min_depth(f0.style)) break;
          const double sh = pr.d / 2 + d2 / 2 + 0.06;
          Lot b = src[fi];
          b.id = row == 1 ? f0.id + "-b" : f0.id + "-b" + std::to_string(row);
          b.d = d2; b.depth = d2; b.cx = pr.cx + pr.vx * sh; b.cz = pr.cz + pr.vz * sh; b.lat0 = pr.lat0 + pr.d; b.row = row; b.corridor = c; b.rowLast = true;
          out.tried += df == 1 ? 1 : 0;
          const auto bad = check_lot(ctx, b, true, f0.ri);
          if (bad) { if (bad->code != "outside-zone") lastBad = LotRej{b.id, bad->code, bad->msg}; continue; }
          placed = b; lastBad.reset(); break;
        }
        if (!placed) { if (lastBad && row == 1) out.rej.push_back(*lastBad); break; }
        src[fi].corridor = c;
        if (prevRow >= 0) news[static_cast<std::size_t>(prevRow)].rowLast = false;
        news.push_back(*placed);
        reg(ctx, *placed);
        prevRow = static_cast<int>(news.size()) - 1;
      }
    }
  }
  if (phase == "back") out.lots = std::move(news);
  else out.lots.insert(out.lots.end(), news.begin(), news.end());
  if (phase == "all" || phase == "infill") infill_lots(ctx, zone, zi, style, out);
  return out;
}

// ───────── lotinfill.ts ─────────
void infill_lots(PlaceCtx& ctx, const ZoneSource& zone, int zi, const std::string& style, LotsOut& out) {
  static const std::map<std::string, std::array<double, 2>> kSize{{"house", {16, 18}}, {"lodge", {26, 24}}, {"shop", {14, 18}}, {"office", {28, 30}}, {"apartment", {44, 34}}, {"highrise", {44, 42}}, {"barn", {36, 30}}};
  constexpr double MAX_WALK = 80, STEP = 5;
  const auto sz = kSize.find(style);
  if (sz == kSize.end() || zone.use == "farm") return;
  const double w = sz->second[0], d = sz->second[1];
  const auto zb = bbox_of(zone.poly);
  struct Cand { double x, z; int ri; double s, lat, dist, e5; };
  std::vector<Cand> cands;
  for (double z = std::ceil(zb[1] / STEP) * STEP; z <= zb[3]; z += STEP)
    for (double x = std::ceil(zb[0] / STEP) * STEP; x <= zb[2]; x += STEP) {
      if (ctx.zone_at(x, z) != zi) continue;
      if (!ctx.in_bounds(x, z)) continue;
      if (!ctx.obstacles(x, z, 0.5, -1e9, 1e9, {"lot", "building"}).empty()) continue;
      std::optional<Cand> best;
      for (const auto& h : ctx.hits(x, z, MAX_WALK)) {
        if (h.layer != 0 || h.e4 - h.e3 < 1.0 || ctx.roads[static_cast<std::size_t>(h.ri)].cls == "expressway") continue;
        const double g = h.dist - h.e5;
        if (g < 0 || g > MAX_WALK || (best && g >= best->dist - best->e5)) continue;
        best = Cand{x, z, h.ri, h.s, h.lat, h.dist, h.e5};
      }
      if (best && !(best->dist - best->e5 < d / 2)) cands.push_back(*best);
    }
  std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
    double k = (a.dist - a.e5) - (b.dist - b.e5);
    if (k == 0) k = a.x - b.x;
    if (k == 0) k = a.z - b.z;
    return k < 0;
  });
  for (const auto& c : cands) {
    if (!ctx.obstacles(c.x, c.z, 0.5, -1e9, 1e9, {"lot", "building"}).empty()) continue;
    const auto& r = ctx.roads[static_cast<std::size_t>(c.ri)];
    const auto p = point_at(r, c.s);
    const double sgn = c.lat >= 0 ? 1 : -1;
    const double ux = p.tx, uz = p.tz, vx = -p.tz * sgn, vz = p.tx * sgn;
    Lot lot;
    lot.id = "p-" + zone.id + "-in-" + js::num(js::round(c.x)) + "-" + js::num(js::round(c.z));
    lot.zone = zone.id; lot.road = r.id; lot.ri = c.ri; lot.side = sgn > 0 ? "right" : "left"; lot.t0 = c.s - w / 2; lot.t1 = c.s + w / 2; lot.depth = d;
    lot.cx = c.x; lot.cz = c.z; lot.ux = ux; lot.uz = uz; lot.vx = vx; lot.vz = vz; lot.w = w; lot.d = d; lot.lat0 = c.dist - d / 2;
    lot.style = style; lot.isExplicit = false; lot.sMid = c.s; lot.row = kInfillRow;
    if (check_lot(ctx, lot, true, -1)) continue;
    const auto sc = site_check(ctx, Obb{c.x, c.z, js::min(w, 24) / 2 - 2, d / 2 - 3, jsmath::atan2(-uz, ux) * 180 / js::kPi});
    if (!sc.code.empty()) continue;
    out.tried++;
    out.lots.push_back(lot);
    reg(ctx, lot);
  }
}
}  // namespace prism::city
