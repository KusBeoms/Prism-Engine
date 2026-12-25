#include "prism/city/build.hpp"
#include "prism/city/validate.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "prism/city/bytes.hpp"

namespace prism::city {
std::vector<std::vector<CorridorVertex>> corridor_runs(const RoadGeo& r, const Terrain& terrain) {
  std::vector<std::vector<CorridorVertex>> out;
  int a = -1;
  auto ok = [&](std::size_t i) {
    const int k = kind_code(r.segs[r.segIdx[i]].kind);
    return k == 0 || (k == 3 && r.y[i] - sample_bilinear(terrain, r.x[i], r.z[i]) < 2.0);
  };
  auto flush = [&](int b) {
    if (a < 0 || b <= a) { a = -1; return; }
    std::vector<CorridorVertex> run;
    for (int ii : thin_indices(r, a, b, {0.25, 0.05, 0.2, 5})) {
      const auto i = static_cast<std::size_t>(ii);
      const Edges L = side_edges(r.sec, i * sec::kN, false), R = side_edges(r.sec, i * sec::kN, true);
      run.push_back({r.x[i], r.z[i], r.y[i], L.e3, R.e3, L.e5, R.e5});
    }
    out.push_back(std::move(run));
    a = -1;
  };
  for (int i = 0; i < r.n; ++i) {
    if (ok(static_cast<std::size_t>(i))) { if (a < 0) a = i; }
    else flush(i - 1);
  }
  flush(r.n - 1);
  return out;
}

void raster_junction(Terrain& t, const JunctionGeom& j) {
  raster_triangles(t, j.pave, kPaveDrop);
  std::vector<double> bt;
  for (const auto& b : j.bands)
    for (std::size_t i = 0; i + 1 < b.inner.size(); ++i) {
      const V3 &a0 = b.inner[i], &a1 = b.inner[i + 1], &o0 = b.outer[i], &o1 = b.outer[i + 1];
      for (const V3* p : {&a0, &o0, &a1, &o0, &o1, &a1}) bt.insert(bt.end(), p->begin(), p->end());
    }
  raster_triangles(t, bt, 0.1);
}

Json rej_json(const std::vector<Rej>& r) {
  Json a = Json::array();
  for (const auto& x : r) {
    Json o = Json::object();
    o.set("owner", x.owner); o.set("code", x.code); o.set("msg", x.msg);
    a.push(std::move(o));
  }
  return a;
}

Json junction_json(const JunctionGeom& j) {
  Json o = Json::object();
  o.set("id", j.id); o.set("kind", j.kind); o.set("layer", j.layer); o.set("x", rnd(j.x)); o.set("y", rnd(j.y)); o.set("z", rnd(j.z));
  Json poly = Json::array();
  for (const auto& p : j.polygon) poly.push(Json(Json::Array{rnd(p[0]), rnd(p[1])}));
  o.set("polygon", std::move(poly));
  Json arms = Json::array();
  for (const auto& a : j.arms) {
    Json ao = Json::object();
    ao.set("road", a.roadId); ao.set("dir", a.dir); ao.set("s", rnd(a.sNode)); ao.set("trim", rnd(a.trim));
    arms.push(std::move(ao));
  }
  o.set("arms", std::move(arms));
  if (j.island) {
    Json io = Json::object();
    io.set("x", rnd(j.island->cx)); io.set("z", rnd(j.island->cz)); io.set("r", rnd(j.island->r));
    o.set("island", std::move(io));
  }
  o.set("crosswalks", static_cast<double>(j.crosswalks.size()));
  o.set("stopLines", static_cast<double>(j.stops.size()));
  return o;
}
Json compiled_header(const CitySource& source, double chunk) {
  Json header = Json::object();
  header.set("compiledVersion", kCityCompiledVersion);
  header.set("schemaVersion", source.json["schemaVersion"].is_num() ? source.schemaVersion : kCitySchemaVersion);
  header.set("cityRevision", source.json["cityRevision"]);
  header.set("generatorVersion", source.json["generatorVersion"]);
  header.set("seed", source.json["seed"]);
  header.set("sourceHash", source_hash(source.json));
  header.set("chunkSize", chunk);
  return header;
}
Json compiled_bounds(const CitySource& source) {
  Json bounds = Json::array();
  for (const auto& p : source.bounds) bounds.push(Json(Json::Array{p[0], p[1]}));
  return bounds;
}

BuildResult build_roads_and_terrain(const CitySource& source, const BuildOptions& opts) {
  if (opts.validate) {
    auto v = validate_city_source(source.json);
    if (!v.ok) throw BuildError(std::move(v.errors));
  }
  BuildResult res;
  const double chunk = opts.chunkSize;
  auto& rejected = res.rejected;
  auto& warnings = res.warnings;
  Terrain terrainPre = terrain_from_source(source, opts.baseHeights);
  if (!terrainPre.h.empty()) {
    const auto [lo, hi] = std::minmax_element(terrainPre.h.begin(), terrainPre.h.end());
    res.debug.base_lo = *lo;
    res.debug.base_hi = *hi;
  }
  apply_pre_edits(terrainPre, source.edits);
  BuildOpts ro;
  if (opts.step && *opts.step != 0) ro.step = *opts.step;
  std::vector<RoadGeo> geos;
  for (const auto& rs : source.roads) {
    auto r = resolve_road(rs, terrainPre, ro);
    rejected.insert(rejected.end(), r.rejected.begin(), r.rejected.end());
    warnings.insert(warnings.end(), r.warnings.begin(), r.warnings.end());
    if (r.road) geos.push_back(std::move(*r.road));
  }
  auto all = detect_clusters(geos, source.nodes, source.ramps, warnings);
  std::vector<Cluster> clusters;
  for (auto& c : all) if (!c.members.empty()) clusters.push_back(std::move(c));
  for (auto& c : clusters) build_arms(c, geos);
  std::vector<JunctionGeom> juncs;
  std::vector<const Cluster*> withArms;
  for (auto& c : clusters)
    if (!c.arms.empty()) { juncs.push_back(build_junction(c, geos)); withArms.push_back(&c); }
  for (const auto& j : juncs) for (const auto& w : j.warnings) warnings.push_back({j.id, "junction-warning", w});
  // 지형 회랑 + 포장 평탄화
  Terrain terrain = terrainPre;
  std::unordered_map<std::string, std::size_t> byId;
  for (std::size_t i = 0; i < geos.size(); ++i) byId[geos[i].id] = i;
  std::unordered_map<std::string, const TerrainEdit*> explicitE;
  for (const auto& e : source.edits) {
    if (e.kind != "corridor") continue;
    if (!byId.count(e.roadId)) { rejected.push_back({e.id, "corridor-road-missing", "회랑 편집이 가리키는 도로 " + e.roadId + " 가 없거나 거부되었다"}); continue; }
    explicitE[e.roadId] = &e;
  }
  for (const auto& g : geos) {
    auto it = explicitE.find(g.id);
    const double cut = it != explicitE.end() ? it->second->cut : 3, fill = it != explicitE.end() ? it->second->fill : 3,
                 shoulder = it != explicitE.end() ? it->second->shoulder : 1.5;
    for (const auto& run : corridor_runs(g, terrainPre)) carve_corridor(terrain, run, cut, fill, shoulder);
  }
  for (const auto& j : juncs) raster_junction(terrain, j);
  // 리본
  MeshSet mesh(chunk, opts.uv, opts.maxVertices);
  RibbonCtx ctx{mesh, terrain, kDefaultThin};
  const auto pieces = road_pieces(geos, withArms);
  for (const auto& pc : pieces) emit_piece(ctx, geos[static_cast<std::size_t>(pc.ri)], pc);
  for (const auto& j : juncs) emit_junction(ctx, j);
  if (mesh.overflow) rejected.push_back({"*", "ribbon-overflow", "리본 정점 수가 상한을 넘어 일부가 잘렸다"});
  // 출력
  Json junctions = Json::array();
  for (const auto& j : juncs) junctions.push(junction_json(j));
  Json roads = Json::array();
  for (const auto& g : geos) roads.push(to_compiled_road(g, kDefaultThin));
  Json c = Json::object();
  c.set("header", compiled_header(source, chunk));
  c.set("bounds", compiled_bounds(source));
  c.set("terrain", encode_terrain_compiled(terrain, opts.surfaceMask));
  c.set("roads", std::move(roads));
  c.set("ribbons", mesh.chunks());
  c.set("junctions", std::move(junctions));
  c.set("rejected", rej_json(rejected));
  const auto ms = mesh.stats();
  auto& st = res.stats;
  st.roadsIn = static_cast<double>(source.roads.size());
  st.roadsOut = static_cast<double>(geos.size());
  st.roadsRejected = st.roadsIn - st.roadsOut;
  double len = 0;
  for (const auto& g : geos) len += g.length;
  st.roadLengthM = js::round(len);
  st.junctions = static_cast<double>(juncs.size());
  st.ribbonChunks = static_cast<double>(c["ribbons"].size());
  st.ribbonVertices = ms.vertices; st.ribbonTriangles = ms.triangles; st.verticesBySurface = ms.bySurface; st.overflow = ms.overflow;
  res.compiled = std::move(c);
  res.debug.roads = std::move(geos);
  res.debug.junctions = std::move(juncs);
  res.debug.terrainPre = std::move(terrainPre);
  res.debug.terrainFinal = std::move(terrain);
  return res;
}
}  // namespace prism::city
