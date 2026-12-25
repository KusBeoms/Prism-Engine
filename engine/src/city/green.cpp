// city/gen/green.ts + colliders.ts 이식: 구역 녹지율 목표까지 푸아송 원반 나무 + 경계 숲 띠, 충돌체·배치 변환.
#include <algorithm>

#include "prism/city/placement.hpp"
#include "prism/city/rng.hpp"
#include "prism/city/terrain.hpp"

namespace prism::city {
namespace {
double mean_crown(std::string_view name) { const auto* s = species(name); return (s->crown[0] + s->crown[1]) / 2; }
double crown_of_asset(const std::string& a) { return mean_crown(a.find("pine") != std::string::npos ? "pine" : "round"); }
const GreenRule* rule_for(const std::vector<GreenRule>& rules, const ZoneSource& z) {
  for (const auto& r : rules) if (r.zone && *r.zone == z.id) return &r;
  for (const auto& r : rules)
    if (!r.zone && r.zoneUse && *r.zoneUse == z.use && (r.kind == "lawn" || r.kind == "forest" || r.kind == "shrub")) return &r;
  return nullptr;
}
struct Grid {
  double x0, z0;
  int cols, rows;
  std::vector<std::uint8_t> avail, cov;
  explicit Grid(const std::array<double, 4>& bb)
      : x0(bb[0]), z0(bb[1]), cols(static_cast<int>(js::max(1, std::ceil((bb[2] - bb[0]) / kGreenCell)))),
        rows(static_cast<int>(js::max(1, std::ceil((bb[3] - bb[1]) / kGreenCell)))),
        avail(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows)), cov(avail.size()) {}
  int stamp(double x, double z, double r) {
    int n = 0;
    const int i0 = static_cast<int>(js::max(0, std::floor((x - r - x0) / kGreenCell))), i1 = static_cast<int>(js::min(cols - 1, std::floor((x + r - x0) / kGreenCell)));
    const int j0 = static_cast<int>(js::max(0, std::floor((z - r - z0) / kGreenCell))), j1 = static_cast<int>(js::min(rows - 1, std::floor((z + r - z0) / kGreenCell)));
    for (int j = j0; j <= j1; ++j)
      for (int i = i0; i <= i1; ++i) {
        const double cx = x0 + (i + 0.5) * kGreenCell, cz = z0 + (j + 0.5) * kGreenCell;
        if ((cx - x) * (cx - x) + (cz - z) * (cz - z) > r * r) continue;
        const auto k = static_cast<std::size_t>(j * cols + i);
        if (avail[k] && !cov[k]) { cov[k] = 1; n++; }
      }
    return n;
  }
};
std::array<double, 4> bbox_of(const std::vector<P2>& p) {
  std::array<double, 4> b{js::kInf, js::kInf, -js::kInf, -js::kInf};
  for (const auto& q : p) { b[0] = js::min(b[0], q[0]); b[1] = js::min(b[1], q[1]); b[2] = js::max(b[2], q[0]); b[3] = js::max(b[3], q[1]); }
  return b;
}
bool tree_ok(const PlaceCtx& ctx, const std::vector<SightAxis>& axes, double x, double z, double trunk, double h, double clr) {
  if (!ctx.in_bounds(x, z) || ctx.in_junction(x, z) >= 0) return false;
  for (const auto& t : ctx.hits(x, z, trunk)) if (t.dist - trunk < t.e5 + 0.8) return false;
  if (ctx.slope(x, z) > kTreeMaxSlope) return false;
  if (!ctx.obstacles(x, z, trunk + clr, -1e9, 1e9, {"building", "parking", "prop"}).empty()) return false;
  return !tree_blocks(ctx, axes, x, z, ctx.ground_y(x, z) + h);
}
struct Tree { Placement pl; double crown, trunk; };
Tree mk_tree(const PlaceCtx& ctx, const std::string& id, const std::string& owner, Rng& rng, std::string_view name, double x, double z) {
  const auto* sp = species(name);
  const double crown = rng.range(sp->crown[0], sp->crown[1]), scale = crown / mean_crown(name), trunk = sp->trunk * scale;
  const double y = ctx.ground_y(x, z);
  Placement p;
  p.id = id; p.asset = std::string(sp->asset); p.kind = "tree"; p.x = r2(x); p.y = r2(y); p.z = r2(z);
  p.rot = r2(rng.range(0, 360)); p.scale = r2(scale); p.owner = owner;
  return {p, crown, trunk};
}
void add_tree_obstacle(PlaceCtx& ctx, const Tree& t, double x, double z) {
  Obstacle o;
  o.owner = t.pl.id; o.kind = "prop"; o.cx = x; o.cz = z; o.r = t.trunk; o.y0 = t.pl.y; o.y1 = t.pl.y + 6;
  ctx.add_obstacle(std::move(o));
}
}  // namespace

std::string coverage_key(const ZoneSource& z) {
  const auto st = zone_style(z);
  if (st && coverage_tab(*st)) return *st;
  return coverage_tab(z.use) ? z.use : "residential";
}

StreetTree street_tree(const PropRec& t) { return {t.x, t.z, crown_of_asset(t.asset) * t.scale}; }

GreenOut green_zones(PlaceCtx& ctx, const std::vector<ZoneSource>& zones, const std::vector<StreetTree>& streetTrees, const std::vector<SightAxis>& axes) {
  GreenOut out;
  for (const auto& zone : zones) green_zone(ctx, zone, zones, streetTrees, axes, 0, out);
  return out;
}
void green_zone(PlaceCtx& ctx, const ZoneSource& zone, const std::vector<ZoneSource>& zones, const std::vector<StreetTree>& streetTrees, const std::vector<SightAxis>& axes,
                std::size_t before, GreenOut& out, GreenAvail* avail, const ReadTrack* changed) {
  const double cap = (ctx.opts.maxTrees ? *ctx.opts.maxTrees : 80000) - static_cast<double>(before);
  std::vector<const ZoneSource*> water;
  for (const auto& z : zones) if (z.use == "water") water.push_back(&z);
  if (zone.use == "water") return;
  const std::string key = coverage_key(zone);
  const auto& tab = *coverage_tab(key);
  const GreenRule* rule = rule_for(ctx.src.greenery, zone);
  double target = tab[1];
  if (auto it = ctx.opts.coverage.find(zone.id); it != ctx.opts.coverage.end()) target = it->second;
  else if (auto it2 = ctx.opts.coverage.find(key); it2 != ctx.opts.coverage.end()) target = it2->second;
  else if (rule && rule->coverage) target = *rule->coverage;
  const auto& poly = zone.poly;
  const auto bb = bbox_of(poly);
  Grid g(bb);
  Rng rng = rng_for(ctx.src.seed, {"green", zone.id});
  int availN = 0;
  GreenAvail fresh;
  if (!avail) avail = &fresh;
  const bool have = changed && avail->cell.size() == g.avail.size();
  if (!have) avail->cell.assign(g.avail.size(), GreenAvail::kNo);
  constexpr double kReach = 0.4;
  for (int j = 0; j < g.rows; ++j)
    for (int i = 0; i < g.cols; ++i) {
      const double x = g.x0 + (i + 0.5) * kGreenCell, z = g.z0 + (j + 0.5) * kGreenCell;
      std::uint8_t& known = avail->cell[static_cast<std::size_t>(j * g.cols + i)];
      if (have) {
        if (known == GreenAvail::kNever) continue;
        if (!changed->roads.hits(x, z, x, z) && !changed->things.hits(x - kReach, z - kReach, x + kReach, z + kReach)) {
          // 읽은 자리는 그대로 적는다
          if (ctx.track) ctx.track->roads.mark(x, z, x, z), ctx.track->things.mark(x - kReach, z - kReach, x + kReach, z + kReach);
          if (known == GreenAvail::kYes) g.avail[static_cast<std::size_t>(j * g.cols + i)] = 1, availN++;
          continue;
        }
      }
      known = GreenAvail::kNever;
      if (!point_in_polygon(x, z, poly)) continue;
      bool inWater = false;
      for (const auto* w : water) if (point_in_polygon(x, z, w->poly)) { inWater = true; break; }
      if (inWater) continue;
      known = GreenAvail::kNo;
      if (ctx.in_junction(x, z) >= 0) continue;
      bool onRoad = false;
      for (const auto& h : ctx.hits(x, z, 0)) if (h.dist < h.e4) { onRoad = true; break; }
      if (onRoad) continue;
      if (!ctx.obstacles(x, z, kReach, -1e9, 1e9, {"building", "parking"}).empty()) continue;
      known = GreenAvail::kYes;
      g.avail[static_cast<std::size_t>(j * g.cols + i)] = 1;
      availN++;
    }
  double covered = 0;
  for (const auto& t : streetTrees)
    if (t.x > bb[0] - kStreetTreeReach && t.x < bb[2] + kStreetTreeReach && t.z > bb[1] - kStreetTreeReach && t.z < bb[3] + kStreetTreeReach) covered += g.stamp(t.x, t.z, t.r);
  int n = 0;
  const double nTotal = static_cast<double>(out.trees.size());
  if (availN > 0 && covered / availN < target && nTotal < cap) {
    const bool dense = zone.use == "park" || zone.use == "nature";
    const double rmin = dense ? 3.0 : zone.use == "residential" || zone.use == "farm" ? 4.5 : 5.5;
    const double mix0 = zone.use == "nature" ? 0.4 : zone.use == "park" ? 0.7 : 0.85;
    std::vector<std::string> sps;
    if (rule) for (const auto& s : rule->species) if (species(s)) sps.push_back(s);
    const double cell = rmin / std::sqrt(2.0);
    std::map<long long, std::vector<P2>> grid;
    const double darts = js::min(60000, std::ceil(3 * ((bb[2] - bb[0]) * (bb[3] - bb[1])) / (rmin * rmin)));
    const double clr = rule ? rule->clearance : 1.2;
    for (int d = 0; d < darts && covered / availN < target && static_cast<double>(out.trees.size()) < cap && n < 4000; ++d) {
      const double x = rng.range(bb[0], bb[2]), z = rng.range(bb[1], bb[3]);
      const long long ci = static_cast<long long>(std::floor((x - bb[0]) / cell)), cj = static_cast<long long>(std::floor((z - bb[1]) / cell));
      bool near = false;
      for (long long a = ci - 2; a <= ci + 2 && !near; ++a)
        for (long long b = cj - 2; b <= cj + 2 && !near; ++b) {
          const auto it = grid.find(a * 100003 + b);
          if (it == grid.end()) continue;
          for (const auto& q : it->second)
            if ((q[0] - x) * (q[0] - x) + (q[1] - z) * (q[1] - z) < rmin * rmin) { near = true; break; }
        }
      if (near || !point_in_polygon(x, z, poly)) continue;
      const long long ai = static_cast<long long>(std::floor((x - g.x0) / kGreenCell)), aj = static_cast<long long>(std::floor((z - g.z0) / kGreenCell));
      const long long ak = aj * g.cols + ai;
      if (ai < 0 || aj < 0 || ak < 0 || ak >= static_cast<long long>(g.avail.size()) || !g.avail[static_cast<std::size_t>(ak)]) continue;
      const std::string name = !sps.empty() ? rng.pick(std::span<const std::string>(sps)) : rng.chance(mix0) ? "round" : "pine";
      const Tree t = mk_tree(ctx, "tr-" + zone.id + "-" + js::num(n), "zone:" + zone.id, rng, name, x, z);
      if (!tree_ok(ctx, axes, x, z, t.trunk, species(name)->h * (t.crown / mean_crown(name)), clr)) continue;
      grid[ci * 100003 + cj].push_back({x, z});
      covered += g.stamp(x, z, t.crown);
      n++;
      out.trees.push_back(t.pl);
      add_tree_obstacle(ctx, t, x, z);
    }
  }
  const double cov = availN ? covered / availN : 0;
  out.report.push_back({zone.id, key, target, tab[0], tab[2], cov, availN * kGreenCell * kGreenCell, n, availN > 0 && cov < js::min(target, tab[0]) - 1e-9});
}

std::vector<Placement> edge_forest(PlaceCtx& ctx, const std::vector<ZoneSource>& zones, const std::vector<SightAxis>& axes, double budget) {
  const double band = ctx.opts.edgeBand ? *ctx.opts.edgeBand : 22;
  std::vector<Placement> out;
  if (band <= 0) return out;
  Rng rng = rng_for(ctx.src.seed, {"green", "~edge"});
  const auto& b = ctx.bounds;
  std::vector<const ZoneSource*> build;
  std::vector<std::array<double, 4>> boxes;
  for (const auto& z : zones)
    if (z.use != "park" && z.use != "nature" && z.use != "water") { build.push_back(&z); boxes.push_back(bbox_of(z.poly)); }
  auto closed = b;
  if (!b.empty()) closed.push_back(b[0]);
  int n = 0;
  for (std::size_t e = 0; e < b.size() && static_cast<double>(out.size()) < budget; ++e) {
    const auto& a = b[e];
    const auto& c = b[(e + 1) % b.size()];
    const double L = js::hypot(c[0] - a[0], c[1] - a[1]);
    if (L < 1) continue;
    const double tx = (c[0] - a[0]) / L, tz = (c[1] - a[1]) / L;
    double nx = -tz, nz = tx;
    const double mx = (a[0] + c[0]) / 2 + nx * 2, mz = (a[1] + c[1]) / 2 + nz * 2;
    if (!ctx.in_bounds(mx, mz)) { nx = -nx; nz = -nz; }
    for (double t = 0; t < L && static_cast<double>(out.size()) < budget; t += 2.6)
      for (int row = 0; row < 3; ++row) {
        const double d = rng.range(1.2, band), u = t + rng.range(-1.3, 1.3), x = a[0] + tx * u + nx * d, z = a[1] + tz * u + nz * d;
        if (!ctx.in_bounds(x, z) || dist_to_polyline(x, z, closed) < 1.0) continue;
        bool inBuild = false;
        for (std::size_t k = 0; k < build.size(); ++k)
          if (x >= boxes[k][0] && x <= boxes[k][2] && z >= boxes[k][1] && z <= boxes[k][3] && point_in_polygon(x, z, build[k]->poly)) { inBuild = true; break; }
        if (inBuild) continue;
        const std::string name = rng.chance(0.4 + 0.3 * (1 - d / band)) ? "pine" : "round";
        const Tree tr = mk_tree(ctx, "te-" + js::num(n), "zone:~edge", rng, name, x, z);
        if (!tree_ok(ctx, axes, x, z, tr.trunk, species(name)->h, 2.0)) continue;
        n++;
        out.push_back(tr.pl);
        add_tree_obstacle(ctx, tr, x, z);
      }
  }
  return out;
}

// ───────── 충돌체 ─────────
namespace {
Json circle(double cx, double cz, double r) { Json s = Json::object(); s.set("t", "circle"); s.set("cx", cx); s.set("cz", cz); s.set("r", r); return s; }
Json obb_shape(double cx, double cz, double hw, double hd, double rot) {
  Json s = Json::object(); s.set("t", "obb"); s.set("cx", cx); s.set("cz", cz); s.set("hw", hw); s.set("hd", hd); s.set("rotDeg", rot); return s;
}
Json collider(const std::string& owner, Json shape, double y0, double y1) {
  Json c = Json::object(); c.set("owner", owner); c.set("shape", std::move(shape)); c.set("y0", y0); c.set("y1", y1); c.set("required", true); return c;
}
double num_or(const Json& j, double d) { return j.is_num() ? j.as_num() : d; }
}  // namespace
Json prop_collider(const PropRec& p) {
  Json shape = p.obb ? obb_shape(p.obb->cx, p.obb->cz, p.obb->hw, p.obb->hd, p.obb->rot) : circle(p.x, p.z, p.r);
  return collider(p.owner, std::move(shape), r2(p.y), r2(p.y + js::min(p.h, p.kind == "tree" ? 3 : p.h)));
}
Json tree_collider(const Placement& t) {
  const double trunk = species(t.asset.find("pine") != std::string::npos ? "pine" : "round")->trunk;
  return collider(t.owner, circle(t.x, t.z, r2(trunk * (t.scale ? *t.scale : 1))), t.y, r2(t.y + 3));
}
Json building_collider(const PlacedBuilding& b) {
  const auto& s = b.src;
  const double y = s["groundY"].is_num() ? s["groundY"].as_num() : num_or(s["interior"]["floorY"], 0);
  return collider(s["id"].as_str(), obb_shape(s["x"].as_num(), s["z"].as_num(), r2(s["w"].as_num() / 2), r2(s["d"].as_num() / 2), s["rot"].as_num()), r2(y - 0.5), r2(b.top));
}
Placement prop_placement(const PropRec& p) {
  Placement o;
  o.id = p.id; o.asset = p.asset; o.kind = p.kind; o.x = p.x; o.y = p.y; o.z = p.z; o.rot = p.rot;
  if (p.scale != 1) o.scale = p.scale;
  o.owner = p.owner;
  return o;
}
Placement building_placement(const PlacedBuilding& b) {
  const auto& s = b.src;
  Placement o;
  o.id = s["id"].as_str(); o.asset = "building." + s["style"].as_str(); o.kind = "building";
  o.x = s["x"].as_num(); o.y = r2(num_or(s["groundY"], 0)); o.z = s["z"].as_num(); o.rot = s["rot"].as_num(); o.owner = s["id"].as_str();
  return o;
}
}  // namespace prism::city
