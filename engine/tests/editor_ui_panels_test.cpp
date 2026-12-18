// 에디터 화면 테스트 (C1-7): 패널 자리 옮기기·탭·배치 저장, 테마·배율·언어, 키보드로 패널 돌기,
// 플러그인 명령 패널(x-panel), 아웃라이너 찾기·접기·셀로 묶기·이름 바꾸기·끌어 놓기, 복구 묻기, 큰 씬.
#include <imgui.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/state.hpp"
#include "ui_fixture.hpp"

using prism::editor::Json;
using prism::editor::NodeId;
using Fixture = prism::test::UiFixture;
namespace fs = std::filesystem;

namespace {

bool contains(const std::vector<NodeId>& v, NodeId id) {
  for (NodeId x : v)
    if (x == id) return true;
  return false;
}

std::vector<std::string> ids_in(const Json& layout, const char* region) {
  std::vector<std::string> out;
  if (layout[region].is_arr())
    for (const Json& j : layout[region].arr()) out.push_back(j.as_str());
  return out;
}

bool has(const std::vector<std::string>& v, const std::string& s) {
  for (auto& x : v)
    if (x == s) return true;
  return false;
}

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_ui_") + tag + "_" + std::to_string(n));
  fs::create_directories(p);
  return p;
}

}  // namespace

TEST_CASE("패널: 자리 옮기기, 띄우기, 숨기기, 아래 자리 통째로") {
  Fixture f;
  f.frame();
  CHECK_EQ(f.ui->panel_region("outliner"), std::string("left"));
  CHECK_EQ(f.ui->panel_region("inspector"), std::string("right"));
  CHECK_EQ(f.ui->panel_region("log"), std::string("bottom"));
  const auto v0 = f.ui->view();

  // 아웃라이너를 오른쪽 탭으로: 왼쪽이 비어 3D 뷰가 왼쪽 끝까지
  CHECK(f.ui->move_panel("outliner", "right"));
  f.frame();
  CHECK_EQ(f.ui->panel_region("outliner"), std::string("right"));
  CHECK(f.ui->view().x < 10);
  CHECK(f.ui->view().w > v0.w);
  // 띄우기: 떠 있는 창은 3D 뷰를 줄이지 않는다
  CHECK(f.ui->move_panel("inspector", "float"));
  CHECK(f.ui->move_panel("outliner", "float"));
  f.frame();
  f.frame();
  CHECK_EQ(f.ui->panel_region("inspector"), std::string("float"));
  CHECK(f.ui->view().x + f.ui->view().w > 1270);
  // 맨 앞 탭으로 다시 왼쪽에
  CHECK(f.ui->move_panel("outliner", "left", 0));
  CHECK(!f.ui->move_panel("outliner", "위"));
  CHECK(!f.ui->move_panel("없는 패널", "left"));
  f.frame();
  // 숨기면 자리가 ""이고, 다시 보이면 원래 배치의 자리로
  f.ui->show_panel("history", false);
  CHECK_EQ(f.ui->panel_region("history"), std::string());
  CHECK(!f.ui->panel_shown("history"));
  f.ui->show_panel("history", true);
  CHECK_EQ(f.ui->panel_region("history"), std::string("bottom"));
  f.ui->show_panel("bottom", false);
  f.frame();
  CHECK(!f.ui->panel_shown("log"));
  CHECK(f.ui->view().y + f.ui->view().h > 760);
  f.ui->show_panel("bottom", true);
  f.frame();
  CHECK(f.ui->panel_shown("log"));
}

TEST_CASE("배치: 편집·도시·조명, 저장한 배치는 설정에 남고 다시 연다") {
  Fixture f;
  f.frame();
  const auto names = f.ui->layout_names();
  CHECK(has(names, "편집"));
  CHECK(has(names, "도시"));
  CHECK(has(names, "조명"));

  CHECK(f.ui->load_layout("도시"));
  f.frame();
  CHECK_EQ(f.ed.settings().str("layout", ""), std::string("도시"));
  CHECK_EQ(f.ui->panel_region("plugins"), std::string("right"));
  CHECK(f.ui->load_layout("조명"));
  f.frame();
  CHECK_EQ(f.ui->panel_region("settings"), std::string("right"));
  std::string err;
  CHECK(!f.ui->load_layout("없는 배치", &err));
  CHECK(!err.empty());

  // 내 배치: 지금 모양을 이름으로 남긴다
  f.ui->move_panel("mcp", "left");
  CHECK(f.ui->save_layout("내 배치"));
  CHECK(has(f.ui->layout_names(), "내 배치"));
  CHECK(f.ed.settings()["layouts"]["내 배치"].is_obj());
  CHECK(f.ui->load_layout("편집"));
  CHECK_EQ(f.ui->panel_region("mcp"), std::string("bottom"));
  CHECK(f.ui->load_layout("내 배치"));
  CHECK_EQ(f.ui->panel_region("mcp"), std::string("left"));

  // 배치 JSON은 왕복된다
  const Json j = f.ui->layout_json();
  CHECK(has(ids_in(j, "left"), "mcp"));
  CHECK(f.ui->load_layout("편집"));
  CHECK(f.ui->apply_layout(j));
  CHECK_EQ(f.ui->panel_region("mcp"), std::string("left"));
  CHECK(!f.ui->apply_layout(Json::parse(R"({"left":3})"), &err));

  // 명령으로도 (MCP·팔레트와 같은 길)
  f.run("ui.layout.load", R"({"name":"도시"})");
  CHECK_EQ(f.ed.settings().str("layout", ""), std::string("도시"));
  const Json list = f.run("ui.layout.list");
  CHECK(list.is_obj() || list.is_arr() || list.is_str());
  f.run("ui.panel", R"({"name":"log","region":"float"})");
  CHECK_EQ(f.ui->panel_region("log"), std::string("float"));
  f.run("ui.layout.reset");
  f.frame();
}

TEST_CASE("배치: 옮긴 모양은 지금 배치 이름으로 저절로 남는다") {
  Fixture f;
  f.frame();
  f.ui->move_panel("help", "right");
  // 같은 설정으로 새 화면을 만들면 그 모양으로 열린다 (앱을 다시 켠 것과 같다)
  f.ui.reset();
  f.ui = std::make_unique<prism::ui::EditorUi>(f.ed);
  f.frame();
  CHECK_EQ(f.ui->panel_region("help"), std::string("right"));
}

TEST_CASE("테마·화면 배율·언어: 설정을 바꾸면 다음 프레임에 바뀐다") {
  Fixture f;
  f.frame();
  const ImVec4 dark = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
  f.run("settings.set", R"({"theme":"light"})");
  f.frame();
  const ImVec4 light = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
  CHECK(light.x > dark.x + 0.2f);
  const float pad = ImGui::GetStyle().WindowPadding.x;
  f.run("settings.set", R"({"ui_scale":2})");
  f.frame();
  CHECK(std::fabs(ImGui::GetStyle().WindowPadding.x - pad * 2.0f) < 0.6f);
  f.run("settings.set", R"({"ui_scale":1,"theme":"dark"})");
  f.frame();
  CHECK(std::fabs(ImGui::GetStyle().WindowPadding.x - pad) < 0.6f);

  CHECK_EQ(std::string(f.ui->tr("파일")), std::string("파일"));
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
  CHECK_EQ(std::string(f.ui->tr("파일")), std::string("File"));
  CHECK_EQ(std::string(f.ui->tr("번역 없는 말")), std::string("번역 없는 말"));
  f.frame();
}

TEST_CASE("키보드: F6으로 패널을 돌고 Shift+F6으로 되돌아간다") {
  Fixture f;
  f.frame();
  f.ui->focus_panel("outliner");
  f.frame();
  CHECK_EQ(f.ui->focused_panel(), std::string("outliner"));
  std::vector<std::string> seen;
  for (int i = 0; i < 4; ++i) {
    f.key(ImGuiKey_F6);
    seen.push_back(f.ui->focused_panel());
  }
  CHECK(has(seen, "view"));
  CHECK(has(seen, "inspector"));
  const std::string at = f.ui->focused_panel();
  f.key(ImGuiKey_F6);
  f.key(ImGuiKey_F6, false, true);
  CHECK_EQ(f.ui->focused_panel(), at);
  f.ui->focus_panel("log");
  f.frame();
  CHECK_EQ(f.ui->focused_panel(), std::string("log"));
  CHECK_EQ(f.ui->panel_region("log"), std::string("bottom"));
}

TEST_CASE("플러그인 패널: 스키마에 x-panel이 있는 명령은 보기 메뉴의 패널이 된다") {
  Fixture f;
  f.frame();
  // 틀 플러그인의 인사 명령은 x-panel
  CHECK(f.ui->panel("cmd:template.hello") != nullptr);
  CHECK_EQ(f.ui->panel("cmd:template.hello")->title, std::string("인사"));
  CHECK_EQ(f.ui->panel_region("cmd:template.hello"), std::string());  // 처음엔 숨김

  // 실행 중에 더한 명령도 다음 프레임에 패널이 된다. 읽기 전용이고 꼭 넣을 인자가 없으면 열 때 한 번 돈다
  static int calls = 0;
  PrismCommandDesc d{};
  d.name = "test.panel";
  d.description = "시험 패널";
  d.schema_json = R"({"type":"object","title":"시험","x-readonly":true,"x-panel":true,"x-group":"test",
                      "additionalProperties":false,"properties":{}})";
  d.fn = [](void*, const char*, PrismCommandCtx*) -> int32_t {
    ++calls;
    return 0;
  };
  CHECK_EQ(f.kernel.commands().add(d, "test"), 0);
  f.frame();
  const auto* p = f.ui->panel("cmd:test.panel");
  CHECK(p != nullptr);
  if (p) CHECK_EQ(p->title, std::string("시험"));
  CHECK(f.ui->move_panel("cmd:test.panel", "right"));
  for (int i = 0; i < 3; ++i) f.frame();
  CHECK_EQ(calls, 1);
  f.ui->move_panel("cmd:template.hello", "float");
  for (int i = 0; i < 3; ++i) f.frame();
  CHECK_EQ(f.ui->panel_region("cmd:template.hello"), std::string("float"));
  // ? 단추: 그 플러그인 도움말
  f.ui->open_panel_help("cmd:test.panel");
  CHECK_EQ(f.ui->panel_region("help"), std::string("bottom"));
  // 명령이 사라지면 패널도 사라진다
  f.kernel.commands().remove_plugin("test");
  f.frame();
  CHECK(f.ui->panel("cmd:test.panel") == nullptr);
  f.frame();
}

TEST_CASE("아웃라이너: 찾기, 접기, 셀로 묶기") {
  Fixture f;
  const NodeId g = f.make(R"({"name":"거리"})");
  const NodeId a = f.make((R"({"name":"가로등","parent":)" + std::to_string(g) + "}").c_str());
  const NodeId b = f.make((R"({"name":"벤치","parent":)" + std::to_string(g) + "}").c_str());
  const NodeId far = f.make(R"({"name":"먼 집","position":[700,0,0]})");
  f.frame();
  auto rows = f.ui->outliner_rows();
  CHECK(contains(rows, a) && contains(rows, b) && contains(rows, far));

  f.ui->set_outliner_open(g, false);
  rows = f.ui->outliner_rows();
  CHECK(contains(rows, g) && !contains(rows, a));
  // 찾으면 닫힌 것도 펼쳐서 맞는 것과 그 조상만
  f.ui->set_outliner_query("벤치");
  rows = f.ui->outliner_rows();
  CHECK(contains(rows, g) && contains(rows, b) && !contains(rows, a) && !contains(rows, far));
  f.frame();
  f.ui->set_outliner_query("");
  f.ui->set_outliner_open(g, true);
  CHECK(contains(f.ui->outliner_rows(), a));

  // 셀로 묶기: 셀 머리 줄(0)이 들어간다. 먼 집은 다른 셀
  f.ui->set_outliner_by_cell(true);
  rows = f.ui->outliner_rows();
  int headers = 0;
  for (NodeId r : rows) headers += r == 0 ? 1 : 0;
  CHECK_EQ(headers, 2);
  f.frame();
  f.ui->set_outliner_by_cell(false);
  f.frame();
}

TEST_CASE("아웃라이너: F2 이름 바꾸기, 끌어 놓으면 월드 자리는 그대로") {
  Fixture f;
  const NodeId p = f.make(R"({"name":"부모","position":[10,0,0]})");
  const NodeId c = f.make(R"({"name":"자식","position":[3,0,0]})");
  f.run("selection.set", (R"({"ids":[)" + std::to_string(c) + "]}").c_str());
  f.frame();
  f.key(ImGuiKey_F2);
  CHECK_EQ(f.ui->renaming(), c);
  f.frame();
  CHECK(f.ui->finish_rename("새 이름"));
  CHECK_EQ(f.ed.scene().get(c)->name, std::string("새 이름"));
  CHECK_EQ(f.ui->renaming(), NodeId(0));
  f.ui->start_rename(c);
  CHECK(!f.ui->finish_rename(""));  // 빈 글이면 그만둔다
  f.frame();  // 이름 칸이 닫힌다 (그 칸이 잡고 있던 Ctrl+Z를 놓는다)
  CHECK_EQ(f.ed.scene().get(c)->name, std::string("새 이름"));

  CHECK(f.ui->drop_nodes({c}, p));
  CHECK_EQ(f.ed.scene().get(c)->parent, p);
  const auto w = prism::editor::node_world(f.ed.scene(), c).t;
  CHECK(std::fabs(w.x - 3.0) < 1e-6);
  CHECK(!f.ui->drop_nodes({p}, c));  // 자기 아래로는 못 옮긴다
  CHECK(f.ui->drop_nodes({c}, 0));   // 맨 위로
  CHECK_EQ(f.ed.scene().get(c)->parent, NodeId(0));
  f.key(ImGuiKey_Z, true);
  CHECK_EQ(f.ed.scene().get(c)->parent, p);
  f.frame();
}

TEST_CASE("복구: 지난 작업이 있으면 묻고, 나중에·버리기·복구를 고른다") {
  const fs::path dir = temp_dir("recover");
  {
    Fixture f;
    f.ed.use_data_dir(dir.generic_string());
    f.make(R"({"name":"남길 것"})");
    f.run("file.autosave");
  }
  {
    Fixture f;
    f.frame();
    CHECK(!f.ui->recovery_prompt());  // 폴더가 아직 없다 (웹은 IndexedDB를 읽는 중)
    f.ed.use_data_dir(dir.generic_string());
    f.ui->storage_ready();
    f.frame();
    CHECK(f.ui->recovery_prompt());
    f.ui->answer_recovery(2);  // 나중에
    f.frame();
    CHECK(!f.ui->recovery_prompt());
    CHECK(f.ed.recovery_available());
    f.ui->storage_ready();
    f.frame();
    CHECK(f.ui->recovery_prompt());
    f.ui->answer_recovery(0);  // 복구
    f.frame();
    CHECK(!f.ed.recovery_available());
    CHECK(f.ed.active_scene().find("(복구)") != std::string::npos);
    CHECK_EQ(f.ed.scene().size(), size_t(1));
  }
  fs::remove_all(dir);
}

TEST_CASE("아웃라이너: 노드 십만 개도 보이는 줄만 그려 끊기지 않는다") {
  Fixture f;
  auto& sc = f.ed.scene();
  for (int g = 0; g < 100; ++g) {
    const NodeId grp = sc.create("묶음 " + std::to_string(g));
    for (int i = 0; i < 1000; ++i) sc.create("노드", grp);
  }
  CHECK_EQ(sc.size(), size_t(100100));
  const auto t0 = std::chrono::steady_clock::now();
  CHECK_EQ(f.ui->outliner_rows().size(), size_t(100100));
  const auto t1 = std::chrono::steady_clock::now();
  f.frame();
  const auto t2 = std::chrono::steady_clock::now();
  for (int i = 0; i < 20; ++i) f.frame();
  const auto t3 = std::chrono::steady_clock::now();
  const double build = std::chrono::duration<double>(t1 - t0).count();
  const double per_frame = std::chrono::duration<double>(t3 - t2).count() / 20.0;
  std::printf("  줄 만들기 %.3fs, 첫 프레임 %.3fs, 프레임당 %.4fs\n", build,
              std::chrono::duration<double>(t2 - t1).count(), per_frame);
  CHECK(build < 5.0);
  // 씬이 그대로면 줄을 다시 만들지 않는다: 디버그·ASan에서도 넉넉히 한 프레임 0.1초 아래
  CHECK(per_frame < 0.1);
}

TEST_CASE("도시 편집 패널: 도시 배치에 있고, 요약·검사를 보여 주며 도시가 바뀌면 다시 읽는다") {
  Fixture f;
  CHECK(has(f.ui->panel_ids(), "city"));
  CHECK(f.ui->load_layout("도시"));
  f.frame();
  CHECK_EQ(f.ui->panel_region("city"), std::string("right"));
  f.ui->focus_panel("city");
  for (int i = 0; i < 3; ++i) f.frame();
  // 빈 땅에 도로를 놓아도 패널은 그대로 그려진다
  f.run("city.new", R"({"from":"empty","size":300})");
  f.run("city.road.add", R"({"pts":[[-50,0],[50,0]],"profile":"4lane"})");
  for (int i = 0; i < 3; ++i) f.frame();
  CHECK(f.run("city.info")["roads"].as_num() == 1);
  // 틀린 원본도 패널이 오류를 보여 줄 뿐 멈추지 않는다
  Json bad = f.run("city.get")["city"];
  Json road = bad["roads"][0];
  Json pts = road["pts"];
  pts.arr()[1] = Json::parse("[0, 99999]");
  road.set("pts", pts);
  Json roads = Json::array();
  roads.push(road);
  bad.set("roads", roads);
  Json put = Json::object();
  put.set("scene", f.ed.active_scene());
  put.set("city", bad);
  std::string error;
  f.ed.run("city.put", put, "editor", &error);
  CHECK(error.empty());
  for (int i = 0; i < 3; ++i) f.frame();
  CHECK(!f.run("city.info").flag("ok", true));
  f.run("edit.undo");
}

TEST_CASE("광원 패널 하늘 판 (184): 해를 끌면 높이·방위가 바뀌고 되돌리기 한 번에 돌아온다") {
  prism::test::UiFixture f;
  f.ui->show_panel("light", true);
  f.frame();
  f.frame();
  const ImVec2 c = f.ui->sun_dial_center();
  const float r = f.ui->sun_dial_radius();
  CHECK(r > 0);
  if (r <= 0) return;
  ImGuiIO& io = ImGui::GetIO();
  // 오른쪽(+x, 방위 90도)으로 반지름의 3/4: 지평선 아래 45도 (밤)
  io.AddMousePosEvent(c.x + r * 0.3f, c.y);
  f.frame();
  io.AddMouseButtonEvent(0, true);
  f.frame();
  io.AddMousePosEvent(c.x + r * 0.75f, c.y);
  f.frame();
  f.frame();
  io.AddMouseButtonEvent(0, false);
  f.frame();
  Json s = f.run("render.settings");
  CHECK(std::abs(s["settings"].num("sun_elevation", 0) - (-45)) < 0.6);
  CHECK(std::abs(s["settings"].num("sun_azimuth", 0) - 90) < 0.6);
  CHECK(f.run("render.info")["sky"].str("direct") == "moon");
  f.run("edit.undo");
  s = f.run("render.settings");
  CHECK(std::abs(s["settings"].num("sun_elevation", 0) - 53) < 1e-9);
  CHECK(std::abs(s["settings"].num("sun_azimuth", 0) - 59) < 1e-9);
}

TEST_CASE("애니메이션 패널 (327–329·488): 애니메이션 배치에 있고, 재생하면 시각이 가고, 클립을 끌어 트랙에 놓으면 붙는다") {
  prism::test::UiFixture f;
  CHECK(f.ui->panel("anim") != nullptr);
  bool listed = false;
  for (const auto& n : f.ui->layout_names()) listed = listed || n == "애니메이션";
  CHECK(listed);
  CHECK(f.ui->load_layout("애니메이션"));
  CHECK(f.ui->panel_region("anim") == "bottom");
  const NodeId body = f.make(R"({"name":"몸","shape":"empty"})");
  f.make((R"({"name":"팔","shape":"empty","parent":)" + std::to_string(body) + "}").c_str());
  f.frame();
  CHECK(f.ui->anim_root() == 0);
  f.run("anim.setup", ("{\"id\":" + std::to_string(body) + ",\"length\":1}").c_str());
  f.run("selection.set", ("{\"ids\":[" + std::to_string(body) + "]}").c_str());
  f.run("anim.clip.add", R"({"name":"걷기","length":1.5})");
  f.frame();
  CHECK(f.ui->anim_root() == body);
  // 재생: 시각이 가고, 멈추면 선다
  f.ui->set_anim_playing(true);
  for (int i = 0; i < 12; ++i) f.frame();
  const double t1 = f.run("anim.info")["time"].as_num();
  CHECK(t1 > 0.1);
  f.ui->set_anim_playing(false);
  f.frame();
  CHECK(std::abs(f.run("anim.info")["time"].as_num() - t1) < 1e-9);
  // 타임라인 보기에서 왼쪽 클립 둘을 끌어 첫 트랙에 놓는다: 둘째는 첫째 끝에 붙는다
  f.run("anim.set", R"({"view":"timeline"})");
  f.frame();
  f.frame();
  ImGuiIO& io = ImGui::GetIO();
  auto drop = [&](int clip, double t) {
    const auto from = f.ui->anim_clip_screen(clip);
    const auto to = f.ui->anim_track_screen(0, t);
    CHECK(from.has_value());
    CHECK(to.has_value());
    if (!from || !to) return;
    io.AddMousePosEvent(from->x, from->y);
    f.frame();
    io.AddMouseButtonEvent(0, true);
    f.frame();
    for (int i = 1; i <= 6; ++i) {
      io.AddMousePosEvent(from->x + (to->x - from->x) * float(i) / 6.0f, from->y + (to->y - from->y) * float(i) / 6.0f);
      f.frame();
    }
    io.AddMouseButtonEvent(0, false);
    f.frame();
    f.frame();
  };
  drop(0, 0.05);  // 0초 가까이: 0에 붙는다
  drop(1, 1.05);  // 첫 클립 끝(1초) 가까이: 자석으로 붙는다
  const Json info = f.run("anim.info");
  CHECK_EQ(info["tracks"].size(), size_t(1));
  if (info["tracks"].size() == 1) {
    const Json& its = info["tracks"][0]["items"];
    CHECK_EQ(its.size(), size_t(2));
    if (its.size() == 2) {
      CHECK(std::abs(its[1]["start"].as_num() - its[0]["end"].as_num()) < 1e-6);
      CHECK(its[1].str("name") == "걷기");
    }
  }
  // 영어 화면에서도 그려진다
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
  CHECK(std::string(f.ui->tr("애니메이션")) == "Animation");
}

TEST_CASE("소리 패널 (343·344): 보기 메뉴에 있고, 소리를 놓고 재생하는 동안 그려지며, 영어로도 나온다") {
  prism::test::UiFixture f;
  CHECK(f.ui->panel("audio") != nullptr);
  f.ui->show_panel("audio", true);
  f.frame();
  const NodeId s = NodeId(f.run("scene.create", R"({"shape":"sound","position":[2,1,0]})")["id"].as_num());
  CHECK(s != 0);
  f.run("selection.set", ("{\"ids\":[" + std::to_string(s) + "]}").c_str());
  f.run("audio.play", ("{\"ids\":[" + std::to_string(s) + "]}").c_str());
  for (int i = 0; i < 4; ++i) f.frame();
  CHECK(f.ed.audio().playing(s));
  const Json info = f.run("audio.info");
  CHECK_EQ(info["sources"].size(), size_t(1));
  f.run("audio.stop", R"({"all":true})");
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
  CHECK(std::string(f.ui->tr("소리 놓기")) == "Place sound");
  CHECK(std::string(f.ui->tr("소리")) == "Sound");
}

TEST_CASE("길 찾기·군중 패널 (300–303): 보기 메뉴에 있고, 범위를 만들고 돌려 보는 동안 그려지며, 영어로도 나온다") {
  prism::test::UiFixture f;
  CHECK(f.ui->panel("nav") != nullptr);
  f.ui->show_panel("nav", true);
  f.run("city.new", R"({"from":"empty","size":200})");
  f.run("city.road.add", R"({"pts":[[-90,0],[90,0]],"profile":"2lane"})");
  f.frame();
  f.run("nav.set", R"({"center":[0,0],"size":64})");
  f.run("settings.set", R"({"show_nav":true,"show_lanes":true})");
  f.run("nav.sim.start", R"({"people":5,"cars":2})");
  for (int i = 0; i < 4; ++i) f.frame();
  CHECK(f.run("nav.info")["sim"].flag("running", false));
  CHECK(f.run("nav.info")["lanes"].num("edges", 0) > 0);
  f.run("nav.sim.stop");
  f.run("settings.set", R"({"language":"en"})");
  f.frame();
  CHECK(std::string(f.ui->tr("걸을 수 있는 곳 보이기")) == "Show walkable area");
  CHECK(std::string(f.ui->tr("길 찾기·군중")) == "Navigation & crowds");
}
