// city/gen/place.ts + assemble.ts + build.ts(buildCity/finish) 이식.
#include <algorithm>
#include <set>
#include <string_view>
#include <unordered_map>

#include "prism/city/bytes.hpp"
#include "prism/city/city_build.hpp"
#include "prism/city/port.hpp"

namespace prism::city {
namespace {
const std::string& bid(const PlacedBuilding& b) { return b.src["id"].as_str(); }
double ground_of(const PlacedBuilding& b) { return b.src.num("groundY", 0); }
void reserve_route(PlaceCtx& ctx, const PlacedBuilding& b, const std::vector<P2>& path) {
  const double gy = ground_of(b);
  for (std::size_t i = 0; i + 1 < path.size(); ++i) {
    const double ax = path[i][0], az = path[i][1], bx = path[i + 1][0], bz = path[i + 1][1];
    const double L = js::hypot(bx - ax, bz - az), n = js::max(1, std::ceil(L / 2));
    for (int k = 0; k < n; ++k) {
      Obstacle o;
      o.owner = "acc-" + bid(b); o.kind = "prop"; o.cx = ax + (bx - ax) * k / n; o.cz = az + (bz - az) * k / n; o.r = 1.0; o.y0 = gy - 1; o.y1 = gy + 4;
      ctx.add_obstacle(std::move(o));
    }
  }
}
ZoneRes empty_res(const ZoneSource& z) { ZoneRes r; r.zone = z; return r; }
template <class T>
void append(std::vector<T>& a, const std::vector<T>& b) { a.insert(a.end(), b.begin(), b.end()); }
ZoneRes merge_res(const ZoneRes& a, const ZoneRes& b) {
  ZoneRes r = a;
  append(r.lots, b.lots); append(r.plans, b.plans); append(r.rej, b.rej); r.tried += b.tried; append(r.slots, b.slots);
  append(r.drives, b.drives); append(r.pads, b.pads); append(r.buildings, b.buildings);
  return r;
}

ZoneRes run_zone(PlaceCtx& ctx, const ZoneSource& zone, const std::vector<SightAxis>& axes, const std::map<std::string, std::string>& styleOver, bool autoLots,
                 const std::string& phase, std::vector<Lot>* prevLots) {
  ZoneRes res = empty_res(zone);
  if (autoLots) zone_lots(ctx, res, phase, prevLots);
  zone_buildings(ctx, res, axes, styleOver, phase);
  return res;
}
std::vector<DoorRef> door_refs(const PlaceCtx& ctx, const std::vector<const PlacedBuilding*>& list, std::vector<LotRej>& rej) {
  std::vector<DoorRef> out;
  for (const auto* b : list) if (auto d = door_ref(ctx, *b, rej)) out.push_back(std::move(*d));
  return out;
}

void finish_street(PlaceCtx& ctx, PlaceModel& model, const std::vector<SightAxis>& axes) {
  std::vector<const PlacedBuilding*> allB;
  for (const auto& b : model.expl.buildings) allB.push_back(&b);
  for (const auto& [id, z] : model.zones) for (const auto& b : z.buildings) allB.push_back(&b);
  std::map<int, std::vector<Interval>> drives;
  for (const auto& [id, z] : model.zones) for (const auto& d : z.drives) drives[d.first].push_back(d.second);
  for (int ri = 0; ri < static_cast<int>(ctx.roads.size()); ++ri) {
    static const std::vector<Interval> kNone;
    const auto it = drives.find(ri);
    model.streetPark[ri] = street_parking(ctx, ri, it == drives.end() ? kNone : it->second);
  }
  for (const auto& a : ctx.src.anchors) if (a.kind == "stadium") append(model.anchorPark, anchor_parking(ctx, a));
  std::vector<LotRej> rej;
  model.doors = door_refs(ctx, allB, rej);
  append(model.expl.rej, rej);
  std::vector<DoorIv> doorIv;
  std::unordered_map<std::string_view, const PlacedBuilding*> byId;  // 같은 id 는 처음 것
  for (const auto* x : allB) byId.emplace(bid(*x), x);
  for (const auto& d : model.doors) {
    const PlacedBuilding* b = byId.at(d.id);
    doorIv.push_back({d.ri, d.side, d.s, b->src["interior"]["door"].num("w", 0) / 2});
  }
  const auto rules = rules_of(ctx);
  auto pr = place_props(ctx, {&rules, &doorIv, &drives, &axes});
  model.props = std::move(pr.props);
  model.propRej = std::move(pr.rej);
  std::vector<StreetTree> streetTrees;
  for (const auto& p : model.props) if (p.kind == "tree") streetTrees.push_back(street_tree(p));
  auto g = green_zones(ctx, ctx.src.zones, streetTrees, axes);
  model.trees.clear();
  model.green.clear();
  for (const auto& t : g.trees) {
    const std::string id = t.owner.substr(5);
    auto it = std::find_if(model.trees.begin(), model.trees.end(), [&](const auto& e) { return e.first == id; });
    if (it == model.trees.end()) { model.trees.push_back({id, {}}); it = model.trees.end() - 1; }
    it->second.push_back(t);
  }
  model.green = g.report;
  const double budget = js::max(0, (ctx.opts.maxTrees ? *ctx.opts.maxTrees : 80000) - static_cast<double>(g.trees.size()));
  model.edge = edge_forest(ctx, ctx.src.zones, axes, budget);
}
}  // namespace

std::optional<std::string> style_of(const ZoneSource& z) { return z.id == kFreeZone ? std::optional<std::string>("house") : zone_style(z); }

void zone_lots(PlaceCtx& ctx, ZoneRes& res, const std::string& phase, std::vector<Lot>* prevLots) {
  const auto style = style_of(res.zone);
  if (!style) return;
  auto gl = gen_lots(ctx, res.zone, *style, phase, prevLots);
  append(res.lots, gl.lots); append(res.rej, gl.rej); res.tried += gl.tried;
}
void zone_buildings(PlaceCtx& ctx, ZoneRes& res, const std::vector<SightAxis>& axes, const std::map<std::string, std::string>& styleOver, const std::string& phase) {
  const ZoneSource& zone = res.zone;
  const auto style = style_of(zone);
  if (!style) return;
  if (phase != "back" && phase != "infill") {
    for (const auto& p : ctx.src.parcels) {
      const std::string pz = p.zone ? *p.zone : kFreeZone;
      bool known = false;
      for (const auto& z : ctx.src.zones) if (p.zone && z.id == *p.zone) { known = true; break; }
      if (pz != zone.id && !(zone.id == kFreeZone && !known)) continue;
      auto r = lot_from_parcel(ctx, p, *style);
      if (r.rej) { res.rej.push_back(*r.rej); continue; }
      const Lot& l = *r.lot;
      res.lots.push_back(l);
      Obstacle o;
      o.owner = l.id; o.kind = "lot"; o.obb = Obb{l.cx, l.cz, l.w / 2 - 0.05, l.d / 2 - 0.05, jsmath::atan2(-l.uz, l.ux) * 180 / js::kPi}; o.y0 = -1e9; o.y1 = 1e9;
      ctx.add_obstacle(std::move(o));
    }
  }
  std::set<std::string> hasB;
  for (const auto& b : ctx.src.buildings) { const auto p = b.str("parcel"); if (!p.empty()) hasB.insert(p); }
  for (const auto& lot : res.lots) {
    if (hasB.count(lot.id)) continue;
    auto pl = plan_lot(ctx, lot, zone, axes, &styleOver);
    if (pl.rej) res.rej.push_back(*pl.rej);
    res.plans.push_back(std::move(pl));
  }
  std::vector<PlacedBuilding*> all;
  for (auto& pl : res.plans) for (auto& b : pl.buildings) all.push_back(&b);
  apply_exceptions(ctx, all, ctx.src.exceptions, res.rej);
  std::set<std::string> backLots;
  std::map<std::string, int> rowOf;
  for (const auto& l : res.lots) {
    const int row = l.row ? *l.row : 0;
    if (row >= 1) backLots.insert(l.id);
    rowOf.emplace(l.id, row);
  }
  auto isBack = [&](const PlacedBuilding* b) { return backLots.count(b->lot) > 0; };
  for (auto* b : all) if (!isBack(b)) register_building(ctx, *b);
  std::vector<PlacedBuilding*> back;
  for (auto* b : all) if (isBack(b)) back.push_back(b);
  std::stable_sort(back.begin(), back.end(), [&](const PlacedBuilding* x, const PlacedBuilding* y) { return rowOf.at(x->lot) - rowOf.at(y->lot) < 0; });
  for (auto* b : back) {
    register_building(ctx, *b);
    const auto o = door_out(*b, 0.8);
    const auto t = door_target(ctx, o.x, o.z);
    std::optional<std::vector<P2>> rt;
    if (t) rt = route_around(ctx, {o.x, o.z}, {t->x, t->z}, b->obb);
    if (t && rt) {
      std::vector<P2> path{{o.x, o.z}};
      append(path, *rt);
      path.push_back({t->x, t->z});
      reserve_route(ctx, *b, path);
      continue;
    }
    ctx.remove_owner(bid(*b));
    ctx.remove_owner("acc-" + bid(*b));
    res.rej.push_back({b->lot, "no-access", "뒷줄 건물의 문에서 보도까지 갈 길이 없다"});
    b->lot = "";
  }
  std::vector<PlacedBuilding> kept;
  for (auto* b : all) if (!b->lot.empty()) kept.push_back(*b);
  for (auto& pl : res.plans) std::erase_if(pl.buildings, [](const PlacedBuilding& b) { return b.lot.empty(); });
  for (const auto& b : kept) res.pads.push_back(make_pad("pad-" + bid(b), b.obb, ground_of(b)));
  res.buildings = std::move(kept);
  for (const auto& pl : res.plans) {
    auto pk = lot_parking(ctx, pl);
    append(res.slots, pk.slots);
    if (pk.drive) res.drives.push_back({pl.lot.ri, *pk.drive});
  }
}

std::optional<DoorRef> door_ref(const PlaceCtx& ctx, const PlacedBuilding& b, std::vector<LotRej>& rej) {
  const auto o = door_out(b, 0.8);
  const auto t = door_target(ctx, o.x, o.z);
  if (!t) { rej.push_back({bid(b), "door-no-road", "문 근처(90m)에 도로가 없다"}); return std::nullopt; }
  return DoorRef{bid(b), o.x, o.z, t->ri, t->side, t->s, b.obb};
}

ZoneRes* PlaceModel::zone(const std::string& id) {
  for (auto& [k, v] : zones) if (k == id) return &v;
  return nullptr;
}

DoorOut door_out(const PlacedBuilding& b, double out) {
  const Json& d = b.src["interior"]["door"];
  const auto ax = axes_of(b.obb.rot);
  const std::string f = d.str("facing", "s");
  const P2 v = f == "s" ? ax.az : f == "n" ? P2{-ax.az[0], -ax.az[1]} : f == "e" ? ax.ax : P2{-ax.ax[0], -ax.ax[1]};
  const P2 p = to_world(b.obb, d.num("x", 0), d.num("z", 0));
  return {p[0] + v[0] * out, p[1] + v[1] * out, v[0], v[1]};
}

void register_building(PlaceCtx& ctx, const PlacedBuilding& b) {
  const double gy = ground_of(b);
  Obstacle bo;
  bo.owner = bid(b); bo.kind = "building"; bo.obb = b.obb; bo.y0 = gy - 2; bo.y1 = b.top;
  ctx.add_obstacle(std::move(bo));
  const double dw = b.src["interior"]["door"].num("w", 0);
  const auto f = door_out(b, 0);
  for (int k = 0; k < 10; ++k) {
    const double x = f.x + f.nx * 2 * k, z = f.z + f.nz * 2 * k;
    bool hit = false;
    for (const auto& h : ctx.hits(x, z, 0)) if (h.dist < h.e5 + 2.5) { hit = true; break; }
    if (hit) break;
    Obstacle o;
    o.owner = "acc-" + bid(b); o.kind = "prop"; o.cx = x; o.cz = z; o.r = js::max(1.0, dw / 2 + 0.3); o.y0 = gy - 1; o.y1 = gy + 4;
    ctx.add_obstacle(std::move(o));
  }
}

std::vector<PropRule> rules_of(const PlaceCtx& ctx) {
  const auto& src = ctx.src;
  std::vector<PropRule> rules;
  // propsMode "add" (C++ 판에서 더함): 기본 규칙을 두고 같은 id만 바꾸거나 더한다. 없으면 TS 판처럼 원본 규칙이 기본을 갈아 낀다
  if (src.json.str("propsMode") == "add") {
    if (ctx.opts.defaultProps) rules = default_props();
    for (const auto& p : src.props) {
      PropRule r;
      static_cast<PropProfile&>(r) = p;
      auto it = std::find_if(rules.begin(), rules.end(), [&](const PropRule& q) { return q.id == p.id; });
      if (it != rules.end()) *it = r;
      else rules.push_back(r);
    }
  } else if (!src.props.empty()) { for (const auto& p : src.props) { PropRule r; static_cast<PropProfile&>(r) = p; rules.push_back(r); } }
  else if (ctx.opts.defaultProps) rules = default_props();
  std::vector<const GreenRule*> street;
  for (const auto& g : src.greenery) if (g.kind == "streetTree" && g.roadClass) street.push_back(&g);
  if (!street.empty())
    std::erase_if(rules, [&](const PropRule& r) {
      if (r.kind != "tree") return false;
      for (const auto* g : street) if (*g->roadClass == r.roadClass) return true;
      return false;
    });
  for (const auto* g : street) {
    PropRule r;
    r.id = "green." + g->id; r.kind = "tree"; r.roadClass = *g->roadClass; r.side = "both"; r.spacing = g->spacing; r.offset = 0; r.clearance = g->clearance;
    r.band = "plant"; r.species = g->species;
    rules.push_back(r);
  }
  return rules;
}

std::map<std::string, std::string> style_overrides(const CitySource& src) {
  std::map<std::string, std::string> m;
  for (const auto& e : src.exceptions) if (e.kind == "style") m[e.target] = e.style;
  return m;
}
std::optional<ZoneSource> free_zone(const CitySource& src) {
  for (const auto& p : src.parcels) {
    if (p.zone && std::any_of(src.zones.begin(), src.zones.end(), [&](const ZoneSource& z) { return z.id == *p.zone; })) continue;
    ZoneSource free;
    free.id = kFreeZone; free.use = "residential";
    return free;
  }
  return std::nullopt;
}
ExplicitRes place_explicit(PlaceCtx& ctx) {
  ExplicitRes out;
  for (const auto& b : ctx.src.buildings) {
    auto e = explicit_building(ctx, b, "");
    out.buildings.push_back(std::move(e.pb));
    if (e.warn) out.warns.push_back(*e.warn);
  }
  std::vector<PlacedBuilding*> list;
  for (auto& b : out.buildings) list.push_back(&b);
  apply_exceptions(ctx, list, ctx.src.exceptions, out.rej);
  for (const auto& b : out.buildings) { register_building(ctx, b); out.pads.push_back(make_pad("pad-" + bid(b), b.obb, ground_of(b))); }
  return out;
}

PlaceModel place_all(PlaceCtx& ctx, const std::vector<SightAxis>& axes) {
  const auto& src = ctx.src;
  const auto styleOver = style_overrides(src);
  PlaceModel model;
  model.expl = place_explicit(ctx);
  auto set_zone = [&](const std::string& id, ZoneRes r) {
    if (auto* z = model.zone(id)) *z = std::move(r);
    else model.zones.push_back({id, std::move(r)});
  };
  for (const auto& z : src.zones) set_zone(z.id, run_zone(ctx, z, axes, styleOver, true, "front", nullptr));
  for (const char* phase : {"back", "infill"})
    for (const auto& z : src.zones) {
      ZoneRes* prev = model.zone(z.id);
      ZoneRes r = run_zone(ctx, z, axes, styleOver, true, phase, &prev->lots);
      *prev = merge_res(*prev, r);
    }
  if (const auto free = free_zone(src)) {
    set_zone(kFreeZone, run_zone(ctx, *free, axes, styleOver, false, "all", nullptr));
  }
  finish_street(ctx, model, axes);
  return model;
}

Json parcel_json(const Lot& l, bool built) {
  Json o = Json::object();
  o.set("id", l.id); o.set("zone", l.zone); o.set("road", l.road); o.set("side", l.side);
  o.set("x", rnd(l.cx)); o.set("z", rnd(l.cz)); o.set("w", rnd(l.w)); o.set("d", rnd(l.d));
  o.set("rot", rnd(jsmath::atan2(-l.uz, l.ux) * 180 / js::kPi)); o.set("building", built);
  return o;
}
Rej prop_rej(const PropRej& r) { return {r.profile + "@" + r.road, r.code, r.msg}; }
Rej warn_rej(const std::string& w) { return {w.substr(0, w.find(':')), "site-warning", w}; }
std::optional<Rej> green_rej(const GreenReport& g) {
  if (!g.shortfall) return std::nullopt;
  return Rej{g.zone, "green-shortfall",
             "녹지율 " + js::to_fixed(g.coverage * 100, 1) + "% 가 하한 " + js::to_fixed(g.lo * 100, 0) + "% 에 못 미친다 (가용 " + js::num(js::round(g.availM2)) + "㎡)"};
}

CityBuildResult build_city(const CitySource& source, const BuildOptions& opts, const PlaceOpts& popts) {
  CityBuildResult out;
  out.base = build_roads_and_terrain(source, opts);
  auto& base = out.base;
  const auto& d = base.debug;
  PlaceCtx ctx(source, d.roads, d.junctions, d.terrainFinal, popts);
  const auto axes = sight_axes_of(source, popts.sightAxes);
  PlaceModel model = place_all(ctx, axes);

  // ── assemble ──
  auto byId = [](const std::string& a, const std::string& b) { return a < b; };
  std::vector<const PlacedBuilding*> all;
  for (const auto& b : model.expl.buildings) all.push_back(&b);
  for (const auto& [id, z] : model.zones) for (const auto& b : z.buildings) all.push_back(&b);
  std::stable_sort(all.begin(), all.end(), [&](const PlacedBuilding* a, const PlacedBuilding* b) { return byId(bid(*a), bid(*b)); });
  std::vector<PadRec> pads = model.expl.pads;
  for (const auto& [id, z] : model.zones) append(pads, z.pads);
  Terrain terrain = d.terrainFinal;
  apply_pads(terrain, pads);
  double devMax = 0;
  for (const auto* b : all) devMax = js::max(devMax, std::fabs(sample_bilinear(terrain, b->obb.cx, b->obb.cz) - ground_of(*b)));
  Json placements = Json::array(), colliders = Json::array();
  for (const auto* b : all) { placements.push(placement_json(building_placement(*b))); colliders.push(building_collider(*b)); }
  std::vector<const PropRec*> props;
  for (const auto& p : model.props) props.push_back(&p);
  std::stable_sort(props.begin(), props.end(), [&](const PropRec* a, const PropRec* b) { return byId(a->id, b->id); });
  for (const auto* p : props) { placements.push(placement_json(prop_placement(*p))); colliders.push(prop_collider(*p)); }
  std::vector<const Placement*> zoneTrees;
  auto treesOf = [&](const std::string& id) -> const std::vector<Placement>* {
    for (const auto& [k, v] : model.trees) if (k == id) return &v;
    return nullptr;
  };
  for (const auto& [id, z] : model.zones) if (const auto* t = treesOf(z.zone.id)) for (const auto& x : *t) zoneTrees.push_back(&x);
  for (const auto& z : source.zones)
    if (!model.zone(z.id)) if (const auto* t = treesOf(z.id)) for (const auto& x : *t) zoneTrees.push_back(&x);
  std::vector<const Placement*> trees = zoneTrees;
  for (const auto& t : model.edge) trees.push_back(&t);
  std::stable_sort(trees.begin(), trees.end(), [&](const Placement* a, const Placement* b) { return byId(a->id, b->id); });
  for (const auto* t : trees) { placements.push(placement_json(*t)); colliders.push(tree_collider(*t)); }

  std::vector<Json> lotSlots, street, parking;
  for (const auto& [id, z] : model.zones) append(lotSlots, z.slots);
  for (const auto& [ri, v] : model.streetPark) append(street, v);
  parking = lotSlots;
  append(parking, street);
  append(parking, model.anchorPark);
  std::stable_sort(parking.begin(), parking.end(), [&](const Json& a, const Json& b) { return byId(a["id"].as_str(), b["id"].as_str()); });
  const auto gr = build_graph(ctx, model.doors);

  Json srcB = Json::array();
  for (const auto* b : all) srcB.push(b->src);
  std::vector<const Lot*> lots;
  for (const auto& [id, z] : model.zones) for (const auto& l : z.lots) lots.push_back(&l);
  std::stable_sort(lots.begin(), lots.end(), [&](const Lot* a, const Lot* b) { return byId(a->id, b->id); });
  std::set<std::string> built;
  for (const auto* b : all) built.insert(b->lot);
  Json parcels = Json::array();
  for (const auto* l : lots) {
    parcels.push(parcel_json(*l, built.count(l->id) > 0));
  }
  std::vector<Rej> extra;
  for (const auto& [id, z] : model.zones) append(extra, z.rej);
  append(extra, model.expl.rej);
  for (const auto& w : model.expl.warns) extra.push_back(warn_rej(w));
  for (const auto& r : model.propRej) extra.push_back(prop_rej(r));
  append(extra, gr.rej);
  for (const auto& g : model.green) if (auto w = green_rej(g)) extra.push_back(std::move(*w));

  Json& c = base.compiled;
  c.set("terrain", encode_terrain_compiled(terrain, opts.surfaceMask));
  c.set("placements", std::move(placements));
  c.set("colliders", std::move(colliders));
  c.set("graph", graph_json(gr));
  Json pk = Json::array();
  for (auto& s : parking) pk.push(std::move(s));
  c.set("parking", std::move(pk));
  c.set("buildings", std::move(srcB));
  c.set("parcels", std::move(parcels));
  std::vector<Rej> allRej = base.rejected;
  append(allRej, extra);
  c.set("rejected", rej_json(allRej));
  if (auto port = bake_port(source.json, terrain)) {
    Json cols = c["colliders"];
    for (const auto& col : (*port)["colliders"].arr()) cols.push(col);
    c.set("port", std::move(*port));
    c.set("colliders", std::move(cols));
  }
  base.debug.terrainFinal = std::move(terrain);
  base.debug.pads = std::move(pads);
  out.rejected = std::move(allRej);
  auto& st = out.place;
  st.lotsAccepted = static_cast<int>(lots.size());
  st.lotsBuilt = static_cast<int>(built.size());
  for (const auto& [id, z] : model.zones) st.lotsTried += z.tried;
  st.buildings = static_cast<int>(all.size());
  st.props = static_cast<int>(props.size());
  st.propRejected = static_cast<int>(model.propRej.size());
  for (const auto* p : props) if (p->kind == "tree") st.treesStreet++;
  st.treesZone = static_cast<int>(zoneTrees.size());
  st.treesEdge = static_cast<int>(model.edge.size());
  st.parking = static_cast<int>(parking.size());
  st.colliders = static_cast<int>(c["colliders"].size());
  st.graph = gr.stats;
  st.padDevMax = rnd(devMax);
  return out;
}
}  // namespace prism::city
