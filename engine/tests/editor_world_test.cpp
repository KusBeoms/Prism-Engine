// C3c 월드 셀: 셀 표, 사람이 내리고 올리기, 카메라 둘레 반경 스트리밍과 LOD, 원점 옮김, 일하는 셀만, 정밀도 경고.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/simplify.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
using prism::editor::World;
using prism::editor::WorldCell;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() { run("city.new", R"({"from":"empty","size":200})"); }
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::fprintf(stderr, "  %s: %s\n", name, error.c_str());
    return r;
  }
  bool fails(const char* name, const std::string& args) {
    std::string error;
    ed.run(name, Json::parse(args), "editor", &error);
    return !error.empty();
  }
  NodeId box(double x, double z) {
    return NodeId(run("scene.create", R"({"shape":"box","position":[)" + std::to_string(x) + ",0," + std::to_string(z) + "]}")["id"].as_num());
  }
  void frame(DVec3 cam) { ed.world().update(ed.scene(), &ed.city_model(), cam, ed.settings()); }
  const WorldCell* cell(int64_t cx, int64_t cz) {
    auto it = ed.world().cells().find({cx, cz});
    return it == ed.world().cells().end() ? nullptr : &it->second;
  }
  std::string state(int64_t cx, int64_t cz) {
    const WorldCell* c = cell(cx, cz);
    return c ? prism::editor::state_name(c->state) : "none";
  }
};

const Json* find_cell(const Json& r, const std::string& key) {
  for (size_t i = 0; i < r["cells"].size(); ++i)
    if (r["cells"][i].str("key") == key) return &r["cells"][i];
  return nullptr;
}

}  // namespace

TEST_CASE("world: 화면을 나누면 모든 카메라 둘레를 올린다") {
  Fx f;
  f.box(10, 10);
  f.box(9000, 10);
  auto update = [&](std::span<const prism::DVec3> more) {
    for (int i = 0; i < 20; ++i) f.ed.world().update(f.ed.scene(), &f.ed.city_model(), {0, 2, 0}, f.ed.settings(), more);
  };
  const auto far = f.ed.world().cell_of_local(9000, 10);
  update({});
  CHECK(f.state(far.first, far.second) == "unloaded");
  const prism::DVec3 other{9000, 2, 0};
  update({&other, 1});
  CHECK(f.state(far.first, far.second) == "loaded");
  CHECK_EQ(f.cell(far.first, far.second)->lod, 0);
  CHECK(f.state(0, 0) == "loaded");
  update({});
  CHECK(f.state(far.first, far.second) == "unloaded");
}

TEST_CASE("world: 셀 표와 사람이 내리고 올리기 (285·286)") {
  Fx f;
  const NodeId near = f.box(10, 10), far = f.box(600, 10), west = f.box(-300, 10);
  Json r = f.run("world.cells");
  const Json* c0 = find_cell(r, "0,0");
  const Json* c2 = find_cell(r, "2,0");
  CHECK(c0 != nullptr);
  CHECK(c2 != nullptr);
  CHECK(find_cell(r, "-2,0") != nullptr);
  if (c0 && c2) {
    CHECK(c0->str("state") == "loaded");
    CHECK(c0->num("nodes", 0) == 1);
    CHECK(c0->num("node_triangles", 0) == 12);
    CHECK(c0->num("bytes", 0) > 0);
    CHECK(c2->num("nodes", 0) == 1);
  }
  CHECK(r.num("loaded_triangles", 0) > 12);  // 지형 삼각형도 센다
  // 내리기: 그 셀의 노드는 올라와 있지 않다
  CHECK(f.run("world.cell.unload", R"({"cells":["2,0"]})").num("changed", 0) == 1);
  CHECK(f.state(2, 0) == "unloaded");
  CHECK(!f.ed.world().node_loaded(f.ed.scene(), far));
  CHECK(f.ed.world().node_loaded(f.ed.scene(), near));
  CHECK(f.ed.world().node_loaded(f.ed.scene(), west));
  r = f.run("world.cells", R"({"state":"unloaded"})");
  CHECK(r["cells"].size() == 1);
  // 씬 자료는 그대로
  CHECK(f.ed.scene().get(far) != nullptr);
  // 다시 올리기
  CHECK(f.run("world.cell.load", R"({"cells":["2,0"]})").num("changed", 0) == 1);
  CHECK(f.ed.world().node_loaded(f.ed.scene(), far));
  CHECK(f.fails("world.cell.unload", R"({"cells":["가,나"]})"));
  CHECK(f.fails("world.cell.unload", R"({"cells":["1,2,3"]})"));
  // 셀 명령은 되돌리기 기록에 남지 않는다
  const double undo = f.run("status.get")["history"].num("undo", 0);
  f.run("world.cell.unload", R"({"cells":["0,0"]})");
  CHECK(f.run("status.get")["history"].num("undo", 0) == undo);
}

TEST_CASE("world: 카메라 둘레 반경, 한 프레임에 올리는 수, LOD, 원점 옮김 (286·287)") {
  Fx f;
  f.box(10, 10);
  const NodeId far = f.box(600, 10);
  f.box(-300, 10);
  f.run("settings.set", R"({"world_load_radius":300,"world_loads_per_frame":1,"world_lod1":100,"world_lod2":200})");
  f.frame({10, 0, 10});
  CHECK(f.ed.world().active());
  CHECK(f.state(0, 0) == "loaded");
  CHECK(f.cell(0, 0)->lod == 0);
  CHECK(f.state(2, 0) == "unloaded");  // 512 m 떨어짐
  CHECK(!f.ed.world().node_loaded(f.ed.scene(), far));
  CHECK(f.state(-2, 0) == "loaded");  // 266 m: 반경 안
  CHECK(f.cell(-2, 0)->lod == 2);
  CHECK(f.ed.world().origin_moves() == 0);
  Json o = f.run("world.origin");
  CHECK(o["cell"][0].as_num() == 0);
  // 카메라를 동쪽으로: 원점이 옮겨지고, 반경 안 셀은 한 프레임에 하나씩 올라온다
  f.frame({600, 0, 10});
  CHECK(f.ed.world().origin_moves() == 1);
  CHECK((f.ed.world().origin() == World::Key{2, 0}));
  CHECK(f.state(0, 0) == "unloaded");  // 344 m
  CHECK(f.state(-2, 0) == "unloaded");
  CHECK(f.state(2, 0) == "loaded");  // 가장 가까운 것부터
  CHECK(f.ed.world().node_loaded(f.ed.scene(), far));
  CHECK(f.run("status.get")["cell"][0].as_num() == 2);
  // 스트리밍을 끄면 모든 셀
  f.run("settings.set", R"({"world_streaming":false,"world_loads_per_frame":8})");
  f.frame({600, 0, 10});
  CHECK(f.state(0, 0) == "loaded");
  CHECK(f.state(-2, 0) == "loaded");
  // 사람이 내린 셀은 스트리밍을 꺼도 내려가 있다
  f.run("world.cell.unload", R"({"cells":["-2,0"]})");
  f.frame({600, 0, 10});
  CHECK(f.state(-2, 0) == "unloaded");
  // 새로 만든 노드는 기다리지 않는다
  f.run("settings.set", R"({"world_streaming":true})");
  const NodeId fresh = f.box(700, 300);
  CHECK(f.ed.world().node_loaded(f.ed.scene(), fresh));
  CHECK(f.state(2, 1) == "loaded");
}

TEST_CASE("world: 일하는 셀만 올리기와 정밀도 경고 (288·287)") {
  Fx f;
  const NodeId a = f.box(10, 10);
  const NodeId b = f.box(600, 10);
  f.run("selection.set", R"({"ids":[)" + std::to_string(b) + "]}");
  Json r = f.run("world.focus", R"({"selection":true})");
  CHECK(r["focus"].size() == 1);
  CHECK(f.state(2, 0) == "loaded");
  CHECK(f.state(0, 0) == "unloaded");
  CHECK(!f.ed.world().node_loaded(f.ed.scene(), a));
  CHECK(f.cell(2, 0)->focus);
  // 스트리밍 중에도 일하는 셀만
  f.frame({10, 0, 10});
  CHECK(f.state(0, 0) == "unloaded");
  CHECK(f.state(2, 0) == "loaded");
  // 둘레 한 셀
  f.run("world.focus", R"({"cells":["0,0"],"margin":1})");
  CHECK(f.ed.world().focus().size() == 9);
  f.frame({10, 0, 10});
  CHECK(f.state(0, 0) == "loaded");
  CHECK(f.state(2, 0) == "unloaded");
  CHECK(f.fails("world.focus", "{}"));
  f.run("world.focus.clear");
  CHECK(f.ed.world().focus().empty());
  f.frame({10, 0, 10});
  CHECK(f.state(2, 0) == "loaded");
  // 정밀도: 편집 원점 가까이는 1mm보다 곱다
  Json o = f.run("world.origin");
  CHECK(!o.flag("precision_warn", true));
  // 20 km 떨어진 노드가 올라오면 경고
  f.run("settings.set", R"({"world_streaming":false})");
  f.box(20000, 0);
  f.frame({10, 0, 10});
  o = f.run("world.origin");
  CHECK(o.num("farthest_m", 0) > 20000);
  CHECK(o.flag("precision_warn", false));
  CHECK(f.run("status.get").flag("precision_warn", false));
  // 그 셀을 내리면 경고가 사라진다
  const std::string key = prism::cell_key(78, 0);
  f.run("world.cell.unload", R"({"cells":[")" + key + "\"]}");
  f.frame({10, 0, 10});
  CHECK(!f.run("world.origin").flag("precision_warn", true));
}

TEST_CASE("world: 멀리 셀 합친 메시, 낡음, 그리는 단계 (289)") {
  Fx f;
  // 원점 셀에 구 여러 개 (삼각형이 많다)
  NodeId first = 0;
  for (int i = 0; i < 6; ++i) {
    const NodeId id = NodeId(f.run("scene.create", R"({"shape":"sphere","position":[)" + std::to_string(20 + i * 12) + ",5,40]}")["id"].as_num());
    if (!first) first = id;
  }
  Json r = f.run("world.hlod.build", R"({"cells":["0,0"],"cluster":4,"grid":8})");
  CHECK(r.num("built", 0) == 1);
  CHECK(r.num("lod1_triangles", 0) > 0);
  CHECK(r.num("lod1_triangles", 0) < r.num("source_triangles", 0));
  CHECK(r.num("lod2_triangles", 0) > 0);
  CHECK(r.num("lod2_triangles", 0) < r.num("lod1_triangles", 0));
  World& w = f.ed.world();
  CHECK(w.hlod().size() == 1);
  CHECK(!w.hlod_stale({0, 0}));
  // 카메라가 가까우면 원래 메시로, 멀면 합친 메시로 (그 셀 노드는 그리기에서 뺀다)
  f.run("settings.set", R"({"world_load_radius":3000,"world_lod1":300,"world_lod2":800})");
  f.frame({100, 0, 100});
  CHECK(w.hlod_level({0, 0}) == 0);
  CHECK(!w.node_in_hlod(f.ed.scene(), first));
  f.frame({600, 0, 100});
  CHECK(w.cell_lod({0, 0}) == 1);
  CHECK(w.hlod_level({0, 0}) == 1);
  CHECK(w.node_in_hlod(f.ed.scene(), first));
  f.frame({1100, 0, 100});
  CHECK(w.hlod_level({0, 0}) == 2);
  // 설정을 끄면 원래 메시
  f.run("settings.set", R"({"world_hlod":false})");
  f.frame({1100, 0, 100});
  CHECK(w.hlod_level({0, 0}) == 0);
  f.run("settings.set", R"({"world_hlod":true})");
  f.frame({1100, 0, 100});
  CHECK(w.hlod_level({0, 0}) == 2);
  // 셀 내용을 바꾸면 낡아서 원래 메시로 그린다
  f.run("transform.set", R"({"items":[{"id":)" + std::to_string(first) + R"(,"position":[30,9,40]}]})");
  w.refresh(f.ed.scene(), &f.ed.city_model());
  CHECK(w.hlod_stale({0, 0}));
  CHECK(w.hlod_level({0, 0}) == 0);
  Json cells = f.run("world.cells");
  const Json* c = find_cell(cells, "0,0");
  CHECK(c && (*c)["hlod"].flag("stale", false));
  // 다시 만들면 새것, 지우면 없음
  f.run("world.hlod.build");
  CHECK(!w.hlod_stale({0, 0}));
  f.run("world.hlod.clear");
  CHECK(w.hlod().empty());
  CHECK(f.fails("world.hlod.build", R"({"cells":["x"]})"));
}

TEST_CASE("world: 센 뒤에 편집 원점이 바뀌면 셀을 다시 센다") {
  Fx f;
  f.box(10, 10);
  f.run("world.cells");  // 뷰의 첫 프레임이 원점을 넣기 전에 명령이 셀을 센다
  f.ed.world().set_offset({4096, 0, -4096});
  CHECK(f.run("world.hlod.build").num("built", 0) >= 1);  // 셀 열쇠가 어긋나면 0개였다
  f.frame({10, 0, 10});
  CHECK(f.state(16, -16) == "loaded");
  CHECK(f.cell(0, 0) == nullptr);
}

TEST_CASE("mesh: LOD 단계 만들기와 거리로 고르기 (428)") {
  Fx f;
  const NodeId s = NodeId(f.run("scene.create", R"({"shape":"sphere","position":[0,1,0]})")["id"].as_num());
  Json r = f.run("mesh.lod.generate", R"({"ids":[)" + std::to_string(s) + R"(],"levels":[{"ratio":0.2,"distance":60},{"ratio":0.5,"distance":20}]})");
  const Json& tris = r["nodes"][0]["triangles"];
  CHECK(tris.size() == 3);
  CHECK(tris[1].as_num() < tris[0].as_num());  // 가까운 단계 (0.5)
  CHECK(tris[2].as_num() < tris[1].as_num());  // 먼 단계 (0.2)
  CHECK(tris[1].as_num() <= tris[0].as_num() * 0.5 + 1);
  // 거리 순으로 저장
  const Json& lod = f.ed.scene().get(s)->components["lod"];
  CHECK(lod["levels"][0].num("distance", 0) == 20);
  double ratio = 0;
  CHECK(prism::editor::lod_level(lod, 5, &ratio) == 0);
  CHECK(ratio == 1.0);
  CHECK(prism::editor::lod_level(lod, 30, &ratio) == 1);
  CHECK(ratio == 0.5);
  CHECK(prism::editor::lod_level(lod, 500, &ratio) == 2);
  CHECK(ratio == 0.2);
  // 그리기 이름
  const std::string name = prism::editor::lod_shape_name("sphere", 0.5);
  std::string base;
  double back = 0;
  CHECK(prism::editor::parse_lod_shape(name, &base, &back));
  CHECK(base == "sphere");
  CHECK(back == 0.5);
  CHECK(prism::editor::lod_shape_name("sphere", 1.0) == "sphere");
  CHECK(!prism::editor::parse_lod_shape("sphere", &base, &back));
  // 줄인 메시도 슬롯을 지키고 정점 셋씩
  const auto& p = prism::editor::lod_primitive("sphere", 0.25);
  CHECK(p.positions.size() % 3 == 0);
  CHECK(p.positions.size() < prism::editor::primitive("sphere").positions.size());
  // 자동 묶기의 줄이기: 칸보다 작은 것은 모이고, 슬롯·UV·정점색을 지킨다
  prism::editor::Primitive two = prism::editor::primitive("sphere");
  const uint32_t half = uint32_t(two.positions.size());
  two.positions.insert(two.positions.end(), two.positions.begin(), two.positions.begin() + half);
  two.normals.insert(two.normals.end(), two.normals.begin(), two.normals.begin() + half);
  for (uint32_t i = half; i < half * 2; ++i) two.positions[i].x += 5;
  two.uvs.assign(half * 2, {0.5f, 0.25f});
  two.colors.assign(half * 2, {1, 0, 0});
  two.slots = {{0, half, 0}, {half, half, 3}};
  const auto tiny = prism::editor::cluster_primitive(two, 1e-6);
  CHECK(tiny.slots.size() == 2 && tiny.slots[1].material == 3);
  const auto rough = prism::editor::cluster_primitive(two, 0.3);
  CHECK(!rough.positions.empty() && rough.positions.size() < tiny.positions.size() / 2);
  CHECK(rough.uvs.size() == rough.positions.size() && rough.colors.size() == rough.positions.size());
  CHECK(rough.slots.size() == 2 && rough.slots[1].material == 3 && rough.slots[0].count == rough.slots[1].first);
  CHECK(rough.slots[1].first + rough.slots[1].count == rough.positions.size());
  // 얇은 상자(두께 1 cm)를 큰 칸으로 모아도 앞뒤 판은 제 평면에 남는다
  prism::editor::Primitive slab = prism::editor::primitive("box");
  for (auto& v : slab.positions) v = {v.x * 4, v.y * 4, v.z * 0.01};
  double z_hi = -1, z_lo = 1;
  for (const auto& v : prism::editor::cluster_primitive(slab, 0.5).positions) z_hi = std::max(z_hi, v.z), z_lo = std::min(z_lo, v.z);
  CHECK(std::abs(z_hi - 0.005) < 1e-9);
  CHECK(std::abs(z_lo + 0.005) < 1e-9);
  // 되돌리기, 지우기
  f.run("edit.undo");
  CHECK(!f.ed.scene().get(s)->components["lod"].is_obj());
  f.run("mesh.lod.generate", R"({"ids":[)" + std::to_string(s) + R"(]})");
  CHECK(f.ed.scene().get(s)->components["lod"]["levels"].size() == 2);
  f.run("mesh.lod.generate", R"({"ids":[)" + std::to_string(s) + R"(],"remove":true})");
  CHECK(!f.ed.scene().get(s)->components["lod"].is_obj());
  // 메시가 아닌 노드
  const NodeId empty = NodeId(f.run("scene.create", R"({"shape":"empty"})")["id"].as_num());
  CHECK(f.fails("mesh.lod.generate", R"({"ids":[)" + std::to_string(empty) + "]}"));
}

TEST_CASE("perf: 메모리와 예산, 넘으면 한 번만 알림 (424·425)") {
  Fx f;
  f.box(10, 10);
  f.frame({0, 0, 0});
  Json m = f.run("perf.memory");
  CHECK(m["cells"].size() >= 1);
  CHECK(m.num("cells_over", -1) == 0);
  CHECK(m["budgets"].num("textures_mb", 0) == 512);
  CHECK(m["budgets"].num("geometry_mb", 0) == 512);
  CHECK(!m["over"].flag("textures", true));
  // GPU 값은 앱이 지난 프레임에서 채운다
  f.ed.view().texture_bytes = 600ull * 1024 * 1024;
  f.ed.view().texture_count = 3;
  f.ed.view().mesh_bytes = 1024 * 1024;
  m = f.run("perf.memory");
  CHECK(m["over"].flag("textures", false));
  CHECK(!m["over"].flag("geometry", true));
  CHECK(m["gpu"]["textures"].num("mb", 0) == 600);
  CHECK(m["gpu"]["textures"].num("count", 0) == 3);
  CHECK(m["gpu"]["geometry"].num("mb", 0) == 1);
  f.ed.view().device_buffer_bytes = 3 * 1024 * 1024;
  f.ed.view().device_buffers = 7;
  f.ed.view().device_texture_bytes = 2 * 1024 * 1024;
  m = f.run("perf.memory");
  CHECK(m["gpu"]["device"].num("mb", 0) == 5);
  CHECK(m["gpu"]["device"]["buffers"].num("count", 0) == 7);
  const Json streaming = f.run("perf.stats")["streaming"];
  CHECK(streaming.num("cells", 0) >= 1);
  CHECK(streaming.num("loaded", 0) + streaming.num("queued", 0) <= streaming.num("cells", 0));
  CHECK(f.ed.check_budgets() == 1);
  CHECK(f.ed.log().back().level == "warn");
  CHECK(f.ed.log().back().message.find("재질 그림") != std::string::npos);
  CHECK(f.ed.check_budgets() == 0);  // 넘는 동안 다시 알리지 않는다
  // 셀 폴리곤 예산: 지형만으로 넘게
  f.run("settings.set", R"({"world_budget_triangles":1000})");
  f.frame({100, 0, 100});  // 카메라에 가까운 셀부터 알린다
  CHECK(f.cell(0, 0) && f.cell(0, 0)->over_budget);
  CHECK(f.ed.check_budgets() >= 1);
  bool cell_msg = false;
  for (const auto& e : f.ed.log()) cell_msg = cell_msg || e.message.find("셀 (0, 0)") != std::string::npos;
  CHECK(cell_msg);
  CHECK(f.ed.check_budgets() == 0);
  m = f.run("perf.memory", R"({"sort":"triangles","limit":1})");
  CHECK(m["cells"].size() == 1);
  CHECK(m.num("cells_over", 0) >= 1);
  CHECK(m["cells"][0].flag("over_budget", false));
  // 예산 안으로 돌아왔다가 다시 넘으면 다시 알린다
  f.ed.view().texture_bytes = 0;
  CHECK(f.ed.check_budgets() == 0);
  f.ed.view().texture_bytes = 600ull * 1024 * 1024;
  CHECK(f.ed.check_budgets() == 1);
  // 끄면 알리지 않는다
  f.ed.view().texture_bytes = 0;
  f.ed.check_budgets();
  f.run("settings.set", R"({"budget_warn":false})");
  f.ed.view().texture_bytes = 600ull * 1024 * 1024;
  CHECK(f.ed.check_budgets() == 0);
}
