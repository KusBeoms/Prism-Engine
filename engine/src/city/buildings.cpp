// city/gen/buildings.ts + parking.ts 이식.
#include <algorithm>

#include "prism/city/placement.hpp"
#include "prism/city/rng.hpp"

namespace prism::city {
namespace {
constexpr double kRad = js::kPi / 180;
constexpr double kWallThick = 0.3, kFloorSlab = 0.3;
const char* purpose_of(std::string_view s) {
  if (s == "house") return "residence";
  if (s == "shop") return "retail";
  if (s == "apartment") return "apartment-complex";
  if (s == "office") return "office";
  if (s == "highrise") return "office-tower";
  if (s == "civic") return "civic";
  if (s == "barn") return "warehouse";
  if (s == "lodge") return "lodge";
  return "landmark";
}
double park_p(std::string_view s) { return s == "shop" ? 0.35 : s == "office" ? 0.5 : 0.4; }

Json make_building(const std::string& id, const Lot& lot, const std::string& style, Rng& rng, const Obb& o, double floors, double y) {
  const auto& cfg = style_cfg(style);
  const double w = o.hw * 2;
  const double off = (style == "house" || style == "lodge" || style == "shop") ? rng.range(-js::min(w / 4, 2.5), js::min(w / 4, 2.5)) : 0;
  Json door = Json::object();
  door.set("x", r2(off)); door.set("z", 0); door.set("w", cfg.doorW); door.set("h", cfg.doorH); door.set("facing", "s");
  door.set("z", r2(o.hd));
  const bool tall = style == "highrise" || style == "office" || style == "apartment";
  const std::string_view wall = tall ? rng.pick(std::span<const std::string_view>(kTallWalls)) : rng.pick(std::span<const std::string_view>(kWalls));
  const std::string_view roof = rng.pick(std::span<const std::string_view>(kRoofs));
  Json b = Json::object();
  b.set("id", id); b.set("parcel", lot.id); b.set("x", r2(o.cx)); b.set("z", r2(o.cz)); b.set("w", r2(o.hw * 2)); b.set("d", r2(o.hd * 2)); b.set("rot", r2(o.rot));
  b.set("floors", floors); b.set("style", style); b.set("wall", wall); b.set("roof", roof); b.set("purpose", purpose_of(style));
  Json in = Json::object();
  in.set("mode", "onsite"); in.set("door", std::move(door)); in.set("floors", floors); in.set("floorH", cfg.floorH); in.set("floorY", r2(y));
  in.set("wallThick", kWallThick); in.set("slab", kFloorSlab);
  in.set("plan", style + "-" + js::num(js::min(3, js::max(1, js::round(o.hw * 2 * o.hd * 2 / cfg.minInterior)))));
  b.set("interior", std::move(in));
  b.set("groundY", r2(y));
  return b;
}
}  // namespace

double facing_rot(double vx, double vz) { return jsmath::atan2(-vx, -vz) / kRad; }

LotPlan plan_lot(const PlaceCtx& ctx, const Lot& lot, const ZoneSource& zone, const std::vector<SightAxis>& axes, const std::map<std::string, std::string>* styleOver, bool down) {
  Rng rng = rng_for(ctx.src.seed, {zone.id, lot.id});
  std::string style = lot.style;
  if (!down && zone.use == "farm" && !zone.style) style = rng.chance(0.4) ? "barn" : "lodge";
  std::optional<std::string> forced;
  if (!down && styleOver) {
    auto it = styleOver->find("b-" + lot.id);
    if (it == styleOver->end()) it = styleOver->find("b-" + lot.id + "-a");
    if (it != styleOver->end()) forced = it->second;
  }
  if (forced) style = *forced;
  const auto& cfg = style_cfg(style);
  LotPlan plan;
  plan.lot = lot; plan.zone = zone.id;
  const int row = lot.row ? *lot.row : 0;
  const double dens = lot.isExplicit ? 1 : density_of(zone) * (row >= 1 ? 0.9 : 1);
  if (!rng.chance(dens)) { plan.vacant = true; return plan; }
  const double side = fit_side(style, lot.w);
  const auto fs = fit_setback(style, lot.d);
  const double rear = fs.rear;
  const bool parkWant = row == 0 && lot.d - js::max(fs.front, 12) - rear >= 8 && (cfg.park == "lot" || (cfg.park == "forecourt" && rng.chance(park_p(style))));
  const double front = parkWant ? js::max(fs.front, 12) : fs.front;
  const double maxD = lot.d - front - rear;
  const int n = style == "apartment" && lot.w >= 56 ? 2 : 1;
  const bool toward = row >= 1 && lot.rowLast != std::optional<bool>(false);
  const double cor = lot.corridor && !toward ? *lot.corridor : 0;
  const double wCap = js::min((lot.w - 2 * side - (n - 1) * 6) / n, cor != 0 ? lot.w - side - kCorridorW : js::kInf);
  double w = js::min(rng.range(cfg.w[0], cfg.w[1]), wCap);
  double d = js::min(rng.range(cfg.d[0], cfg.d[1]), maxD);
  const auto area = [](double ww, double dd) { return (ww - 2 * kWallThick) * (dd - 2 * kWallThick); };
  if (area(w, d) < cfg.minInterior) { w = js::min(wCap, w * 1.25); d = js::min(maxD, d * 1.25); }
  if (w < js::min(cfg.w[0], 7) - 0.01 || d < 5.9 || area(w, d) < cfg.minInterior * 0.8) {
    const auto fb = fallback_style(style);
    if (fb && !forced && !lot.isExplicit) { Lot l2 = lot; l2.style = *fb; return plan_lot(ctx, l2, zone, axes, styleOver, true); }
    plan.rej = LotRej{lot.id, "too-small", "대지(" + js::to_fixed(lot.w, 0) + "×" + js::to_fixed(lot.d, 0) + ")가 " + style + " 의 최소 실내 면적(" + js::num(cfg.minInterior) + "㎡)을 못 채운다"};
    return plan;
  }
  plan.parkKind = parkWant ? (cfg.park == "lot" ? "lot" : "forecourt") : "";
  plan.parkDepth = front;
  const double rot = facing_rot(lot.vx, lot.vz);
  const double floors0 = rng.weighted(std::span<const double>(cfg.floors), std::span<const double>(cfg.fw));
  for (int k = 0; k < n; ++k) {
    const double slotW = lot.w / n, aMax = js::max(0, slotW / 2 - w / 2 - side);
    double a = (n == 2 ? (k == 0 ? -1 : 1) * slotW / 2 : 0) + (rng.range(-1, 1) * js::min(aMax, lot.w * 0.15)) * (n == 2 ? 0.3 : 1);
    if (lot.corridor && n == 1) a = (toward ? 1 : -1) * *lot.corridor * js::max(0, lot.w / 2 - side - w / 2);
    const double bFront = style == "apartment" ? lot.d - rear - d : front + (rng.chance(0.3) ? js::min(2, js::max(0, maxD - d)) : 0);
    const bool fixedA = lot.corridor && n == 1;
    const double aMax2 = js::max(0, slotW / 2 - w / 2 - side);
    Obb o{0, 0, 0, 0, rot};
    SiteCheck sc{"", "", 0};
    bool done = false;
    for (const double k2 : {1.0, 0.85, 0.72}) {
      for (const double sb : {0.0, 0.5, 1.0}) {
        for (const double sa : {0.0, 1.0, -1.0}) {
          if (fixedA && sa != 0) continue;
          const double ww = w * k2, dd = d * k2;
          if (ww < js::min(cfg.w[0], 7) - 0.01 || dd < 5.9) continue;
          const double aa = a + sa * js::max(0, aMax2 + (w - ww) / 2) * 0.9, bb = style == "apartment" ? bFront + (d - dd) : bFront + sb * js::max(0, maxD - dd);
          const double c2 = bb + dd / 2;
          o = Obb{lot.cx + lot.ux * aa + lot.vx * (-lot.d / 2 + c2), lot.cz + lot.uz * aa + lot.vz * (-lot.d / 2 + c2), ww / 2, dd / 2, rot};
          sc = site_check(ctx, o);
          if (sc.code.empty()) { done = true; break; }
        }
        if (done) break;
      }
      if (done) break;
    }
    if (!sc.code.empty()) { plan.rej = LotRej{lot.id, sc.code, sc.msg}; plan.buildings.clear(); plan.pads.clear(); return plan; }
    double floors = floors0;
    // 구역 높이 규칙 (에디터의 city.zone.rules): 층수를 [최소, 최대]로 묶는다
    if (zone.floors) floors = js::min(js::max(floors, (*zone.floors)[0]), (*zone.floors)[1]);
    const double scy = sc.y;
    const auto topOf = [&](double f) { return scy + f * cfg.floorH + kRoofExtra; };
    const double cap = sight_cap(ctx, axes, o);
    if (cap - sc.y < 6) {
      plan.rej = LotRej{lot.id, "no-build", "시선 축 회랑: 높이 상한이 지면 위 " + js::to_fixed(js::max(0, cap - sc.y), 1) + "m 로 6m 미만"};
      plan.buildings.clear(); plan.pads.clear(); return plan;
    }
    while (floors > 1 && topOf(floors) > cap) floors--;
    if (const auto hit = sight_block(ctx, axes, o, topOf(floors))) {
      plan.rej = LotRej{lot.id, "sight-axis", "1층도 시선 축 " + *hit + " 을 가린다"};
      plan.buildings.clear(); plan.pads.clear(); return plan;
    }
    const std::string id = n == 2 ? "b-" + lot.id + "-" + (k == 0 ? "a" : "b") : "b-" + lot.id;
    Json src = make_building(id, lot, style, rng, o, floors, sc.y);
    plan.buildings.push_back(PlacedBuilding{std::move(src), o, topOf(floors), lot.id, zone.id});
    plan.pads.push_back(make_pad("pad-" + id, o, sc.y));
  }
  return plan;
}

ExplicitOut explicit_building(const PlaceCtx& ctx, const Json& b, const std::string& zone) {
  const Obb o{b.num("x", 0), b.num("z", 0), b.num("w", 0) / 2, b.num("d", 0) / 2, b.num("rot", 0)};
  const auto sc = site_check(ctx, o);
  const Json& gy = b["groundY"];
  const double y = gy.is_num() ? gy.as_num() : sc.y;
  const auto& cfg = style_cfg(b.str("style", "house"));
  Json src = b;
  Json in = b["interior"].is_obj() ? b["interior"] : Json::object();
  if (!in["floorY"].is_num()) in.set("floorY", y);
  src.set("interior", in);
  src.set("groundY", y);
  const double floors = b.num("floors", 0);
  const double fh = js::orv(b["interior"].num("floorH", 0), cfg.floorH);
  ExplicitOut out{PlacedBuilding{std::move(src), o, y + floors * fh + kRoofExtra, b.str("parcel"), zone}, make_pad("pad-" + b.str("id"), o, y), std::nullopt};
  if (!sc.code.empty()) out.warn = b.str("id") + ": " + sc.msg;
  return out;
}

void apply_exceptions(const PlaceCtx& ctx, std::vector<PlacedBuilding*>& list, const std::vector<ExceptionSource>& ex, std::vector<LotRej>& out) {
  for (const auto& e : ex) {
    if (e.kind == "noBuild") continue;
    PlacedBuilding* pb = nullptr;
    for (auto* p : list) if (p->src.str("id") == e.target) { pb = p; break; }
    if (!pb) continue;
    if (e.kind == "style") {
      const auto& cfg = style_cfg(e.style);
      pb->src.set("style", e.style);
      Json in = pb->src["interior"];
      in.set("floorH", cfg.floorH);
      pb->src.set("interior", std::move(in));
    } else {
      const double rot = e.rot ? *e.rot : pb->src.num("rot", 0);
      Obb o = pb->obb;
      o.cx = e.x; o.cz = e.z; o.rot = rot;
      const auto sc = site_check(ctx, o);
      if (!sc.code.empty()) out.push_back(LotRej{pb->src.str("id"), "fixed-site", "고정 위치가 대지 조건을 어긴다: " + sc.msg});
      pb->src.set("x", r2(e.x)); pb->src.set("z", r2(e.z)); pb->src.set("rot", r2(rot));
      pb->obb = o;
    }
  }
}

// ───────── parking.ts ─────────
namespace {
constexpr double kSlotSlope = 0.1, kPerpW = 2.5, kPerpD = 5.0, kParW = 2.3;
double yaw_deg(double dx, double dz) { return jsmath::atan2(dx, dz) / kRad; }
Json mk_slot(const PlaceCtx& ctx, const std::string& id, const char* kind, const Obb& o, double forward, int layer) {
  const bool occ = rng_for(ctx.src.seed, {"veh", id}).chance(ctx.opts.occupancy ? *ctx.opts.occupancy : 0.8);
  Json s = Json::object();
  s.set("id", id); s.set("x", r2(o.cx)); s.set("y", r2(ctx.ground_y(o.cx, o.cz))); s.set("z", r2(o.cz)); s.set("rot", r2(forward));
  s.set("kind", kind); s.set("layer", layer);
  if (occ) s.set("vehicleId", "v-" + id);
  return s;
}
void add_slot_obstacle(PlaceCtx& ctx, const std::string& id, const Obb& o) {
  Obstacle ob; ob.owner = id; ob.kind = "parking"; ob.obb = o; ob.y0 = -1e9; ob.y1 = 1e9;
  ctx.add_obstacle(std::move(ob));
}
}  // namespace
std::optional<std::string> slot_blocked(const PlaceCtx& ctx, const Obb& o, bool ignoreRoad) {
  const auto cs = corners(o);
  std::vector<P2> pts(cs.begin(), cs.end());
  pts.push_back({o.cx, o.cz});
  for (const auto& p : pts) {
    if (!ctx.in_bounds(p[0], p[1])) return "outside-bounds";
    if (ctx.in_junction(p[0], p[1]) >= 0) return "junction";
    if (!ignoreRoad)
      for (const auto& h : ctx.hits(p[0], p[1], 0.1)) if (h.dist < h.e5 + 0.1) return "road";
  }
  for (const auto* ob : ctx.obstacles(o.cx, o.cz, js::max(o.hw, o.hd) + 0.5, -1e9, 1e9, {"building", "parking"}))
    if (ob->obb && obb_overlap(o, *ob->obb)) return "overlap";
  const auto rep = site_report(ctx.terrain, o.cx, o.cz, o.hw * 2, o.hd * 2, o.rot, kSlotSlope, 1e9);
  if (rep.okSlope) return std::nullopt;
  return "slope";
}
LotParking lot_parking(PlaceCtx& ctx, const LotPlan& plan) {
  const auto& lot = plan.lot;
  LotParking res;
  if (plan.parkKind.empty() || plan.buildings.empty()) return res;
  if (plan.parkDepth < 0.5 + kAisle + kPerpD + 0.3) return res;
  const double bC = 0.5 + kAisle + kPerpD / 2;
  const int n = static_cast<int>(std::floor((lot.w - 6) / kPerpW));
  const double rotCar = yaw_deg(lot.vx, lot.vz), rotOb = jsmath::atan2(-lot.uz, lot.ux) / kRad;
  Rng rng = rng_for(ctx.src.seed, {"pk", lot.id});
  for (int k = 0; k < n; ++k) {
    const double a = (k - (n - 1) / 2.0) * kPerpW;
    const Obb o{lot.cx + lot.ux * a + lot.vx * (-lot.d / 2 + bC), lot.cz + lot.uz * a + lot.vz * (-lot.d / 2 + bC), kPerpW / 2, kPerpD / 2, rotOb};
    if (slot_blocked(ctx, o)) continue;
    const std::string id = "pl-" + lot.id + "-" + std::to_string(k);
    res.slots.push_back(mk_slot(ctx, id, "perpendicular", o, rotCar + (rng.chance(0.25) ? 180 : 0), 0));
    add_slot_obstacle(ctx, id, o);
  }
  res.drive = Interval{lot.sMid - kDrivewayW / 2 - 0.8, lot.sMid + kDrivewayW / 2 + 0.8, "driveway", lot.side};
  return res;
}
std::vector<Json> street_parking(PlaceCtx& ctx, int ri, const std::vector<Interval>& drives) {
  const auto& r = ctx.roads[static_cast<std::size_t>(ri)];
  std::vector<Json> out;
  for (const std::string side : {"left", "right"}) {
    const bool right = side == "right";
    std::vector<std::array<double, 2>> forb;
    if (const auto it = ctx.arms.find(ri); it != ctx.arms.end())
      for (const auto& a : it->second) forb.push_back({a.s0 - kStreetClear, a.s1 + kStreetClear});
    for (const auto& d : drives) if (d.side == side || d.side == "both") forb.push_back({d.s0, d.s1});
    for (const auto& rs : ctx.opts.reserve)
      if (rs.road == r.id && (rs.side.empty() || rs.side == "both" || rs.side == side)) forb.push_back({rs.s0, rs.s1});
    std::stable_sort(forb.begin(), forb.end(), [](const auto& a, const auto& b) { return a[0] - b[0] < 0; });
    for (int k = 0; (k + 1) * kBayLen <= r.length + 1e-6; ++k) {
      const double s0 = k * kBayLen, s1 = s0 + kBayLen, sm = (s0 + s1) / 2;
      bool bad = false;
      for (const auto& f : forb) if (f[1] > s0 && f[0] < s1) { bad = true; break; }
      if (bad) continue;
      bool ok = true;
      for (const double s : {s0, sm, s1}) {
        const auto p = point_at(r, s);
        const auto e = side_edges(p.sec.data(), right);
        const auto& seg = r.segs[static_cast<std::size_t>(p.seg)];
        if (p.sec[right ? sec::kParkR : sec::kParkL] < 2.0 || e.e2 - e.e1 < 2.0 || seg.kind != "ground" || seg.layer != 0) { ok = false; break; }
      }
      if (!ok) continue;
      const auto p = point_at(r, sm);
      const auto e = side_edges(p.sec.data(), right);
      const double lat = (e.e1 + e.e2) / 2;
      const auto c = ctx.at(ri, sm, right ? lat : -lat);
      const double fx = right ? p.tx : -p.tx, fz = right ? p.tz : -p.tz;
      const Obb o{c.x, c.z, kParW / 2, kBayLen / 2, jsmath::atan2(p.tx, p.tz) / kRad};
      const std::string id = "ps-" + r.id + "-" + side.substr(0, 1) + "-" + std::to_string(k);
      if (slot_blocked(ctx, o, true)) continue;
      out.push_back(mk_slot(ctx, id, "parallel", o, yaw_deg(fx, fz), 0));
      add_slot_obstacle(ctx, id, o);
    }
  }
  return out;
}
std::vector<Json> anchor_parking(PlaceCtx& ctx, const AnchorSource& a, int cols, int rows) {
  const double rot = a.rot ? *a.rot : 0, th = rot * kRad, fx = jsmath::sin(th), fz = jsmath::cos(th), ux = jsmath::cos(th), uz = -jsmath::sin(th);
  std::vector<Json> out;
  const double y0 = a.flattenRadius + 8;
  for (int rI = 0; rI < rows; ++rI)
    for (int c = 0; c < cols; ++c) {
      const double aL = (c - (cols - 1) / 2.0) * kPerpW, bL = y0 + rI * (kPerpD + (rI % 2 ? 0 : kAisle)) + kPerpD / 2;
      const Obb o{a.x + ux * aL + fx * bL, a.z + uz * aL + fz * bL, kPerpW / 2, kPerpD / 2, rot};
      if (slot_blocked(ctx, o)) continue;
      const std::string id = "pa-" + a.id + "-" + std::to_string(rI) + "-" + std::to_string(c);
      out.push_back(mk_slot(ctx, id, "perpendicular", o, rot + (rI % 2 ? 180 : 0), 0));
      add_slot_obstacle(ctx, id, o);
    }
  return out;
}
}  // namespace prism::city
