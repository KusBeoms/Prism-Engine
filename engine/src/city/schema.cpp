#include "prism/city/schema.hpp"
#include "prism/city/validate.hpp"

#include <stdexcept>

namespace prism::city {
namespace {
const RoadProfile kExpressway{3, 3.5, 3.0, 0, 0, 0, 0, 2.5, 0.06, false};
const RoadProfile kArterial1{3, 3.25, 2.0, 0, 0, 3.5, 2.0, 0, 0.08, true};
const RoadProfile kArterial2{2, 3.25, 0.6, 0, 0, 3.0, 1.5, 0, 0.08, true};
const RoadProfile kCollector{1, 3.0, 0, 2.3, 2.3, 2.5, 1.2, 0, 0.08, true};
const RoadProfile kLocal{1, 2.75, 0, 0, 2.0, 2.0, 1.0, 0, 0.1, true};

constexpr const char* kLaneKeys[8] = {"lanes", "laneW", "median", "parkL", "parkR", "walk", "plant", "shoulder"};

[[noreturn]] void bad(const std::string& what) { throw std::runtime_error("city source: " + what); }
double need_num(const Json& j, std::string_view k, const std::string& where) {
  const Json& v = j[k];
  if (!v.is_num()) bad(where + "." + std::string(k) + " 숫자가 아니다");
  return v.as_num();
}
std::string need_str(const Json& j, std::string_view k, const std::string& where) {
  const Json& v = j[k];
  if (!v.is_str()) bad(where + "." + std::string(k) + " 문자열이 아니다");
  return v.as_str();
}
std::optional<double> opt_num(const Json& j, std::string_view k) {
  const Json& v = j[k];
  if (v.is_num()) return v.as_num();
  return std::nullopt;
}
std::optional<bool> opt_bool(const Json& j, std::string_view k) {
  const Json& v = j[k];
  if (v.is_bool()) return v.as_bool();
  return std::nullopt;
}
LanesOverride read_lanes(const Json& j) {
  LanesOverride o;
  if (!j.is_obj()) return o;
  for (int i = 0; i < 8; ++i) o.v[static_cast<std::size_t>(i)] = opt_num(j, kLaneKeys[i]);
  return o;
}
std::optional<TerrainWarp> read_warp(const Json& j) {
  if (!j.is_obj()) return std::nullopt;
  return TerrainWarp{j.num("amp", 0), j.num("lambda", 1), j.num("seed", 0)};
}
}  // namespace

const RoadProfile& road_class_defaults(const std::string& cls) {
  if (cls == "expressway") return kExpressway;
  if (cls == "arterial1") return kArterial1;
  if (cls == "arterial2") return kArterial2;
  if (cls == "collector") return kCollector;
  return kLocal;
}

RoadProfile merge_profile(const RoadProfile& base, const LanesOverride& a, const LanesOverride& b) {
  RoadProfile p = base;
  double* f[8] = {&p.lanes, &p.laneW, &p.median, &p.parkL, &p.parkR, &p.walk, &p.plant, &p.shoulder};
  for (std::size_t i = 0; i < 8; ++i) {
    if (a.v[i]) *f[i] = *a.v[i];
    if (b.v[i]) *f[i] = *b.v[i];
  }
  return p;
}

P2 read_pt(const Json& j) {
  if (!j.is_arr() || j.size() < 2 || !j[0].is_num() || !j[1].is_num()) bad("점은 [x, z] 숫자 쌍이어야 한다");
  return {j[0].as_num(), j[1].as_num()};
}
std::vector<P2> read_pts(const Json& j) {
  std::vector<P2> out;
  if (!j.is_arr()) return out;
  for (const auto& p : j.arr()) out.push_back(read_pt(p));
  return out;
}

CitySource read_source(Json j, bool validate) {
  if (validate) {
    auto v = validate_city_source(j);
    if (!v.ok) throw BuildError(std::move(v.errors));
  }
  CitySource s;
  if (!j.is_obj()) bad("최상위가 객체가 아니다");
  s.schemaVersion = j.num("schemaVersion", kCitySchemaVersion);
  s.cityRevision = j.num("cityRevision", 0);
  s.generatorVersion = j.num("generatorVersion", 1);
  s.seed = j.num("seed", 0);
  s.bounds = read_pts(j["bounds"]);
  const Json& t = j["terrain"];
  const Json& g = t["grid"];
  s.grid.cell = need_num(g, "cell", "terrain.grid");
  s.grid.x0 = need_num(g, "x0", "terrain.grid");
  s.grid.z0 = need_num(g, "z0", "terrain.grid");
  s.grid.cols = static_cast<int>(need_num(g, "cols", "terrain.grid"));
  s.grid.rows = static_cast<int>(need_num(g, "rows", "terrain.grid"));
  if (g["data"].is_str()) s.grid.data = g["data"].as_str();
  if (g["hash"].is_str()) s.grid.hash = g["hash"].as_str();
  if (t["edits"].is_arr())
    for (const auto& e : t["edits"].arr()) {
      TerrainEdit te;
      te.kind = need_str(e, "kind", "terrain.edits");
      te.id = e.str("id");
      if (te.kind == "pad") {
        te.x = need_num(e, "x", te.id); te.z = need_num(e, "z", te.id); te.r = need_num(e, "r", te.id);
        te.falloff = need_num(e, "falloff", te.id); te.y = opt_num(e, "y"); te.warp = read_warp(e["warp"]);
      } else if (te.kind == "corridor") {
        te.roadId = need_str(e, "roadId", te.id);
        te.cut = need_num(e, "cut", te.id); te.fill = need_num(e, "fill", te.id); te.shoulder = need_num(e, "shoulder", te.id);
      } else if (te.kind == "brush") {
        te.mode = need_str(e, "mode", te.id); te.r = need_num(e, "r", te.id); te.strength = need_num(e, "strength", te.id);
        te.amount = opt_num(e, "amount");
        if (e["times"].is_arr())
          for (const auto& v : e["times"].arr()) te.times.push_back(v.as_num());
        te.pts = read_pts(e["pts"]); te.warp = read_warp(e["warp"]);
      } else if (te.kind == "path") {
        te.pts = read_pts(e["pts"]); te.width = need_num(e, "width", te.id);
        te.cut = need_num(e, "cut", te.id); te.fill = need_num(e, "fill", te.id);
        te.shoulder = e["shoulder"].is_num() ? e["shoulder"].as_num() : 1;
        te.y0 = opt_num(e, "y0"); te.y1 = opt_num(e, "y1");
      }
      s.edits.push_back(std::move(te));
    }
  if (j["roads"].is_arr())
    for (const auto& r : j["roads"].arr()) {
      RoadSource rs;
      rs.id = need_str(r, "id", "roads");
      rs.cls = need_str(r, "cls", rs.id);
      rs.curve = r.str("curve", "catmull");
      rs.pts = read_pts(r["pts"]);
      rs.lanes = read_lanes(r["lanes"]);
      rs.oneWay = opt_bool(r, "oneWay");
      if (r["segments"].is_arr())
        for (const auto& sg : r["segments"].arr()) {
          RoadSegment seg;
          seg.id = need_str(sg, "id", rs.id);
          seg.from = static_cast<int>(need_num(sg, "from", seg.id));
          seg.to = static_cast<int>(need_num(sg, "to", seg.id));
          seg.layer = static_cast<int>(sg.num("layer", 0));
          seg.kind = sg.str("kind", "ground");
          if (sg["heights"].is_arr()) {
            for (const auto& h : sg["heights"].arr()) seg.heights.push_back({need_num(h, "s", seg.id), need_num(h, "y", seg.id)});
            seg.hasHeights = !seg.heights.empty();
          }
          seg.lanes = read_lanes(sg["lanes"]);
          seg.oneWay = opt_bool(sg, "oneWay");
          if (sg["noTurn"].is_arr())
            for (const auto& x : sg["noTurn"].arr()) if (x.is_str()) seg.noTurn.push_back(x.as_str());
          rs.segments.push_back(std::move(seg));
        }
      s.roads.push_back(std::move(rs));
    }
  if (j["nodes"].is_arr())
    for (const auto& n : j["nodes"].arr()) {
      NodeSource ns;
      ns.id = need_str(n, "id", "nodes");
      ns.kind = n.str("kind", "junction");
      ns.at = read_pt(n["at"]);
      ns.layer = static_cast<int>(n.num("layer", 0));
      if (n["roads"].is_arr())
        for (const auto& r : n["roads"].arr()) if (r.is_str()) ns.roads.push_back(r.as_str());
      ns.y = opt_num(n, "y");
      s.nodes.push_back(std::move(ns));
    }
  if (j["ramps"].is_arr())
    for (const auto& r : j["ramps"].arr())
      s.ramps.push_back({r.str("id"), r.str("road"), r.str("fromNode"), r.str("toNode")});
  const auto opt_str = [](const Json& o, std::string_view k) -> std::optional<std::string> { const Json& v = o[k]; if (v.is_str()) return v.as_str(); return std::nullopt; };
  const auto strs = [](const Json& a) { std::vector<std::string> out; if (a.is_arr()) for (const auto& x : a.arr()) if (x.is_str()) out.push_back(x.as_str()); return out; };
  const auto spacing = [](const Json& o) { return Spacing{o.num("min", 0), o.num("target", 0), o.num("max", 0)}; };
  if (j["zones"].is_arr())
    for (const auto& z : j["zones"].arr()) {
      ZoneSource zs;
      zs.id = need_str(z, "id", "zones"); zs.use = need_str(z, "use", zs.id);
      zs.name = opt_str(z, "name"); zs.style = opt_str(z, "style");
      zs.poly = read_pts(z["poly"]); zs.density = opt_num(z, "density");
      if (const Json& f = z["floors"]; f.is_arr() && f.size() == 2 && f[0].is_num() && f[1].is_num()) zs.floors = std::array<double, 2>{f[0].as_num(), f[1].as_num()};
      s.zones.push_back(std::move(zs));
    }
  if (j["parcels"].is_arr())
    for (const auto& p : j["parcels"].arr()) {
      ParcelSource ps;
      ps.id = need_str(p, "id", "parcels"); ps.road = need_str(p, "road", ps.id); ps.side = need_str(p, "side", ps.id);
      ps.t0 = need_num(p, "t0", ps.id); ps.t1 = need_num(p, "t1", ps.id); ps.depth = need_num(p, "depth", ps.id);
      ps.zone = opt_str(p, "zone");
      s.parcels.push_back(std::move(ps));
    }
  if (j["buildings"].is_arr()) s.buildings = j["buildings"].arr();
  if (j["anchors"].is_arr())
    for (const auto& a : j["anchors"].arr()) {
      AnchorSource as;
      as.id = need_str(a, "id", "anchors"); as.kind = need_str(a, "kind", as.id);
      as.x = need_num(a, "x", as.id); as.z = need_num(a, "z", as.id); as.y = opt_num(a, "y"); as.rot = opt_num(a, "rot");
      as.fixed = a.flag("fixed", false); as.flattenRadius = a.num("flattenRadius", 0);
      s.anchors.push_back(std::move(as));
    }
  if (j["parking"].is_arr())
    for (const auto& p : j["parking"].arr()) {
      ParkingSlotSource ps;
      ps.id = need_str(p, "id", "parking"); ps.kind = p.str("kind", "perpendicular");
      ps.x = need_num(p, "x", ps.id); ps.z = need_num(p, "z", ps.id); ps.rot = p.num("rot", 0);
      ps.layer = static_cast<int>(p.num("layer", 0)); ps.road = opt_str(p, "road"); ps.vehicleId = opt_str(p, "vehicleId");
      s.parking.push_back(std::move(ps));
    }
  if (j["greenery"].is_arr())
    for (const auto& gj : j["greenery"].arr()) {
      GreenRule gr;
      gr.id = need_str(gj, "id", "greenery"); gr.kind = need_str(gj, "kind", gr.id);
      gr.roadClass = opt_str(gj, "roadClass"); gr.zoneUse = opt_str(gj, "zoneUse"); gr.zone = opt_str(gj, "zone");
      gr.species = strs(gj["species"]); gr.spacing = spacing(gj["spacing"]); gr.clearance = gj.num("clearance", 0); gr.coverage = opt_num(gj, "coverage");
      s.greenery.push_back(std::move(gr));
    }
  if (j["props"].is_arr())
    for (const auto& p : j["props"].arr()) {
      PropProfile pp;
      pp.id = need_str(p, "id", "props"); pp.kind = need_str(p, "kind", pp.id); pp.roadClass = need_str(p, "roadClass", pp.id);
      pp.side = p.str("side", "both"); pp.spacing = spacing(p["spacing"]); pp.offset = p.num("offset", 0); pp.clearance = p.num("clearance", 0);
      pp.asset = opt_str(p, "asset");
      s.props.push_back(std::move(pp));
    }
  if (j["exceptions"].is_arr())
    for (const auto& e : j["exceptions"].arr()) {
      ExceptionSource es;
      es.kind = need_str(e, "kind", "exceptions"); es.id = e.str("id");
      if (e["poly"].is_arr()) es.poly = read_pts(e["poly"]);
      es.reason = opt_str(e, "reason"); es.target = e.str("target"); es.style = e.str("style");
      es.x = e.num("x", 0); es.z = e.num("z", 0); es.rot = opt_num(e, "rot");
      s.exceptions.push_back(std::move(es));
    }
  s.json = std::move(j);
  return s;
}
}  // namespace prism::city
