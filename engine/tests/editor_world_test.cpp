// C3c 월드 셀: 셀 표, 사람이 내리고 올리기, 카메라 둘레 반경 스트리밍과 LOD, 원점 옮김, 일하는 셀만, 정밀도 경고.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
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
