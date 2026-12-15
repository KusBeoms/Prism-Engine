#include "prism/city/schema.hpp"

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

CitySource read_source(Json j) {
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
        te.pts = read_pts(e["pts"]); te.warp = read_warp(e["warp"]);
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
  s.json = std::move(j);
  return s;
}
}  // namespace prism::city
