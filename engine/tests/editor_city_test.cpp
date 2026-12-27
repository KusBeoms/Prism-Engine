// C1-9 도시 편집: 도로 그리기·교차로·단면, 필지, 구역 규칙·칠하기, 붙이기, 소품 늘어놓기,
// 지도 가져오기(GeoJSON·OSM·Shapefile), 검증 목록, 바뀐 칸만 다시, 손으로 고친 것 지키기, 저장·되돌리기.
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/city/city_model.hpp"
#include "prism/city/import.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace fs = std::filesystem;

namespace {

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Json run(const char* name, const char* args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name, error.c_str());
    return r;
  }
  bool fails(const char* name, const char* args) {
    std::string error;
    ed.run(name, Json::parse(args), "editor", &error);
    return !error.empty();
  }
};

void write_file(const fs::path& p, const std::string& s) {
  std::ofstream f(p, std::ios::binary);
  f << s;
}
void write_bytes(const fs::path& p, const std::vector<uint8_t>& b) {
  std::ofstream f(p, std::ios::binary);
  f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
}
void be32(std::vector<uint8_t>& b, size_t at, int32_t v) {
  const auto u = static_cast<uint32_t>(v);
  b[at] = uint8_t(u >> 24), b[at + 1] = uint8_t(u >> 16), b[at + 2] = uint8_t(u >> 8), b[at + 3] = uint8_t(u);
}
void push_le32(std::vector<uint8_t>& b, int32_t v) {
  const auto u = static_cast<uint32_t>(v);
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t(u >> (8 * i)));
}
void push_led(std::vector<uint8_t>& b, double d) {
  uint64_t u;
  std::memcpy(&u, &d, 8);
  for (int i = 0; i < 8; ++i) b.push_back(uint8_t(u >> (8 * i)));
}

}  // namespace

TEST_CASE("도시: 새 씬은 비어 있고, 도로를 그으면 빈 땅에서 도시가 생긴다") {
  Fx f;
  Json info = f.run("city.info");
  CHECK(!info.flag("own", true));
  CHECK(info.flag("ok", false));  // 도시가 없는 것은 오류가 아니다
  CHECK(!info.has("error"));
  CHECK(info.num("buildings", 0) == 0);
  CHECK(f.ed.city_model().empty());
  CHECK(f.ed.city_model().cells().empty());
  CHECK(f.run("city.validate")["items"].size() == 0);
  CHECK(!f.run("city.edits.list").is_null());
  CHECK(!f.run("terrain.edits").is_null());
  CHECK(!f.run("terrain.height", R"({"x":0,"z":0})").flag("inside", true));
  CHECK(!f.run("scene.tree").flag("city", true));
  // 그어 보는 동안은 화면에만 있고, 그만두면 다시 빈다
  const Json road = Json::parse(R"({"pts":[[-50,0],[50,0]]})");
  CHECK(f.ed.preview("city.road.add", road));
  CHECK(!f.ed.city_model().cells().empty());
  CHECK(f.ed.scene().city().is_null());
  f.ed.preview_end();
  CHECK(f.ed.city_model().cells().empty());
  CHECK(!f.ed.city_model().ok());
  // 그어 보던 그대로 확정
  CHECK(f.ed.preview("city.road.add", road));
  CHECK(!f.run("city.road.add", R"({"pts":[[-50,0],[50,0]]})").is_null());
  f.ed.preview_end();
  CHECK(f.run("city.info").num("roads", 0) == 1);
  CHECK(f.ed.city_model().ok());
  // 되돌리면 다시 도시가 없다
  CHECK(f.ed.undo());
  CHECK(f.ed.scene().city().is_null());
  CHECK(f.ed.city_model().cells().empty());
  CHECK(f.ed.redo());
  CHECK(f.ed.scene().city()["roads"].size() == 1);
}

TEST_CASE("도시: 통째로 고르고 지우고 되돌린다") {
  Fx f;
  CHECK(f.fails("city.remove", "{}"));  // 없는 도시
  CHECK(f.fails("city.select", "{}"));
  f.run("city.new", R"({"from":"sample"})");
  const double id = f.run("scene.create", R"({"name":"상자","shape":"box"})").num("id", 0);
  const std::string ids = "{\"ids\":[" + std::to_string(int(id)) + "]}";
  CHECK(f.run("scene.tree").flag("city", false));
  // 고르기: 노드와 도시는 같이 고르지 않는다
  CHECK(f.run("city.select").flag("city", false));
  CHECK(f.ed.selection().empty());
  CHECK(f.run("selection.get").flag("city", false));
  CHECK(f.run("context.commands").str("on") == "city");
  bool offered = false;
  const Json menu = f.run("context.commands");
  for (const Json& c : menu["commands"].arr()) offered = offered || c.str("name") == "city.remove";
  CHECK(offered);
  f.run("selection.set", ids.c_str());
  CHECK(!f.ed.city_selected());
  f.run("selection.clear");
  CHECK(!f.ed.city_selected());
  // 고르지 않았으면 Delete는 도시를 건드리지 않는다. 빈 ids를 줘도 그렇다
  CHECK(f.fails("scene.delete", "{}"));
  f.run("city.select");
  CHECK(f.fails("scene.delete", R"({"ids":[]})"));
  CHECK(f.ed.scene().city().is_obj());
  // Delete: 되돌리기 한 칸, 노드는 남는다
  const size_t before = f.ed.history_pos();
  CHECK(f.run("scene.delete").flag("city", false));
  CHECK(f.ed.history_pos() == before + 1);
  CHECK(f.ed.scene().city().is_null());
  CHECK(!f.ed.city_selected());
  CHECK(f.ed.scene().size() == 1);
  CHECK(f.ed.undo());
  CHECK(f.run("city.info").num("buildings", 0) > 10);
  CHECK(!f.ed.city_selected());
  CHECK(f.run("city.remove").num("buildings", 0) > 10);
  CHECK(f.ed.city_model().cells().empty());
  CHECK(f.ed.undo());
  // 새 씬에는 도시가 따라오지 않는다
  f.run("scene.new", R"({"name":"둘째"})");
  CHECK(f.ed.scene().city().is_null());
  CHECK(f.run("city.info").num("buildings", -1) <= 0);
}

TEST_CASE("도시: 점을 찍어 도로, 만나면 교차로, 단면 바꾸기") {
  Fx f;
  CHECK(!f.run("city.new", R"({"from":"empty","size":400})").is_null());
  CHECK(f.run("city.info").num("roads", -1) == 0);
  Json a = f.run("city.road.add", R"({"pts":[[-150,0],[150,0]],"profile":"4lane"})");
  CHECK(a.str("road") == "r1");
  const double j1 = f.run("city.info").num("junctions", -1);
  Json b = f.run("city.road.add", R"({"pts":[[0,-150],[0,150]],"profile":"2lane"})");
  CHECK(b.str("road") == "r2");
  const double j2 = f.run("city.info").num("junctions", -1);
  CHECK(j2 > j1);  // 교차로가 저절로 생겼다
  const Json& roads = f.ed.scene().city()["roads"];
  CHECK(roads[0].str("cls") == "arterial2");
  CHECK(prism::city::road_profile_name(roads[0]) == "4lane");
  CHECK(!f.run("city.road.profile", R"({"road":"r2","profile":"oneway"})").is_null());
  CHECK(prism::city::road_profile_name(f.ed.scene().city()["roads"][1]) == "oneway");
  CHECK(f.ed.scene().city()["roads"][1].flag("oneWay", false));
  CHECK(!f.run("city.road.profile", R"({"road":"r2","profile":"alley"})").is_null());
  CHECK(prism::city::road_profile_name(f.ed.scene().city()["roads"][1]) == "alley");
  CHECK(f.fails("city.road.profile", R"({"road":"zz","profile":"2lane"})"));
  // 차선 바꾸기: 준 칸만, 나머지는 단면 기본값 그대로
  Json info = f.run("city.road.info", R"({"road":"r1"})");
  CHECK(info.str("profile") == "4lane");
  CHECK(info.num("length", 0) > 290);
  const double lane_width = info.num("lane_width", 0);
  CHECK(lane_width > 2);
  CHECK(!f.run("city.road.set", R"({"road":"r1","lanes":3,"sidewalk":5})").is_null());
  info = f.run("city.road.info", R"({"road":"r1"})");
  CHECK(info.num("lanes", 0) == 3);
  CHECK(info.num("sidewalk", 0) == 5);
  CHECK(info.num("lane_width", 0) == lane_width);
  CHECK(!f.run("city.road.set", R"({"road":"r1","one_way":true})").is_null());
  CHECK(f.run("city.road.info", R"({"road":"r1"})").flag("one_way", false));
  f.run("edit.undo");
  CHECK(!f.run("city.road.info", R"({"road":"r1"})").flag("one_way", true));
  f.run("edit.undo");
  CHECK(f.run("city.road.info", R"({"road":"r1"})").num("lanes", 0) != 3);
  CHECK(f.fails("city.road.set", R"({"road":"r1","lanes":20})"));
  CHECK(f.fails("city.road.set", R"({"road":"r1"})"));  // 바꿀 것이 없다
  CHECK(f.fails("city.road.info", R"({"road":"zz"})"));
  // 점 고치기
  CHECK(!f.run("city.road.point", R"({"road":"r1","index":1,"op":"insert","at":[0,10]})").is_null());
  CHECK(f.ed.scene().city()["roads"][0]["pts"].size() == 3);
  CHECK(!f.run("city.road.point", R"({"road":"r1","index":1,"op":"remove"})").is_null());
  CHECK(f.ed.scene().city()["roads"][0]["pts"].size() == 2);
  CHECK(f.fails("city.road.point", R"({"road":"r1","index":0,"op":"remove"})"));  // 두 점보다 적게는 못 한다
  // 범위 밖 도로는 검증에 걸려 쓰지 않는다
  CHECK(f.fails("city.road.add", R"({"pts":[[0,0],[30000,0]]})"));
  CHECK(!f.run("city.road.remove", R"({"road":"r2"})").is_null());
  CHECK(f.ed.scene().city()["roads"].size() == 1);
}

TEST_CASE("도시: 붙이기는 차선 가운데·도로 가장자리·인도 위를 준다") {
  Fx f;
  f.run("city.new", R"({"from":"empty"})");
  f.run("city.road.add", R"({"pts":[[-150,0],[150,0]],"profile":"4lane"})");
  Json lane = f.run("city.snap", R"({"at":[10,3],"mode":"lane"})");
  Json edge = f.run("city.snap", R"({"at":[10,3],"mode":"edge"})");
  Json walk = f.run("city.snap", R"({"at":[10,3],"mode":"walk"})");
  CHECK(lane.flag("ok", false) && edge.flag("ok", false) && walk.flag("ok", false));
  CHECK(lane.str("kind") == "lane" && edge.str("kind") == "edge" && walk.str("kind") == "walk");
  CHECK(std::abs(lane.num("offset", 0)) < std::abs(edge.num("offset", 0)));
  CHECK(std::abs(edge.num("offset", 0)) < std::abs(walk.num("offset", 0)));
  CHECK(std::abs(lane.num("x", 0) - 10) < 0.5);
  // 4차선: 한쪽 차선 둘의 가운데 중 가까운 것
  const double w = 3.25;
  CHECK(std::abs(std::abs(lane.num("offset", 0)) - (0.3 + w * 0.5)) < 0.4 || std::abs(std::abs(lane.num("offset", 0)) - (0.3 + w * 1.5)) < 0.4);
  CHECK(!f.run("city.snap", R"({"at":[10,120],"mode":"any","radius":5})").flag("ok", true));
}

TEST_CASE("도시: 구역 규칙(층수·쓰임)과 칠하기로 건물 성격이 바뀐다") {
  Fx f;
  f.run("city.new", R"({"from":"sample"})");
  auto styles_of = [&](const char* prefix) {
    std::multiset<std::string> s;
    for (const auto& b : f.ed.city_model().result()->base.compiled["buildings"].arr())
      if (b.str("parcel").rfind(prefix, 0) == 0) s.insert(b.str("style"));
    return s;
  };
  const auto before = styles_of("p-z1-");
  CHECK(!before.empty());
  CHECK(!f.run("city.zone.rules", R"({"zone":"z1","floors":[6,9]})").is_null());
  int n = 0;
  for (const auto& b : f.ed.city_model().result()->base.compiled["buildings"].arr())
    if (b.str("parcel").rfind("p-z1-", 0) == 0) {
      ++n;
      CHECK(b.num("floors", 0) >= 6 && b.num("floors", 0) <= 9);
    }
  CHECK(n > 0);
  CHECK(f.fails("city.zone.rules", R"({"zone":"z1","floors":[9,6]})"));  // 최소가 최대보다 크면 거른다
  // z1 안을 상업으로 칠하면 건물 성격이 바뀐다
  Json p = f.run("city.zone.paint", R"({"use":"commercial","pts":[[-50,-100],[-40,-90]]})");
  CHECK(p["zones"].size() == 1 && p["zones"][0].as_str() == "z1");
  CHECK(f.ed.scene().city()["zones"][0].str("use") == "commercial");
  CHECK(styles_of("p-z1-") != before);
  // 구역이 없는 곳을 칠하면 새 구역
  f.run("city.new", R"({"from":"empty"})");
  Json q = f.run("city.zone.paint", R"({"use":"park","pts":[[0,0],[20,0]],"radius":10})");
  CHECK(q.str("created") == "z1");
  CHECK(f.ed.scene().city()["zones"][0]["poly"].size() >= 4);
  CHECK(!f.run("city.zone.remove", R"({"zone":"z1"})").is_null());
}

TEST_CASE("도시: 블록을 필지로 나누고, 소품을 도로 따라 늘어놓으면 바뀐 칸만 다시") {
  Fx f;
  f.run("city.new", R"({"from":"sample"})");
  Json r = f.run("city.block.parcels", R"({"at":[-50,-100],"width":20})");
  CHECK(r["parcels"].size() >= 2);
  CHECK(r.str("zone") == "z1");
  const Json& pc = f.ed.scene().city()["parcels"];
  bool all_ok = true;
  for (const auto& p : pc.arr())
    if (p.str("id").rfind("pc", 0) == 0) all_ok = all_ok && p.num("t1", 0) - p.num("t0", 0) >= 6 && p.num("depth", 0) >= 6;
  CHECK(all_ok);
  CHECK(f.fails("city.block.parcels", R"({"at":[5000,5000]})"));
  const double props0 = f.run("city.info").num("props", 0);
  Json a = f.run("city.props.along", R"({"kind":"sign","roadClass":"collector","spacing":15,"side":"both"})");
  CHECK(a.str("rule") == "user.sign.collector");
  Json info = f.run("city.info");
  CHECK(info.num("props", 0) > props0);
  // 같은 규칙을 다시 주면 바꾼다 (늘지 않는다)
  f.run("city.props.along", R"({"kind":"sign","roadClass":"collector","spacing":40})");
  CHECK(f.ed.scene().city()["props"].size() == 1);
  // 칸: 바뀐 칸이 전체보다 적다
  Json small = f.run("city.props.along", R"({"kind":"bin","roadClass":"collector","spacing":60,"side":"right"})");
  CHECK(small.num("cells", 0) > 0);
  CHECK(small.num("changed_cells", 1e9) < small.num("cells", 0));
  CHECK(!f.run("city.props.remove", R"({"rule":"user.bin.collector"})").is_null());
}

TEST_CASE("도시: 검증 오류·거른 것·경고를 자리와 함께") {
  Fx f;
  f.run("city.new", R"({"from":"sample"})");
  Json v = f.run("city.validate");
  CHECK(v.num("errors", -1) == 0);
  CHECK(v.num("rejects", 0) > 0);
  bool located = false;
  for (const auto& it : v["items"].arr()) located = located || it["at"].is_arr();
  CHECK(located);
  // 원본을 망가뜨리면 검증 오류가 경로와 자리로 나온다
  Json bad = Editor::city_sample();
  Json roads = bad["roads"];
  Json r0 = roads[0];
  Json pts = r0["pts"];
  pts.arr()[1] = Json::parse("[0, 99999]");
  r0.set("pts", pts);
  roads.arr()[0] = r0;
  bad.set("roads", roads);
  Json put = Json::object();
  put.set("scene", f.ed.active_scene());
  put.set("city", bad);
  f.ed.run("city.put", put);
  Json e = f.run("city.validate", R"({"level":"error"})");
  CHECK(e.num("errors", 0) >= 1);
  CHECK(e["items"].size() >= 1);
  CHECK(e["items"][0].str("where").rfind("roads[0]", 0) == 0);
  CHECK(e["items"][0]["at"].is_arr());
  CHECK(!f.run("city.info").flag("ok", true));
}

TEST_CASE("도시: 손으로 고친 건물은 다시 생성해도 지킨다") {
  Fx f;
  f.run("city.new", R"({"from":"sample"})");
  // 자동으로 생긴 건물 하나를 고른다
  std::string id;
  double bx = 0, bz = 0;
  for (const auto& b : f.ed.city_model().result()->base.compiled["buildings"].arr())
    if (b.str("id").rfind("b-p-", 0) == 0) {
      id = b.str("id");
      bx = b.num("x", 0);
      bz = b.num("z", 0);
      break;
    }
  CHECK(!id.empty());
  const std::string at = "{\"at\":[" + std::to_string(bx) + "," + std::to_string(bz) + "]}";
  Json pick = f.run("city.building.pick", at.c_str());
  CHECK(pick.flag("found", false));
  CHECK(pick["building"].str("id") == id);
  CHECK(pick["building"].flag("generated", false));
  const std::string mv = "{\"id\":\"" + id + "\",\"x\":" + std::to_string(bx + 1.5) + ",\"z\":" + std::to_string(bz) + "}";
  CHECK(!f.run("city.building.move", mv.c_str()).is_null());
  const std::string st = "{\"id\":\"" + id + "\",\"style\":\"shop\"}";
  CHECK(!f.run("city.building.style", st.c_str()).is_null());
  const Json binfo = f.run("city.building.info", ("{\"id\":\"" + id + "\"}").c_str());
  CHECK(binfo.str("style") == "shop");
  CHECK(binfo.num("height", 0) > 0);
  CHECK(f.fails("city.building.info", R"({"id":"zz"})"));
  Json list = f.run("city.edits.list");
  int held = 0;
  for (const auto& e : list["items"].arr())
    if (e.str("target") == id) held += e.flag("held", false);
  CHECK(held == 2);
  // 다른 규칙을 바꿔 다시 생성해도 지켜진다
  f.run("city.props.along", R"({"kind":"lamp","roadClass":"local","spacing":18})");
  f.run("city.zone.rules", R"({"zone":"z2","density":0.5})");
  list = f.run("city.edits.list");
  held = 0;
  for (const auto& e : list["items"].arr())
    if (e.str("target") == id) held += e.flag("held", false);
  CHECK(held == 2);
  const auto b = f.ed.city_model().building(id);
  CHECK(b && std::abs(b->x - (bx + 1.5)) < 0.05);
  // 지우면 그 자리가 비고, 되돌리면 돌아온다
  const std::string rm = "{\"id\":\"" + id + "\"}";
  CHECK(!f.run("city.building.remove", rm.c_str()).is_null());
  CHECK(!f.ed.city_model().building(id));
  std::string nb;
  const Json edits = f.run("city.edits.list");
  for (const auto& e : edits["items"].arr())
    if (e.str("kind") == "noBuild" && e.str("target") == id) nb = e.str("id");
  CHECK(!nb.empty());
  const std::string rv = "{\"id\":\"" + nb + "\"}";
  CHECK(!f.run("city.edits.revert", rv.c_str()).is_null());
  CHECK(f.ed.city_model().building(id).has_value());
  // 원본 건물은 원본을 고친다
  CHECK(!f.run("city.building.move", R"({"id":"b-hall","x":-40,"z":72})").is_null());
  bool moved = false;
  for (const auto& x : f.ed.scene().city()["buildings"].arr())
    if (x.str("id") == "b-hall") moved = x.num("x", 0) == -40;
  CHECK(moved);
}

TEST_CASE("도시: GeoJSON·OSM·Shapefile에서 도로와 건물을 가져온다") {
  Fx f;
  const fs::path dir = temp_dir("cityimp");
  // GeoJSON (경위도)
  write_file(dir / "a.geojson", R"({"type":"FeatureCollection","features":[
    {"type":"Feature","properties":{"highway":"primary","name":"큰길"},"geometry":{"type":"LineString","coordinates":[[126.9770,37.5660],[126.9800,37.5660]]}},
    {"type":"Feature","properties":{"highway":"residential"},"geometry":{"type":"LineString","coordinates":[[126.9785,37.5650],[126.9785,37.5672]]}},
    {"type":"Feature","properties":{"building":"yes","building:levels":"5"},"geometry":{"type":"Polygon","coordinates":[[[126.9790,37.5663],[126.9793,37.5663],[126.9793,37.5665],[126.9790,37.5665],[126.9790,37.5663]]]}},
    {"type":"Feature","properties":{"landuse":"commercial"},"geometry":{"type":"Polygon","coordinates":[[[126.9771,37.5662],[126.9783,37.5662],[126.9783,37.5670],[126.9771,37.5670],[126.9771,37.5662]]]}}
  ]})");
  Json g = f.run("city.import", ("{\"path\":\"" + (dir / "a.geojson").generic_string() + "\"}").c_str());
  CHECK(g.num("roads", 0) == 2);
  CHECK(g.num("buildings", 0) == 1);
  CHECK(g.num("zones", 0) == 1);
  CHECK(std::abs(g.num("lat0", 0) - 37.566) < 0.01);
  Json info = f.run("city.info");
  CHECK(info.flag("ok", false));
  CHECK(info.num("junctions", 0) >= 1);
  const Json& b0 = f.ed.scene().city()["buildings"][0];
  CHECK(b0.num("floors", 0) == 5);
  CHECK(std::abs(b0.num("w", 0) - 26.5) < 3 || std::abs(b0.num("d", 0) - 26.5) < 3);  // 경도 0.0003도 ≈ 26m
  // OSM (더하기)
  write_file(dir / "b.osm", R"(<?xml version="1.0"?><osm version="0.6">
    <node id="1" lat="37.5655" lon="126.9772"/><node id="2" lat="37.5655" lon="126.9798"/>
    <way id="10"><nd ref="1"/><nd ref="2"/><tag k="highway" v="tertiary"/><tag k="oneway" v="yes"/></way>
  </osm>)");
  Json o = f.run("city.import", ("{\"path\":\"" + (dir / "b.osm").generic_string() + "\",\"mode\":\"add\"}").c_str());
  CHECK(o.num("roads", 0) == 3);
  bool oneway = false;
  for (const auto& r : f.ed.scene().city()["roads"].arr()) oneway = oneway || r.flag("oneWay", false);
  CHECK(oneway);
  // Shapefile (미터 좌표): 선 하나
  std::vector<uint8_t> shp(100, 0);
  be32(shp, 0, 9994);
  shp[28] = 0xE8, shp[29] = 0x03;  // 1000
  shp[32] = 3;                    // 선
  std::vector<uint8_t> rec;
  push_le32(rec, 3);
  for (double d : {500000.0, 4100000.0, 500200.0, 4100000.0}) push_led(rec, d);
  push_le32(rec, 1);
  push_le32(rec, 2);
  push_le32(rec, 0);
  for (double d : {500000.0, 4100000.0, 500200.0, 4100000.0}) push_led(rec, d);
  std::vector<uint8_t> head(8, 0);
  be32(head, 0, 1);
  be32(head, 4, int32_t(rec.size() / 2));
  shp.insert(shp.end(), head.begin(), head.end());
  shp.insert(shp.end(), rec.begin(), rec.end());
  be32(shp, 24, int32_t(shp.size() / 2));
  // .dbf: fclass 필드 하나
  std::vector<uint8_t> dbf(32, 0);
  dbf[0] = 3;
  dbf[4] = 1;                // 레코드 1개
  dbf[8] = 65, dbf[9] = 0;   // 머리 32 + 32 + 1
  dbf[10] = 13, dbf[11] = 0;  // 레코드 길이 1 + 12
  std::vector<uint8_t> field(32, 0);
  std::memcpy(field.data(), "FCLASS", 6);
  field[11] = 'C';
  field[16] = 12;
  dbf.insert(dbf.end(), field.begin(), field.end());
  dbf.push_back(0x0D);
  const char* row = "  secondary  ";  // 지움 표시 칸 + 12자
  dbf.insert(dbf.end(), row, row + 13);
  write_bytes(dir / "c.shp", shp);
  write_bytes(dir / "c.dbf", dbf);
  Json s = f.run("city.import", ("{\"path\":\"" + (dir / "c.shp").generic_string() + "\"}").c_str());
  CHECK(s.num("roads", 0) == 1);
  CHECK(f.ed.scene().city()["roads"][0].str("cls") == "arterial2");
  CHECK(std::abs(f.ed.city_model().result()->base.debug.roads.at(0).length - 200) < 2);
  CHECK(f.fails("city.import", R"({"path":"/없는/파일.osm"})"));
}

TEST_CASE("도시: 저장하고 다시 열면 도시 원본이 남는다") {
  Fx f;
  const fs::path dir = temp_dir("citysave");
  f.run("city.new", R"({"from":"empty"})");
  f.run("city.road.add", R"({"pts":[[-100,0],[100,0]]})");
  const std::string path = (dir / "c.pscene").generic_string();
  CHECK(!f.run("file.save.as", ("{\"path\":\"" + path + "\"}").c_str()).is_null());
  Fx g;
  Json o = g.run("file.open", ("{\"path\":\"" + path + "\"}").c_str());
  CHECK(!o.is_null());
  CHECK(g.ed.scene().city()["roads"].size() == 1);
  CHECK(g.run("city.info").flag("own", false));
  // 셀 폴더 저장도
  const std::string wpath = (dir / "w.pworld").generic_string();
  CHECK(!f.run("file.save.as", ("{\"path\":\"" + wpath + "\"}").c_str()).is_null());
  Fx h;
  CHECK(!h.run("file.open", ("{\"path\":\"" + wpath + "\"}").c_str()).is_null());
  CHECK(h.ed.scene().city()["roads"].size() == 1);
}
