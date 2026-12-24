// 에디터 코어 테스트: 실행 취소 기록, 명령 검사, MCP 규칙, 팔레트·단축키, 인스펙터, 플러그인 관리, 도움말.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/mcp_server.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::McpServer;
using prism::editor::NodeId;

namespace {

double g_now = 1000.0;
double fake_clock() { return g_now; }

struct Fixture {
  Kernel kernel;
  Editor ed{kernel};
  Fixture() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    ed.set_clock(fake_clock);
  }
  Json run(const char* name, const char* args = "{}", const char* origin = "editor") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), origin, &error);
    last_error = error;
    return r;
  }
  NodeId make(const char* args) { return NodeId(run("scene.create", args)["id"].as_num()); }
  std::string last_error;
};

Json pos_of(Editor& ed, NodeId id) { return ed.scene().get(id)->components["transform"]["position"]; }

}  // namespace

TEST_CASE("에디터: 만들기·값 바꾸기·지우기가 기록 하나씩이 되고 되돌린다") {
  Fixture f;
  const NodeId a = f.make(R"({"name":"상자 A","shape":"box"})");
  CHECK(a != 0);
  CHECK_EQ(f.ed.selection().size(), size_t(1));
  f.run("scene.set", R"({"component":"transform","key":"position","value":[1,2,3]})");
  CHECK(pos_of(f.ed, a) == Json::parse("[1,2,3]"));
  CHECK_EQ(f.ed.history().size(), size_t(2));
  CHECK_EQ(f.ed.history()[0].label, std::string("만들기: 상자 A"));
  CHECK_EQ(f.ed.history()[1].label, std::string("상자 A의 transform.position 바꿈"));

  f.run("edit.undo");
  CHECK(pos_of(f.ed, a) == Json::parse("[0,0,0]"));
  f.run("edit.undo");
  CHECK(!f.ed.scene().has(a));
  f.run("edit.redo");
  f.run("edit.redo");
  CHECK(pos_of(f.ed, a) == Json::parse("[1,2,3]"));
  CHECK(f.ed.dirty());

  // 아래 노드까지 지우고 되돌리면 나무가 그대로 돌아온다
  const NodeId child = f.make((R"({"name":"아이","parent":)" + std::to_string(a) + "}").c_str());
  f.run("selection.set", (R"({"ids":[)" + std::to_string(a) + "]}").c_str());
  CHECK_EQ(f.run("scene.delete")["removed"].as_num(), 2.0);
  CHECK(!f.ed.scene().has(child));
  CHECK(f.ed.selection().empty());
  f.run("edit.undo");
  CHECK(f.ed.scene().has(child));
  CHECK_EQ(f.ed.scene().get(child)->parent, a);
}

TEST_CASE("씬: 노드 변경 기록 (렌더러가 바뀐 노드만 다시 본다)") {
  using prism::editor::NodeId;
  using prism::editor::Scene;
  Scene sc("a");
  std::vector<NodeId> got;
  const NodeId a = sc.create("a"), b = sc.create("b", a);
  uint64_t seen = sc.change_count();
  CHECK(sc.changes_since(seen, &got) && got.empty());
  sc.set_component(b, "mesh", Json::parse(R"({"shape":"box"})"));
  CHECK(sc.changes_since(seen, &got) && got == std::vector<NodeId>{b});
  // 같은 노드를 잇달아 고쳐도 본 뒤의 변경은 놓치지 않는다
  seen = sc.change_count();
  for (int i = 0; i < 3; ++i) {
    Json v = Json::object();
    v.set("k", double(i));
    sc.set_component(b, "mesh", v);
    CHECK(sc.change_count() != seen);
    CHECK(sc.changes_since(seen, &got) && !got.empty() && got.back() == b);
    seen = sc.change_count();
    CHECK(sc.changes_since(seen, &got) && got.empty());
  }
  // 본 뒤에 같은 노드를 여러 번 고쳐도 그 전에 고친 노드는 나오지 않는다
  sc.set_component(a, "mesh", Json(1.0));
  seen = sc.change_count();
  for (int i = 0; i < 5; ++i) sc.set_component(b, "mesh", Json(double(i)));
  CHECK(sc.changes_since(seen, &got) && got == std::vector<NodeId>{b});
  seen = sc.change_count();
  // 환경·그리기 설정은 노드 변경이 아니다
  sc.raw_set_environment(Json::object());
  sc.raw_set_render(Json::object());
  CHECK(sc.change_count() == seen);
  // 되돌리기의 날것 연산도 적는다
  const Json keep = sc.node_json(b);
  sc.raw_erase(b);
  CHECK(sc.changes_since(seen, &got) && got == std::vector<NodeId>{b});
  seen = sc.change_count();
  sc.raw_put(keep);
  CHECK(sc.changes_since(seen, &got) && got == std::vector<NodeId>{b});
  // 레이어는 많은 노드를 숨길 수 있다: 모두 다시
  seen = sc.change_count();
  sc.raw_set_layers(Json::array());
  CHECK(!sc.changes_since(seen, &got));
  // 넘침
  seen = sc.change_count();
  for (int i = 0; i < 70000; ++i) sc.set_component(i % 2 ? a : b, "mesh", Json(double(i)));
  CHECK(!sc.changes_since(seen, &got));
  seen = sc.change_count();
  CHECK(sc.changes_since(seen, &got) && got.empty());
  // 다른 씬의 수로는 물을 수 없다
  Scene other("b");
  other.create("x");
  CHECK(!other.changes_since(seen, &got));
  CHECK(!sc.changes_since(other.change_count(), &got));
}

TEST_CASE("에디터: 같은 설정을 이어서 바꾸면 기록 한 줄로 묶는다") {
  Fixture f;
  const auto ev = [&] { return f.run("render.settings")["settings"].num("exposure_ev", -99); };
  const double first = ev();
  f.run("render.settings", R"({"exposure_ev":1})");
  f.run("render.settings", R"({"exposure_ev":2})");
  // 끌기 한 번(묶음)도 그 안이 같은 설정뿐이면 이어진다
  f.ed.group_begin("노출 보정");
  f.run("render.settings", R"({"exposure_ev":2.5})");
  f.run("render.settings", R"({"exposure_ev":3})");
  f.ed.group_end();
  CHECK_EQ(f.ed.history().size(), size_t(1));
  CHECK_EQ(f.ed.history()[0].states.size(), size_t(1));  // 가운데 값은 들고 있지 않는다
  f.run("edit.undo");
  CHECK_EQ(ev(), first);
  f.run("edit.redo");
  CHECK_EQ(ev(), 3.0);

  // 다른 칸, 다른 명령, 시간이 지난 것, AI가 바꾼 것은 따로 남는다
  f.run("render.settings", R"({"bloom":0.2})");
  CHECK_EQ(f.ed.history().size(), size_t(2));
  f.run("render.settings", R"({"exposure_ev":1})");
  CHECK_EQ(f.ed.history().size(), size_t(3));
  g_now += 60;
  f.run("render.settings", R"({"exposure_ev":2})");
  CHECK_EQ(f.ed.history().size(), size_t(4));
  f.run("render.settings", R"({"exposure_ev":0.5})", "mcp");
  f.run("render.settings", R"({"exposure_ev":0.6})", "mcp");
  CHECK_EQ(f.ed.history().size(), size_t(6));

  // 저장한 자리를 넘어 묶지 않는다: 저장한 뒤 바꾸면 저장 안 함으로 보인다
  f.run("render.settings", R"({"exposure_ev":1.5})");
  f.ed.mark_saved();
  f.run("render.settings", R"({"exposure_ev":1.6})");
  CHECK(f.ed.dirty());
  f.run("edit.undo");
  CHECK_EQ(ev(), 1.5);
  CHECK(!f.ed.dirty());
  // 되돌린 뒤 바꾼 것은 새 줄이다
  const size_t pos = f.ed.history_pos();
  f.run("render.settings", R"({"exposure_ev":1.7})");
  CHECK_EQ(f.ed.history_pos(), pos + 1);
  // 처음 값으로 돌아오면 빈 줄을 남기지 않는다
  f.run("render.settings", R"({"exposure_ev":1.5})");
  CHECK_EQ(f.ed.history_pos(), pos);
}

TEST_CASE("에디터: 묶음과 edit.batch는 기록 하나, 실패하면 모두 되돌린다") {
  Fixture f;
  f.ed.group_begin("끌어서 옮기기");
  const NodeId a = f.make(R"({"name":"A"})");
  for (int i = 1; i <= 5; ++i)
    f.run("scene.set", (R"({"component":"transform","key":"position","value":[)" + std::to_string(i) + ",0,0]}").c_str());
  f.ed.group_end();
  CHECK_EQ(f.ed.history().size(), size_t(1));
  CHECK_EQ(f.ed.history()[0].label, std::string("끌어서 옮기기"));

  Json r = f.run("edit.batch", R"({"label":"AI: 건물 3개 만들기","calls":[
      {"command":"scene.create","args":{"name":"건물 1"}},
      {"command":"scene.create","args":{"name":"건물 2"}},
      {"command":"scene.create","args":{"name":"건물 3"}}]})",
                 "mcp");
  CHECK_EQ(r["results"].size(), size_t(3));
  CHECK_EQ(f.ed.history().size(), size_t(2));
  CHECK_EQ(f.ed.history()[1].label, std::string("AI: 건물 3개 만들기"));
  CHECK_EQ(f.ed.history()[1].origin, std::string("mcp"));
  CHECK_EQ(f.ed.scene().size(), size_t(4));

  // 하나라도 실패하면 앞의 것도 남지 않는다
  f.run("edit.batch", R"({"calls":[{"command":"scene.create","args":{"name":"X"}},
                                   {"command":"scene.create","args":{"shape":"없는 모양"}}]})");
  CHECK(!f.last_error.empty());
  CHECK_EQ(f.ed.scene().size(), size_t(4));
  CHECK_EQ(f.ed.history().size(), size_t(2));

  // 되돌리면 건물 3개가 한 번에 사라진다
  f.run("edit.undo");
  CHECK_EQ(f.ed.scene().size(), size_t(1));
  CHECK(pos_of(f.ed, a) == Json::parse("[5,0,0]"));
  // 기록 시점으로 가기
  f.run("edit.jump", R"({"index":-1})");
  CHECK_EQ(f.ed.scene().size(), size_t(0));
  f.run("edit.jump", R"({"index":1})");
  CHECK_EQ(f.ed.scene().size(), size_t(4));
}

TEST_CASE("에디터: 여러 노드 값 바꾸기 이름, 복제, 다른 씬으로 복사") {
  Fixture f;
  const NodeId a = f.make(R"({"name":"A","position":[1,0,0]})");
  const NodeId b = f.make(R"({"name":"B","position":[2,0,0]})");
  f.run("selection.set", (R"({"ids":[)" + std::to_string(a) + "," + std::to_string(b) + "]}").c_str());
  f.run("scene.set", R"({"component":"mesh","key":"color","value":[1,0,0]})");
  CHECK_EQ(f.ed.history().back().label, std::string("노드 2개의 mesh.color 바꿈"));

  Json d = f.run("scene.duplicate");
  CHECK_EQ(d["ids"].size(), size_t(2));
  CHECK_EQ(f.ed.scene().size(), size_t(4));
  CHECK_EQ(f.ed.scene().index_in_parent(NodeId(d["ids"].arr()[0].as_num())), 1);  // A 바로 뒤
  CHECK_EQ(f.ed.selection().size(), size_t(2));

  f.run("scene.new", R"({"name":"씬 2"})");
  CHECK_EQ(f.ed.active_scene(), std::string("씬 2"));
  f.run("scene.open", R"({"name":"씬 1"})");
  f.run("selection.set", (R"({"ids":[)" + std::to_string(a) + "]}").c_str());
  Json c = f.run("scene.copyto", R"({"scene":"씬 2"})");
  CHECK_EQ(c["ids"].size(), size_t(1));
  CHECK_EQ(f.ed.scene("씬 2")->size(), size_t(1));
  f.run("edit.undo");
  CHECK_EQ(f.ed.scene("씬 2")->size(), size_t(0));
  // 씬 만들기도 되돌린다
  f.run("edit.undo");
  CHECK(f.ed.scene("씬 2") == nullptr);
}

TEST_CASE("에디터: 잘못된 인자는 이유와 함께 막고 알림에 남긴다") {
  Fixture f;
  f.run("scene.create", R"({"shape":"teapot"})");
  CHECK(f.last_error.find("shape") != std::string::npos);
  CHECK(!f.ed.log().empty());
  CHECK_EQ(f.ed.log().back().level, std::string("error"));
  CHECK_EQ(f.ed.history().size(), size_t(0));

  const NodeId a = f.make(R"({"shape":"light"})");
  f.run("scene.set", R"({"component":"light","key":"intensity","value":-5})");
  CHECK(f.last_error.find("intensity") != std::string::npos);

  // 다른 길로 들어온 잘못된 값은 인스펙터가 빨갛게 이유를 보인다
  Json bad = f.ed.scene().get(a)->components["light"];
  bad.set("intensity", -5.0);
  f.ed.scene().set_component(a, "light", bad);
  Json insp = f.run("inspector.get");
  bool found = false;
  for (auto& c : insp["components"].arr())
    for (auto& fld : c["fields"].arr())
      if (fld.str("key") == "intensity") found = fld["issues"].size() == 1;
  CHECK(found);
  Json chk = f.run("inspector.check", R"({"component":"light","key":"type","value":"laser"})");
  CHECK(!chk.flag("ok", true));
  CHECK_EQ(f.run("log.list", R"({"level":"error"})")["entries"].size(), size_t(2));
}

TEST_CASE("에디터: 인스펙터는 여러 노드의 다른 값을 '여러 값'으로 보이고 한 번에 바꾼다") {
  Fixture f;
  const NodeId a = f.make(R"({"name":"A","position":[1,0,0]})");
  const NodeId b = f.make(R"({"name":"B","position":[2,0,0],"shape":"sphere"})");
  f.run("selection.set", (R"({"ids":[)" + std::to_string(a) + "," + std::to_string(b) + "]}").c_str());
  Json insp = f.run("inspector.get");
  CHECK_EQ(insp["count"].as_num(), 2.0);
  CHECK(insp["name"].flag("mixed", false));
  bool pos_mixed = false, scale_same = false, shape_mixed = false;
  for (auto& c : insp["components"].arr())
    for (auto& fld : c["fields"].arr()) {
      if (c.str("name") == "transform" && fld.str("key") == "position") pos_mixed = fld.flag("mixed", false);
      if (c.str("name") == "transform" && fld.str("key") == "scale") scale_same = fld["value"] == Json::parse("[1,1,1]");
      if (c.str("name") == "mesh" && fld.str("key") == "shape") shape_mixed = fld.flag("mixed", false);
    }
  CHECK(pos_mixed);
  CHECK(scale_same);
  CHECK(shape_mixed);
  f.run("scene.set", R"({"component":"mesh","key":"shape","value":"cone"})");
  CHECK_EQ(f.ed.scene().get(b)->components["mesh"].str("shape"), std::string("cone"));

  // 컴포넌트 찾아 붙이기
  Json found = f.run("component.list", R"({"query":"광"})");
  CHECK(found["components"].size() >= 1);
  CHECK_EQ(found["components"].arr()[0].str("name"), std::string("light"));
  f.run("component.add", R"({"component":"tag"})");
  CHECK(f.ed.scene().get(a)->components.has("tag"));
  f.run("edit.undo");
  CHECK(!f.ed.scene().get(a)->components.has("tag"));
}

namespace {
int g_value = 0;
int32_t value_get(void*, const char*, PrismCommandCtx* ctx) {
  prism::detail::command_result(ctx, ("{\"value\":" + std::to_string(g_value) + "}").c_str());
  return 0;
}
int32_t value_set(void*, const char* args, PrismCommandCtx* ctx) {
  g_value = int(Json::parse(args).num("value", 0));
  prism::detail::command_result(ctx, "{}");
  return 0;
}
}  // namespace

TEST_CASE("에디터: 씬 밖 상태는 x-undo로 되돌린다") {
  Fixture f;
  g_value = 3;
  PrismCommandDesc get{"test.value.get", "값", R"({"type":"object","x-readonly":true})", value_get, nullptr};
  PrismCommandDesc set{"test.value.set", "값 바꾸기",
                       R"({"type":"object","title":"값 바꾸기","x-undo":{"read":"test.value.get","write":"test.value.set"},
                           "required":["value"],"properties":{"value":{"type":"integer"}}})",
                       value_set, nullptr};
  f.kernel.commands().add(get, "test");
  f.kernel.commands().add(set, "test");
  f.run("test.value.set", R"({"value":9})");
  CHECK_EQ(g_value, 9);
  CHECK_EQ(f.ed.history().size(), size_t(1));
  CHECK_EQ(f.ed.history()[0].label, std::string("값 바꾸기"));
  f.run("edit.undo");
  CHECK_EQ(g_value, 3);
  f.run("edit.redo");
  CHECK_EQ(g_value, 9);
  // Kernel::call(C API)도 같은 기록을 지난다
  f.kernel.call("test.value.set", R"({"value":4})", "api");
  CHECK_EQ(f.ed.history().size(), size_t(2));
}

TEST_CASE("MCP 규칙: 꺼짐, 읽기 전용, 사람만, 확인 뒤 적용, 되돌릴 수 없는 명령") {
  Fixture f;
  f.run("mcp.set", R"({"readonly":true})", "mcp");
  CHECK(f.last_error.find("사람만") != std::string::npos);
  f.run("mcp.set", R"({"readonly":true})");
  f.run("scene.create", "{}", "mcp");
  CHECK(f.last_error.find("읽기 전용") != std::string::npos);
  f.run("scene.tree", "{}", "mcp");
  CHECK(f.last_error.empty());

  f.run("mcp.set", R"({"readonly":false,"approval":true})");
  Json p = f.run("scene.create", R"({"name":"AI 상자"})", "mcp");
  CHECK(p.has("pending"));
  CHECK_EQ(f.ed.scene().size(), size_t(0));
  CHECK_EQ(f.run("mcp.pending")["pending"].size(), size_t(1));
  f.run("mcp.approve", ("{\"id\":" + std::to_string(int(p["pending"].as_num())) + "}").c_str());
  CHECK_EQ(f.ed.scene().size(), size_t(1));
  CHECK_EQ(f.ed.history().back().origin, std::string("mcp"));
  // AI가 바꾼 노드는 뷰포트에 표시하려고 모아 둔다
  CHECK_EQ(f.run("mcp.activity")["nodes"].size(), size_t(1));
  g_now += 60;
  CHECK_EQ(f.run("mcp.activity")["nodes"].size(), size_t(0));

  Json q = f.run("scene.create", "{}", "mcp");
  CHECK(f.run("mcp.reject", ("{\"id\":" + std::to_string(int(q["pending"].as_num())) + "}").c_str()).is_obj());
  CHECK_EQ(f.ed.scene().size(), size_t(1));

  f.run("mcp.set", R"({"enabled":false})");
  f.run("scene.tree", "{}", "mcp");
  CHECK(f.last_error.find("꺼져") != std::string::npos);
  f.run("mcp.set", R"({"enabled":true,"approval":false})");

  // 되돌릴 수 없는 명령은 confirm 없이는 돌지 않는다
  f.run("plugin.scaffold", R"({"name":"acme.trees"})");
  CHECK(f.last_error.find("되돌릴 수 없는") != std::string::npos);
}

TEST_CASE("단축키: 바꾸기, 겹침 알림, 키 이름 맞추기") {
  Fixture f;
  CHECK_EQ(Editor::normalize_key("shift+ctrl+z"), std::string("Ctrl+Shift+Z"));
  CHECK_EQ(Editor::normalize_key("cmd+k"), std::string("Ctrl+K"));
  CHECK_EQ(Editor::normalize_key("Ctrl+"), std::string());
  CHECK_EQ(f.ed.command_for_key("Ctrl+Z"), std::string("edit.undo"));
  CHECK_EQ(f.ed.command_for_key("Ctrl+D"), std::string("scene.duplicate"));
  Json r = f.run("keymap.set", R"({"command":"scene.rename","keys":["ctrl+d"]})");
  CHECK_EQ(r["conflicts"].size(), size_t(1));
  CHECK_EQ(r["conflicts"].arr()[0].str("command"), std::string("scene.duplicate"));
  f.run("keymap.set", R"({"command":"scene.rename","keys":["F2"]})");
  CHECK_EQ(f.ed.command_for_key("F2"), std::string("scene.rename"));
  f.run("keymap.reset");
  CHECK_EQ(f.ed.command_for_key("F2"), std::string());
}

TEST_CASE("명령 팔레트와 오른쪽 클릭 메뉴") {
  Fixture f;
  Json r = f.run("palette.search", R"({"query":"실행 취소"})");
  CHECK(r["commands"].size() >= 1);
  CHECK_EQ(r["commands"].arr()[0].str("name"), std::string("edit.undo"));
  CHECK(r["commands"].arr()[0]["keys"] == Json::parse(R"(["Ctrl+Z"])"));
  CHECK_EQ(f.run("palette.search", R"({"query":"dup"})")["commands"].arr()[0].str("name"), std::string("scene.duplicate"));
  CHECK(f.run("palette.search")["commands"].size() >= 30);

  auto has = [](const Json& list, const char* name) {
    for (auto& c : list["commands"].arr())
      if (c.str("name") == name) return true;
    return false;
  };
  Json empty = f.run("context.commands");
  CHECK(has(empty, "scene.create"));
  CHECK(!has(empty, "scene.delete"));
  f.make("{}");
  Json node = f.run("context.commands");
  CHECK(has(node, "scene.delete"));
  CHECK(has(node, "scene.duplicate"));
}

TEST_CASE("오른쪽 클릭 메뉴는 고른 노드에 맞는 명령만 (x-when)") {
  Fixture f;
  auto has = [&f](const char* name) {
    const Json list = f.run("context.commands");
    for (auto& c : list["commands"].arr())
      if (c.str("name") == name) return true;
    return false;
  };
  auto pick = [&f](std::vector<NodeId> ids) {
    std::string s;
    for (NodeId id : ids) s += (s.empty() ? "" : ",") + std::to_string(id);
    f.run("selection.set", ("{\"ids\":[" + s + "]}").c_str());
  };
  const NodeId box = f.make(R"({"shape":"box"})"), other = f.make(R"({"shape":"box"})"), third = f.make(R"({"shape":"box"})");
  const NodeId lamp = f.make(R"({"shape":"light"})");

  pick({box});
  CHECK(has("material.assign"));
  CHECK(has("mesh.separate"));
  for (const char* no : {"light.unit", "water.preset", "particles.burst", "fire.ignite", "prefab.apply", "prefab.unpack", "array.apply",
                         "array.bake", "scene.ungroup", "mesh.merge", "mesh.unmerge", "align.nodes"})
    CHECK(!has(no));
  pick({lamp});
  CHECK(has("light.unit"));
  CHECK(has("scene.delete"));
  CHECK(!has("material.assign"));
  CHECK(!has("mesh.info"));
  // 섞어 고르면 하나라도 맞는 것은 보인다
  pick({box, lamp});
  CHECK(has("light.unit"));
  CHECK(has("material.assign"));
  CHECK(has("align.nodes"));
  CHECK(!has("align.distribute"));
  CHECK(!has("mesh.merge"));
  pick({box, other, third});
  CHECK(has("mesh.merge"));
  CHECK(has("align.distribute"));
  // 그룹은 아래의 메시로 합칠 수 있고, 배열의 복제본에서도 배열 명령이 보인다
  f.run("scene.group", "{}");
  CHECK(has("scene.ungroup"));
  CHECK(has("mesh.merge"));
  f.run("mesh.merge", "{}");
  CHECK(has("mesh.unmerge"));
  CHECK(!has("scene.ungroup"));
  f.run("array.make", "{}");
  CHECK(has("array.apply"));
  const auto& kids = f.ed.scene().get(f.ed.selection()[0])->children;
  CHECK(!kids.empty());
  pick({kids[0]});
  CHECK(has("array.apply"));
  CHECK(has("array.bake"));
}

TEST_CASE("상태 막대와 설정") {
  Fixture f;
  f.make(R"({"shape":"box"})");
  f.make(R"({"shape":"box"})");
  f.ed.view().frame_ms = 8.0;
  Json s = f.run("status.get");
  CHECK_EQ(s["selection"].as_num(), 1.0);
  CHECK_EQ(s["nodes"].as_num(), 2.0);
  CHECK_EQ(s["triangles"].as_num(), 24.0);
  CHECK_EQ(s["fps"].as_num(), 125.0);
  CHECK(s.flag("dirty", false));
  f.ed.mark_saved();
  CHECK(!f.run("status.get").flag("dirty", true));

  f.run("settings.set", R"({"autosave_minutes":500})");
  CHECK(!f.last_error.empty());
  f.run("settings.set", R"({"units":"cm","camera_speed":2})");
  CHECK_EQ(f.ed.settings().str("units"), std::string("cm"));
  CHECK_EQ(f.ed.settings().num("autosave_minutes", 0), 5.0);
}

TEST_CASE("플러그인 관리: 켜기·끄기, 다시 불러와도 상태 유지, 틀 복사") {
  Fixture f;
  Json list = f.run("plugin.list");
  bool found = false;
  for (auto& p : list["plugins"].arr())
    if (p.str("name") == "prism.template") found = p.flag("enabled", false) && p["commands"].size() == 1;
  CHECK(found);
  CHECK_EQ(f.run("template.hello", R"({"name":"프리즘"})")["count"].as_num(), 1.0);
  CHECK_EQ(f.run("template.hello")["count"].as_num(), 2.0);
  f.run("plugin.reload", R"({"name":"prism.template"})");
  CHECK(f.last_error.empty());
  CHECK_EQ(f.run("template.hello")["count"].as_num(), 3.0);
  f.run("plugin.enable", R"({"name":"prism.template","enabled":false})");
  f.run("template.hello");
  CHECK(!f.last_error.empty());
  f.run("plugin.enable", R"({"name":"prism.template","enabled":true})");
  CHECK_EQ(f.run("template.hello")["count"].as_num(), 4.0);

#ifdef PRISM_TEMPLATE_DIR
  namespace fs = std::filesystem;
  f.ed.set_template_dir(PRISM_TEMPLATE_DIR);
  const fs::path out = fs::temp_directory_path() / ("prism_scaffold_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::remove_all(out);
  Json r = f.run("plugin.scaffold", (R"({"name":"acme.trees","confirm":true,"dir":")" + out.generic_string() + "\"}").c_str());
  CHECK(f.last_error.empty());
  CHECK(fs::exists(out / "trees.cpp"));
  CHECK(fs::exists(out / "editor" / "README.md"));
  CHECK(fs::exists(out / "editor" / "index.ts"));
  CHECK(fs::exists(out / "mcp" / "README.md"));
  std::string text;
  {  // 윈도우는 열린 파일이 있는 폴더를 지우지 못한다
    std::ifstream in(out / "trees.cpp");
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  CHECK(text.find("\"acme.trees\"") != std::string::npos);
  CHECK(text.find("PRISM_PLUGIN_ENTRY(acme_trees)") != std::string::npos);
  CHECK(text.find("\"trees.hello\"") != std::string::npos);
  CHECK(text.find("prism.template") == std::string::npos);
  std::error_code ec;
  fs::remove_all(out, ec);
  CHECK(!ec);
#endif
}

TEST_CASE("도움말: 명령 스키마에서 사람 도움말과 MCP 문서를 만든다") {
  Fixture f;
  Json h = f.run("help.command", R"({"name":"scene.create"})");
  CHECK_EQ(h.str("tool"), std::string("scene_create"));
  const std::string md = h.str("markdown");
  CHECK(md.find("### 노드 만들기 (`scene.create`)") != std::string::npos);
  CHECK(md.find("| `shape` |") != std::string::npos);
  const std::string docs = f.run("help.docs")["markdown"].as_str();
  CHECK(docs.find("`edit.undo`") != std::string::npos);
  CHECK(docs.find("단축키 `Ctrl+Z`") != std::string::npos);
  CHECK(docs.find("사람만") != std::string::npos);
}

TEST_CASE("MCP 서버: 초기화, 도구 목록, 호출이 사람과 같은 기록에 남는다") {
  Fixture f;
  McpServer s(f.ed);
  Json init = Json::parse(s.handle(
      R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","clientInfo":{"name":"test"}}})"));
  CHECK_EQ(init["result"].str("protocolVersion"), std::string("2025-03-26"));
  CHECK_EQ(init["result"]["serverInfo"].str("name"), std::string("prism-engine"));
  CHECK(s.handle(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty());
  CHECK_EQ(f.ed.mcp().client, std::string("test"));

  Json tools = Json::parse(s.handle(R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})"))["result"]["tools"];
  bool create = false, human = false, tree_ro = false;
  for (auto& t : tools.arr()) {
    if (t.str("name") == "scene_create") create = !t["inputSchema"].has("x-context");
    if (t.str("name") == "mcp_set") human = true;
    if (t.str("name") == "scene_tree") tree_ro = t["annotations"].flag("readOnlyHint", false);
  }
  CHECK(create);
  CHECK(!human);
  CHECK(tree_ro);

  Json call = Json::parse(s.handle(
      R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"scene_create","arguments":{"name":"AI 탑"}}})"));
  CHECK(!call["result"].flag("isError", false));
  CHECK(call["result"]["structuredContent"]["id"].is_num());
  CHECK_EQ(f.ed.history().back().origin, std::string("mcp"));
  // 사람이 Ctrl+Z로 AI가 한 일을 되돌린다
  f.run(f.ed.command_for_key("Ctrl+Z").c_str());
  CHECK_EQ(f.ed.scene().size(), size_t(0));

  Json bad = Json::parse(s.handle(
      R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"scene_create","arguments":{"shape":1}}})"));
  CHECK(bad["result"].flag("isError", false));
  Json unknown = Json::parse(s.handle(R"({"jsonrpc":"2.0","id":5,"method":"nope"})"));
  CHECK_EQ(unknown["error"].num("code", 0), -32601.0);
  CHECK_EQ(Json::parse(s.handle("{bad"))["error"].num("code", 0), -32700.0);
}
