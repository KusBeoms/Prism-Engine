// C1-7 코어: 저장·열기(형식 버전, 예전 파일 바꾸기와 백업, 셀 폴더의 바뀐 셀만 쓰기), 자동 저장·복구, 씬 복제,
// 숨기기·잠그기·클릭, 그룹 만들기·풀기(월드 자리 그대로), 레이어, 찾기.
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace fs = std::filesystem;

namespace {

bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
bool near3(DVec3 a, DVec3 b, double eps = 1e-6) { return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps); }

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  Fx() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
  }
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
  NodeId box(const std::string& name, DVec3 p) {
    char buf[256];
    std::snprintf(buf, sizeof buf, R"({"name":"%s","shape":"box","position":[%g,%g,%g]})", name.c_str(), p.x, p.y, p.z);
    return NodeId(run("scene.create", buf)["id"].as_num());
  }
  DVec3 world(NodeId id) { return prism::editor::node_world(ed.scene(), id).t; }
  std::string last_error;
};

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

std::string slurp(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

std::string q(const fs::path& p) { return "\"" + p.generic_string() + "\""; }

}  // namespace

TEST_CASE("저장·열기: 형식 버전, 저장 안 된 표시, 다른 이름으로 저장") {
  Fx f;
  const fs::path dir = temp_dir("save");
  f.box("상자", {1, 0, 2});
  CHECK(f.ed.scene_dirty(f.ed.active_scene()));
  f.run("file.save");
  CHECK(!f.last_error.empty());  // 경로가 없으면 다른 이름으로 저장해야 함
  const fs::path file = dir / "a.pscene";
  Json r = f.run("file.save.as", "{\"path\":" + q(file) + "}");
  CHECK(f.last_error.empty());
  CHECK(!f.ed.scene_dirty(f.ed.active_scene()));
  Json saved = Json::parse(slurp(file));
  CHECK_EQ(saved.str("format"), std::string("prism.scene"));
  CHECK_EQ(saved.num("version", 0), 4.0);
  CHECK_EQ(f.run("file.status")["format_version"].as_num(), 4.0);

  f.box("두 번째", {0, 0, 0});
  CHECK(f.ed.scene_dirty(f.ed.active_scene()));
  f.run("edit.undo");
  CHECK(!f.ed.scene_dirty(f.ed.active_scene()));  // 되돌리면 저장한 내용과 같다
  f.box("두 번째", {0, 0, 0});
  f.run("file.save");
  CHECK(f.last_error.empty());
  CHECK(!f.ed.scene_dirty(f.ed.active_scene()));

  Fx g;
  r = g.run("file.open", "{\"path\":" + q(file) + "}");
  CHECK(g.last_error.empty());
  CHECK_EQ(r.num("version", 0), 4.0);
  CHECK_EQ(g.ed.scene().size(), size_t(2));
  CHECK(!g.ed.scene_dirty(g.ed.active_scene()));
  // 같은 파일을 또 열면 그 씬으로 간다
  r = g.run("file.open", "{\"path\":" + q(file) + "}");
  CHECK(r.flag("already_open", false));

  // 새 형식(버전 9)은 열지 않는다
  saved.set("version", 9);
  std::ofstream(dir / "new.pscene") << saved.stringify();
  g.run("file.open", "{\"path\":" + q(dir / "new.pscene") + "}");
  CHECK(g.last_error.find("새 형식") != std::string::npos);
  fs::remove_all(dir);
}

TEST_CASE("예전(버전 1) 씬 파일은 열 때 새 형식으로 바꾸고 백업을 남긴다") {
  Fx f;
  const fs::path dir = temp_dir("v1");
  const fs::path file = dir / "old.json";
  std::ofstream(file) << R"({"name":"옛 씬","next_id":3,"roots":[1],
    "nodes":[{"id":1,"name":"뿌리","parent":0,"children":[2],"components":{"transform":{"position":[1,2,3]}}},
             {"id":2,"name":"잎","parent":1,"children":[],"components":{}}]})";
  Json r = f.run("file.open", "{\"path\":" + q(file) + "}");
  CHECK(f.last_error.empty());
  CHECK_EQ(r.num("version", 0), 1.0);
  CHECK(r.flag("upgraded", false));
  CHECK(fs::exists(dir / "old.json.v1.bak"));
  CHECK_EQ(Json::parse(slurp(file)).num("version", 0), 4.0);
  CHECK_EQ(Json::parse(slurp(dir / "old.json.v1.bak")).str("format"), std::string(""));
  CHECK_EQ(f.ed.scene().size(), size_t(2));
  CHECK_EQ(f.ed.active_scene(), std::string("옛 씬"));
  // 열기는 되돌리면 닫힌다
  f.run("edit.undo");
  CHECK(f.ed.scene("옛 씬") == nullptr);
  fs::remove_all(dir);
}

TEST_CASE("중간 번호(버전 2·3) 파일도 열린다: 한 파일과 셀 폴더, 스크립트와 강수가 함께") {
  // 버전 3에는 게임 스크립트가 든 것과 비·눈을 따로 적은 것이 섞여 있다
  const std::string nodes = R"([{"id":1,"name":"주인공","parent":0,"children":[],"components":{"transform":{"position":[1,2,3]},"script":{"file":"player.ts"}}}])";
  const std::string env = R"("render":{"rain":0.4,"precip_kind":"rain"},"environment":{"weather":true,"preset":"custom","state":{"precipitation":0.6,"precip_kind":"snow","temperature":14}},)";
  for (int v : {2, 3})
    for (bool cells : {false, true}) {
      const fs::path dir = temp_dir("mid");
      const std::string n = std::to_string(v), look = v == 3 ? env : std::string();
      fs::path file = dir / "mid.pscene";
      if (cells) {
        file = dir / "mid.pworld";
        fs::create_directories(file / "cells");
        std::ofstream(file / "scene.json") << R"({"format":"prism.world","version":)" << n << R"(,"name":"중간","next_id":2,"roots":[1],"layers":[],)" << look << R"("cells":["0_0"]})";
        std::ofstream(file / "cells" / "0_0.json") << R"({"format":"prism.cell","version":)" << n << R"(,"cell":[0,0],"nodes":)" << nodes << "}";
      } else {
        std::ofstream(file) << R"({"format":"prism.scene","version":)" << n << R"(,"name":"중간","next_id":2,"roots":[1],"layers":[],)" << look << R"("nodes":)" << nodes << "}";
      }
      auto same = [&](Fx& f) {
        CHECK_EQ(f.last_error, std::string());
        const auto* node = f.ed.scene().get(1);
        CHECK(node != nullptr);
        if (!node) return;
        CHECK_EQ(node->components["script"].str("file"), std::string("player.ts"));
        CHECK(near3(f.world(1), {1, 2, 3}));
        if (v == 3) CHECK_EQ(f.run("weather.get").str("falling"), std::string("snow"));  // 영상 14도지만 눈으로 못 박은 것
      };
      Fx f;
      CHECK_EQ(f.run("file.open", "{\"path\":" + q(file) + "}").num("version", 0), double(v));
      same(f);
      // 새 번호로 저장해 다시 열어도 같다
      f.run("file.save.as", "{\"path\":" + q(dir / (cells ? "new.pworld" : "new.pscene")) + "}");
      CHECK_EQ(f.last_error, std::string());
      Fx g;
      CHECK_EQ(g.run("file.open", "{\"path\":" + q(dir / (cells ? "new.pworld" : "new.pscene")) + "}").num("version", 0), 4.0);
      same(g);
      fs::remove_all(dir);
    }
}

TEST_CASE("셀 폴더 저장: 바뀐 셀만 쓰고, 빈 셀 파일은 지우고, 다시 열면 같다") {
  Fx f;
  const fs::path dir = temp_dir("world");
  const fs::path world = dir / "city.pworld";
  const NodeId a = f.box("가", {10, 0, 10});    // 셀 0_0
  const NodeId b = f.box("나", {300, 0, 10});   // 셀 1_0
  f.box("다", {10, 0, -20});                    // 셀 0_-1
  Json r = f.run("file.save.as", "{\"path\":" + q(world) + "}");
  CHECK(f.last_error.empty());
  CHECK_EQ(r["cells_written"].size(), size_t(3));
  CHECK(fs::exists(world / "scene.json"));
  CHECK(fs::exists(world / "cells" / "1_0.json"));
  CHECK(fs::exists(world / "cells" / "0_-1.json"));

  // 아무것도 안 바뀌면 하나도 안 쓴다
  r = f.run("file.save");
  CHECK_EQ(r["cells_written"].size(), size_t(0));
  CHECK_EQ(r["cells_kept"].size(), size_t(3));

  // 나만 옮기면 그 셀만
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(b) + ",\"position\":[310,0,12]}]}");
  Json st = f.run("file.status", R"({"cells":true})");
  int changed = 0;
  for (auto& c : st["cells"].arr())
    if (c.str("status") == "changed") ++changed;
  CHECK_EQ(changed, 1);
  r = f.run("file.save");
  CHECK_EQ(r["cells_written"].size(), size_t(1));
  CHECK_EQ(r["cells_written"][0].as_str(), std::string("1_0"));

  // 가를 지우면 0_0 셀 파일이 사라진다
  f.run("scene.delete", "{\"ids\":[" + std::to_string(a) + "]}");
  r = f.run("file.save");
  CHECK_EQ(r["cells_removed"].size(), size_t(1));
  CHECK(!fs::exists(world / "cells" / "0_0.json"));

  Fx g;
  g.run("file.open", "{\"path\":" + q(world) + "}");
  CHECK(g.last_error.empty());
  CHECK_EQ(g.ed.scene().size(), size_t(2));
  CHECK(!g.ed.scene_dirty(g.ed.active_scene()));
  CHECK(near3(g.world(b), {310, 0, 12}));
  fs::remove_all(dir);
}

TEST_CASE("자동 저장과 복구: 저장 안 하고 끝나면 다음에 다시 열 수 있다") {
  const fs::path dir = temp_dir("recover");
  {
    Fx f;
    f.ed.set_data_dir(dir.generic_string());
    CHECK(!f.ed.recovery_available());
    f.box("남길 것", {1, 2, 3});
    f.run("file.autosave");
    CHECK(f.last_error.empty());
    CHECK(fs::exists(dir / "recovery" / "recovery.json"));
    f.box("끝나기 직전", {0, 0, 0});
    // 저장 안 하고 닫는다 → 소멸자가 마지막 상태를 남긴다
  }
  {
    Fx g;
    g.ed.set_data_dir(dir.generic_string());
    CHECK(g.ed.recovery_available());
    Json r = g.run("file.recover");
    CHECK(g.last_error.empty());
    CHECK(g.ed.active_scene().find("(복구)") != std::string::npos);
    CHECK_EQ(g.ed.scene().size(), size_t(2));
    CHECK(g.ed.scene_dirty(g.ed.active_scene()));  // 복구한 것은 저장 안 된 상태
    CHECK(!fs::exists(dir / "recovery" / "recovery.json"));
    // 저장하면 다음에는 복구할 것이 없다
    g.run("file.save.as", "{\"path\":" + q(dir / "r.pscene") + "}");
    CHECK(g.last_error.empty());
  }
  {
    Fx h;
    h.ed.set_data_dir(dir.generic_string());
    // 첫 씬(기본 씬)은 비어 있으니 남길 것이 없다
    CHECK(!h.ed.recovery_available());
  }
  fs::remove_all(dir);
}

TEST_CASE("복구를 끄면(내보낸 게임) 저장 안 한 채 끝나도 남기지 않고 알리지 않는다") {
  const fs::path dir = temp_dir("norecover");
  const fs::path rec = dir / "recovery" / "recovery.json";
  {
    Fx f;
    f.ed.set_recovery(false);
    f.ed.use_data_dir(dir.generic_string());
    f.box("게임 속 상자", {1, 2, 3});
    CHECK(!f.ed.autosave_tick());
  }
  CHECK(!fs::exists(rec));
  // 예전 판이 남긴 복구 파일이 있어도 묻지 않는다
  fs::create_directories(rec.parent_path());
  std::ofstream(rec) << "{}";
  {
    Fx g;
    g.ed.set_recovery(false);
    g.ed.use_data_dir(dir.generic_string());
    CHECK(!g.ed.recovery_available());
  }
  fs::remove_all(dir);
}

TEST_CASE("씬 복제본: 새 이름으로 통째로, 원본은 그대로") {
  Fx f;
  f.box("하나", {0, 0, 0});
  const std::string src = f.ed.active_scene();
  Json r = f.run("scene.clone", R"({"name":"사본"})");
  CHECK(f.last_error.empty());
  CHECK_EQ(f.ed.active_scene(), std::string("사본"));
  CHECK_EQ(f.ed.scene().size(), size_t(1));
  f.box("둘", {1, 0, 0});
  CHECK_EQ(f.ed.scene(src)->size(), size_t(1));
  f.run("scene.clone", R"({"name":"사본"})");
  CHECK(f.ed.active_scene() == std::string("사본 (2)"));
}

TEST_CASE("scene.tree flags: 노드마다 자기 숨김·잠금을 넣는다(새 에디터 아웃라이너)") {
  Fx f;
  const NodeId a = f.box("가", {0, 0, 0});
  f.box("나", {1, 0, 0});
  f.run("node.hide", "{\"ids\":[" + std::to_string(a) + "],\"hidden\":true}");
  f.run("node.lock", "{\"ids\":[" + std::to_string(a) + "],\"locked\":true}");
  const Json t = f.run("scene.tree", R"({"flags":true})");
  int hidden = 0, locked = 0;
  for (const auto& n : t["nodes"].arr()) {
    hidden += n.flag("hidden", false);
    locked += n.flag("locked", false);
  }
  CHECK_EQ(hidden, 1);
  CHECK_EQ(locked, 1);
  const Json plain = f.run("scene.tree");
  for (const auto& n : plain["nodes"].arr()) CHECK(!n.has("hidden"));
}

TEST_CASE("숨기기·잠그기·클릭 안 되게: 아래로 물려주고, 잠긴 것은 못 옮기고 못 지운다") {
  Fx f;
  const NodeId p = f.box("부모", {0, 0, 0});
  const NodeId c = f.box("자식", {1, 0, 0});
  f.run("scene.reparent", "{\"ids\":[" + std::to_string(c) + "],\"parent\":" + std::to_string(p) + ",\"keep_world\":true}");
  CHECK(near3(f.world(c), {1, 0, 0}));

  f.ed.set_selection({p, c});
  f.run("node.hide", "{\"ids\":[" + std::to_string(p) + "]}");
  CHECK(prism::editor::effective_flags(f.ed.scene(), c).hidden);
  CHECK(f.ed.selection().empty());  // 숨긴 것은 고르기에서 빠진다
  f.run("node.hide", "{\"ids\":[" + std::to_string(p) + "]}");  // 다시 누르면 보인다
  CHECK(!prism::editor::effective_flags(f.ed.scene(), c).hidden);
  f.run("node.hide", "{\"ids\":[" + std::to_string(c) + "],\"hidden\":true}");
  f.run("node.unhide.all");
  CHECK(!prism::editor::own_flags(*f.ed.scene().get(c)).hidden);
  CHECK(!f.ed.scene().get(c)->components.has("state"));  // 기본값이면 컴포넌트가 없다

  f.run("node.lock", "{\"ids\":[" + std::to_string(p) + "]}");
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(c) + ",\"position\":[5,0,0]}]}");
  CHECK(f.last_error.find("잠긴") != std::string::npos);
  f.run("scene.delete", "{\"ids\":[" + std::to_string(p) + "]}");
  CHECK(f.last_error.find("잠긴") != std::string::npos);
  CHECK(f.ed.scene().has(p));
  f.run("node.lock", "{\"ids\":[" + std::to_string(p) + "],\"locked\":false}");
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(c) + ",\"position\":[5,0,0]}]}");
  CHECK(f.last_error.empty());

  f.run("node.pickable", "{\"ids\":[" + std::to_string(c) + "],\"pickable\":false}");
  Json st = f.run("node.state", "{\"ids\":[" + std::to_string(c) + "]}");
  CHECK(st["nodes"][0].flag("unpickable", false));
  CHECK(!st["nodes"][0].flag("hidden", true));
  f.run("edit.undo");
  CHECK(!prism::editor::effective_flags(f.ed.scene(), c).unpickable);
}

TEST_CASE("그룹 만들기·풀기: 피벗은 바닥 가운데, 자식 월드 자리는 그대로, 그룹 안에 그룹") {
  Fx f;
  const NodeId a = f.box("가", {2, 0, 0});
  const NodeId b = f.box("나", {4, 0, 0});
  const NodeId c = f.box("다", {0, 0, 6});
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(b) + ",\"rotation\":[0,30,0],\"scale\":[2,1,1]}]}");
  const DVec3 wb = f.world(b);
  Json r = f.run("scene.group", "{\"ids\":[" + std::to_string(a) + "," + std::to_string(b) + "],\"name\":\"묶음\"}");
  CHECK(f.last_error.empty());
  const NodeId g = NodeId(r.num("id", 0));
  CHECK(f.ed.scene().get(a)->parent == g);
  CHECK(f.ed.scene().get(b)->parent == g);
  CHECK(near(f.world(g).y, -0.5));  // 상자 바닥
  CHECK(near3(f.world(a), {2, 0, 0}));
  CHECK(near3(f.world(b), wb));
  CHECK(f.ed.selection().size() == 1 && f.ed.selection()[0] == g);
  // 그룹 안에 그룹
  r = f.run("scene.group", "{\"ids\":[" + std::to_string(g) + "," + std::to_string(c) + "]}");
  const NodeId outer = NodeId(r.num("id", 0));
  CHECK(f.ed.scene().get(g)->parent == outer);
  CHECK(near3(f.world(c), {0, 0, 6}));
  // 바깥을 옮기면 다 같이 간다
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(outer) + ",\"position\":[0,10,0]}]}");
  CHECK(near(f.world(a).y, 10.5));  // 바깥 그룹 피벗이 y=-0.5였으므로
  f.run("edit.undo");
  // 풀기
  f.run("scene.ungroup", "{\"ids\":[" + std::to_string(outer) + "]}");
  CHECK(!f.ed.scene().has(outer));
  CHECK(f.ed.scene().get(g)->parent == 0);
  f.run("scene.ungroup", "{\"ids\":[" + std::to_string(g) + "]}");
  CHECK(!f.ed.scene().has(g));
  CHECK(f.ed.scene().get(b)->parent == 0);
  CHECK(near3(f.world(b), wb));
  CHECK_EQ(f.ed.selection().size(), size_t(2));
  // 한 번에 모두 되돌린다
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(f.ed.scene().get(a)->parent == outer || f.ed.scene().get(a)->parent == g);
  CHECK(f.ed.scene().has(outer));
}

TEST_CASE("레이어: 만들기, 넣기, 한꺼번에 숨기기·잠그기, 이름 바꾸기, 지우기, 되돌리기") {
  Fx f;
  const NodeId a = f.box("나무", {0, 0, 0});
  const NodeId b = f.box("집", {3, 0, 0});
  f.run("layer.add", R"({"name":"식물"})");
  CHECK(f.last_error.empty());
  f.run("layer.add", R"({"name":"식물"})");
  CHECK(!f.last_error.empty());
  f.run("layer.assign", "{\"ids\":[" + std::to_string(a) + "],\"layer\":\"식물\"}");
  f.run("layer.set", R"({"name":"식물","visible":false})");
  CHECK(prism::editor::effective_flags(f.ed.scene(), a).hidden);
  CHECK(!prism::editor::effective_flags(f.ed.scene(), b).hidden);
  f.run("edit.undo");
  CHECK(!prism::editor::effective_flags(f.ed.scene(), a).hidden);
  f.run("edit.redo");
  CHECK(prism::editor::effective_flags(f.ed.scene(), a).hidden);
  f.run("layer.set", R"({"name":"식물","visible":true,"locked":true})");
  CHECK(prism::editor::effective_flags(f.ed.scene(), a).locked);
  f.run("layer.set", R"({"name":"식물","rename":"나무들"})");
  CHECK_EQ(prism::editor::own_flags(*f.ed.scene().get(a)).layer, std::string("나무들"));
  Json l = f.run("layer.list");
  CHECK_EQ(l["layers"].size(), size_t(2));
  CHECK_EQ(l["layers"][1].num("count", 0), 1.0);
  f.run("layer.remove", R"({"name":"나무들"})");
  CHECK(f.ed.scene().layers().size() == 0);
  CHECK(!prism::editor::effective_flags(f.ed.scene(), a).locked);
  f.run("edit.undo");
  CHECK(f.ed.scene().layers().size() == 1);
  CHECK(prism::editor::effective_flags(f.ed.scene(), a).locked);
  // 레이어는 파일에도 남는다
  Json j = f.ed.scene().to_json();
  CHECK_EQ(j["layers"].size(), size_t(1));
}

TEST_CASE("찾기: 이름, 종류, 태그, 재질, 레이어") {
  Fx f;
  f.box("빨간 상자", {0, 0, 0});
  f.run("scene.create", R"({"name":"해","shape":"light"})");
  f.run("scene.create", R"({"name":"폴더","shape":"empty","components":{"tag":{"tags":["거리"],"note":""}}})");
  CHECK_EQ(f.run("scene.find", R"({"query":"상자"})").num("count", 0), 1.0);
  CHECK_EQ(f.run("scene.find", R"({"query":"t:light"})").num("count", 0), 1.0);
  CHECK_EQ(f.run("scene.find", R"({"query":"종류:빈"})").num("count", 0), 1.0);
  CHECK_EQ(f.run("scene.find", R"({"query":"tag:거리"})").num("count", 0), 1.0);
  CHECK_EQ(f.run("scene.find", R"({"query":"t:mesh 해"})").num("count", 0), 0.0);
  CHECK_EQ(f.run("scene.find", R"({"query":"mat:#cccccc"})").num("count", 0), 1.0);
  Json r = f.run("scene.find", R"({"query":"t:light","select":true})");
  CHECK_EQ(f.ed.selection().size(), size_t(1));
  CHECK_EQ(r["nodes"][0].str("kind"), std::string("light"));
}
