// 3D 뷰 조작 테스트: GPU 없이 ImGui 프레임에 마우스·키를 넣어 고르기, 기즈모, G/R/S, 표면 끌기, 책갈피,
// 거리 재기, 보기 명령이 에디터 명령(같은 기록)으로 이어지는지 본다. 숫자 칸 식도 여기서 본다.
#include <imgui.h>

#include <cmath>
#include <cstdio>
#include <string>

#include "check.hpp"
#include "prism/city/city_model.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/expr.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/lights.hpp"
#include "prism/kernel/kernel.hpp"
#include "prism/ui/editor_ui.hpp"
#include "prism/ui/viewport.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::eval_number_expr;
using prism::editor::Json;
using prism::editor::NodeId;
using prism::ui::EditorUi;
using prism::ui::ViewCamera;
using prism::ui::Viewport;

namespace {

bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }

struct Fixture {
  Kernel kernel;
  Editor ed{kernel};
  ViewCamera camera;
  ImGuiContext* ctx = nullptr;
  std::unique_ptr<EditorUi> ui;
  std::unique_ptr<Viewport> vp;
  Fixture() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    ctx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigMacOSXBehaviors = false;
    io.DisplaySize = {1280, 800};
    io.DeltaTime = 1.0f / 60.0f;
#if IMGUI_VERSION_NUM >= 19200
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
#else
    unsigned char* px = nullptr;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32(&px, &w, &h);
#endif
    ui = std::make_unique<EditorUi>(ed);
    vp = std::make_unique<Viewport>(ed, camera);
    ui->key_filter = [this](const std::string& k) { return vp->key_filter(k); };
    ui->busy = [this] { return vp->busy(); };
    ui->context_request = [this] { return vp->context_request(); };
    // 가까이서 -z 쪽을 내려다본다
    camera.yaw = 0;
    camera.pitch = 25;
    camera.distance = 12;
    camera.target = {0, 0, 0};
    // 아래 패널을 숨겨 3D 뷰를 넓게
    ui->show_panel("bottom", false);
    frame();
    frame();
  }
  ~Fixture() {
    vp.reset();
    ui.reset();
    ImGui::DestroyContext(ctx);
  }
  void frame() {
    ImGui::NewFrame();
    ui->draw();
    vp->update(ui->view(), ui->view_hovered(), 1280, 800);
    ImGui::Render();
#if IMGUI_VERSION_NUM >= 19200
    if (ImDrawData* d = ImGui::GetDrawData(); d && d->Textures)
      for (ImTextureData* t : *d->Textures) {
        if (t->Status == ImTextureStatus_WantDestroy) t->SetStatus(ImTextureStatus_Destroyed);
        else if (t->Status != ImTextureStatus_OK) {
          t->SetTexID(ImTextureID(1));
          t->SetStatus(ImTextureStatus_OK);
        }
      }
#endif
  }
  void move(float x, float y) {
    ImGui::GetIO().AddMousePosEvent(x, y);
    frame();
  }
  void button(int b, bool down) {
    ImGui::GetIO().AddMouseButtonEvent(b, down);
    frame();
  }
  // 두 번 누르기 사이를 더블클릭 시간보다 길게 띄운다
  void idle(int n = 30) {
    for (int i = 0; i < n; ++i) frame();
  }
  void click(float x, float y) {
    move(x, y);
    button(0, true);
    button(0, false);
  }
  void drag(float x0, float y0, float x1, float y1, int steps = 6) {
    move(x0, y0);
    button(0, true);
    for (int i = 1; i <= steps; ++i) move(x0 + (x1 - x0) * float(i) / float(steps), y0 + (y1 - y0) * float(i) / float(steps));
    button(0, false);
  }
  void mods(bool ctrl, bool shift, bool alt = false) {
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, ctrl);
    io.AddKeyEvent(ImGuiMod_Shift, shift);
    io.AddKeyEvent(ImGuiMod_Alt, alt);
  }
  void key(ImGuiKey k, bool ctrl = false, bool shift = false) {
    ImGuiIO& io = ImGui::GetIO();
    mods(ctrl, shift);
    io.AddKeyEvent(k, true);
    frame();
    io.AddKeyEvent(k, false);
    mods(false, false);
    frame();
  }
  Json run(const char* name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    if (!error.empty()) std::printf("  %s: %s\n", name, error.c_str());
    return r;
  }
  NodeId box(double x, double y, double z) {
    const NodeId id = NodeId(run("scene.create", R"({"name":"상자","shape":"box"})")["id"].as_num());
    run("transform.set", "{\"items\":[{\"id\":" + std::to_string(id) + ",\"position\":[" + std::to_string(x) + "," +
                             std::to_string(y) + "," + std::to_string(z) + "]}]}");
    return id;
  }
  DVec3 pos(NodeId id) { return prism::editor::node_trs(*ed.scene().get(id)).position; }
  DVec3 rot(NodeId id) { return prism::editor::node_trs(*ed.scene().get(id)).rotation; }
  // 노드 가운데의 화면 점
  ImVec2 screen(DVec3 p) {
    float x = 0, y = 0;
    CHECK(camera.project(p, vp->view(), &x, &y));
    return {x, y};
  }
  ImVec2 center_of(NodeId id) { return screen(prism::editor::node_world_bounds(ed.scene(), id).center()); }
  void select(NodeId id) { run("selection.set", "{\"ids\":[" + std::to_string(id) + "]}"); }
};

}  // namespace

TEST_CASE("3D 뷰 오른쪽 클릭: 마우스 아래 노드를 고르고, HTML 에디터에서는 메뉴를 열 차례만 알린다") {
  Fixture f;
  const NodeId a = f.box(0, 0, 0);
  const NodeId b = f.box(3, 0, 0);
  f.select(b);
  f.ui->host_mode = true;
  f.vp->html_chrome = true;
  f.idle(3);
  const auto menu = [&] { return f.run("view.state").num("menu", -1); };
  const auto right = [&](ImVec2 p, float dx = 0) {
    f.move(p.x, p.y);
    f.button(1, true);
    if (dx != 0) f.move(p.x + dx, p.y);
    f.button(1, false);
    f.frame();
  };
  CHECK_EQ(menu(), 0.0);
  right(f.center_of(a));
  CHECK_EQ(menu(), 1.0);
  CHECK(f.ed.selection() == std::vector<NodeId>{a});
  CHECK(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId));  // 메뉴는 HTML이 그린다
  // 고른 것 여럿 가운데 하나를 누르면 고른 것을 그대로 둔다
  f.run("selection.set", ("{\"ids\":[" + std::to_string(a) + "," + std::to_string(b) + "]}").c_str());
  right(f.center_of(b));
  CHECK_EQ(menu(), 2.0);
  CHECK_EQ(f.ed.selection().size(), size_t(2));
  // 끌어서 둘러본 것과 Shift+오른쪽 클릭(3D 커서)은 메뉴가 아니다
  right(f.center_of(a), 60);
  f.mods(false, true);
  right(f.center_of(a));
  f.mods(false, false);
  CHECK_EQ(menu(), 2.0);
}

TEST_CASE("숫자 칸 식: 절대·상대·지금 값") {
  CHECK(near(*eval_number_expr("12.5", 3), 12.5));
  CHECK(near(*eval_number_expr("2*(3+4)", 0), 14));
  CHECK(near(*eval_number_expr("x*2", 3), 6));
  CHECK(near(*eval_number_expr("=5", 3), 5));
  CHECK(near(*eval_number_expr("+5", 3), 8));
  CHECK(near(*eval_number_expr("+=5", 3), 8));
  CHECK(near(*eval_number_expr("-=1", 3), 2));
  CHECK(near(*eval_number_expr("*2", 3), 6));
  CHECK(near(*eval_number_expr("/4", 2), 0.5));
  CHECK(near(*eval_number_expr("-5", 3), -5));
  CHECK(near(*eval_number_expr("pi/2", 0), 3.14159265358979 / 2, 1e-9));
  CHECK(near(*eval_number_expr("1,5", 0), 1.5));
  CHECK(near(*eval_number_expr("1e2", 0), 100));
  CHECK(!eval_number_expr("", 0));
  CHECK(!eval_number_expr("2+", 0));
  CHECK(!eval_number_expr("abc", 0));
  CHECK(!eval_number_expr("1/0", 0));
}

TEST_CASE("3D 뷰: 클릭 고르기, Shift 더하기, Ctrl 빼기, 빈 곳 클릭 해제") {
  Fixture f;
  const NodeId a = f.box(-1.5, 0.5, 0);
  const NodeId b = f.box(1.5, 0.5, 0);
  f.run("selection.clear");
  f.frame();
  const ImVec2 pa = f.center_of(a), pb = f.center_of(b);
  f.click(pa.x, pa.y);
  CHECK_EQ(f.ed.selection().size(), size_t(1));
  CHECK_EQ(f.ed.selection().back(), a);
  CHECK_EQ(f.vp->hovered(), a);
  f.mods(false, true);
  f.click(pb.x, pb.y);
  f.mods(false, false);
  CHECK_EQ(f.ed.selection().size(), size_t(2));
  CHECK_EQ(f.ed.selection().back(), b);
  f.mods(true, false);
  f.click(pa.x, pa.y);
  f.mods(false, false);
  CHECK_EQ(f.ed.selection().size(), size_t(1));
  CHECK_EQ(f.ed.selection().back(), b);
  // 하늘 클릭
  const auto v = f.vp->view();
  f.click(v.x + v.w * 0.5f, v.y + v.h * 0.25f);
  CHECK(f.ed.selection().empty());
}

TEST_CASE("3D 뷰: 사각형 고르기와 고르기 필터") {
  Fixture f;
  const NodeId a = f.box(-1.5, 0.5, 0);
  const NodeId b = f.box(1.5, 0.5, 0);
  f.run("scene.create", R"({"name":"빛","shape":"light","position":[0,0.5,0]})");
  f.run("selection.clear");
  f.frame();
  const ImVec2 pa = f.center_of(a), pb = f.center_of(b);
  f.drag(pa.x - 60, pa.y - 60, pb.x + 60, pb.y + 60);
  CHECK_EQ(f.ed.selection().size(), size_t(3));
  f.run("selection.clear");
  f.run("settings.set", R"({"pick_filter":"mesh"})");
  f.drag(pa.x - 60, pa.y - 60, pb.x + 60, pb.y + 60);
  CHECK_EQ(f.ed.selection().size(), size_t(2));
  // 필터에 안 맞는 것은 클릭해도 안 골라진다
  f.run("settings.set", R"({"pick_filter":"light"})");
  f.run("selection.clear");
  f.click(pa.x, pa.y);
  CHECK(f.ed.selection().empty());
}

TEST_CASE("3D 뷰: 그룹 고르기는 맨 위 노드를, 더블클릭하면 그 안의 것을 고른다") {
  Fixture f;
  const NodeId parent = NodeId(f.run("scene.create", R"({"name":"묶음","shape":"empty"})")["id"].as_num());
  const NodeId child = f.box(4, 0.5, -4);
  f.run("scene.reparent", "{\"ids\":[" + std::to_string(child) + "],\"parent\":" + std::to_string(parent) + "}");
  f.run("settings.set", R"({"select_mode":"object"})");
  f.run("selection.clear");
  f.frame();
  const ImVec2 p = f.center_of(child);
  f.click(p.x, p.y);
  CHECK_EQ(f.ed.selection().back(), child);
  f.run("settings.set", R"({"select_mode":"group"})");  // 기본값
  f.run("selection.clear");  // 고른 것 가운데는 기즈모 손잡이라 클릭이 고르기가 아니다
  f.idle();
  f.click(p.x, p.y);
  CHECK_EQ(f.ed.selection().back(), parent);
  // 더블클릭: 그룹 안으로 들어가 자식을 고른다
  f.click(p.x, p.y);
  CHECK_EQ(f.vp->entered_group(), parent);
  CHECK_EQ(f.ed.selection().back(), child);
  // 빈 곳을 누르면 그룹 밖으로
  f.click(f.vp->view().x + 5, f.vp->view().y + f.vp->view().h - 5);
  CHECK_EQ(f.vp->entered_group(), NodeId(0));
}

TEST_CASE("3D 뷰: 숨긴 것은 안 보이고 안 골라지며, 잠긴 것은 끌어도 안 움직인다") {
  Fixture f;
  const NodeId a = f.box(0, 0.5, 0);
  f.run("selection.clear");
  f.frame();
  const ImVec2 p = f.center_of(a);
  f.run("node.hide", "{\"ids\":[" + std::to_string(a) + "],\"hidden\":true}");
  CHECK(!f.vp->node_visible(a));
  f.click(p.x, p.y);
  CHECK(f.ed.selection().empty());
  f.run("node.hide", "{\"ids\":[" + std::to_string(a) + "],\"hidden\":false}");
  f.run("node.pickable", "{\"ids\":[" + std::to_string(a) + "],\"pickable\":false}");
  CHECK(f.vp->node_visible(a));
  f.click(p.x, p.y);
  CHECK(f.ed.selection().empty());
  f.run("node.pickable", "{\"ids\":[" + std::to_string(a) + "],\"pickable\":true}");
  f.run("node.lock", "{\"ids\":[" + std::to_string(a) + "],\"locked\":true}");
  f.click(p.x, p.y);
  CHECK_EQ(f.ed.selection().size(), size_t(1));  // 잠겨도 골라진다
  f.run("selection.clear");
  const DVec3 before = f.pos(a);
  f.drag(p.x, p.y, p.x + 80, p.y);
  const DVec3 after = f.pos(a);
  CHECK(near(after.x, before.x) && near(after.y, before.y) && near(after.z, before.z));
  f.select(a);
  f.key(ImGuiKey_G);
  CHECK(f.vp->modal() == Viewport::Modal::None);
}

TEST_CASE("3D 뷰: 이동 기즈모의 X 화살표를 끌면 X만 바뀌고 되돌리기 하나") {
  Fixture f;
  const NodeId a = f.box(0, 0.5, 0);
  f.select(a);
  f.frame();
  const size_t history = f.run("edit.history")["entries"].size();
  // X 화살표 위의 점 (가운데에서 화면 쪽 X 방향으로 60픽셀)
  const ImVec2 c = f.screen({0, 0.5, 0});
  const ImVec2 e = f.screen({1, 0.5, 0});
  const float dx = e.x - c.x, dy = e.y - c.y, len = std::sqrt(dx * dx + dy * dy);
  const ImVec2 grip{c.x + dx / len * 60.0f, c.y + dy / len * 60.0f};
  f.drag(grip.x, grip.y, grip.x + 80, grip.y);
  const DVec3 p = f.pos(a);
  CHECK(p.x > 0.5);
  CHECK(near(p.y, 0.5));
  CHECK(near(p.z, 0));
  CHECK_EQ(f.run("edit.history")["entries"].size(), history + 1);
  f.run("edit.undo");
  CHECK(near(f.pos(a).x, 0));
}

TEST_CASE("3D 뷰: G·X·숫자·Enter로 옮기고, Esc로 취소한다") {
  Fixture f;
  const NodeId a = f.box(0, 0.5, 0);
  f.select(a);
  const auto v = f.vp->view();
  f.move(v.x + v.w * 0.5f, v.y + v.h * 0.7f);
  f.key(ImGuiKey_G);
  CHECK(f.vp->modal() == Viewport::Modal::Grab);
  f.key(ImGuiKey_X);
  f.key(ImGuiKey_2);
  f.key(ImGuiKey_Enter);
  CHECK(f.vp->modal() == Viewport::Modal::None);
  CHECK(near(f.pos(a).x, 2));
  CHECK(near(f.pos(a).y, 0.5));
  // 마우스로 옮기다 Esc
  f.key(ImGuiKey_G);
  f.move(v.x + v.w * 0.6f, v.y + v.h * 0.6f);
  CHECK(!near(f.pos(a).x, 2) || !near(f.pos(a).y, 0.5) || !near(f.pos(a).z, 0));
  f.key(ImGuiKey_Escape);
  CHECK(near(f.pos(a).x, 2));
  CHECK(near(f.pos(a).y, 0.5));
  CHECK(near(f.pos(a).z, 0));
  CHECK(!f.ed.selection().empty());  // Esc가 고른 것을 풀지 않았다
  // R·Z·90
  f.key(ImGuiKey_R);
  f.key(ImGuiKey_Z);
  f.key(ImGuiKey_9);
  f.key(ImGuiKey_0);
  f.key(ImGuiKey_Enter);
  CHECK(near(f.rot(a).z, 90, 1e-6));
  // S·2 (모든 축)
  f.key(ImGuiKey_S);
  f.key(ImGuiKey_2);
  f.key(ImGuiKey_Enter);
  const auto t = prism::editor::node_trs(*f.ed.scene().get(a));
  CHECK(near(t.scale.x, 2) && near(t.scale.y, 2) && near(t.scale.z, 2));
  // 되돌리기 하나에 한 번씩
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(near(f.rot(a).z, 0));
}

TEST_CASE("3D 뷰: 끌어 옮기면 바닥 위로 미끄러진다") {
  Fixture f;
  const NodeId a = f.box(0, 0.5, 0);
  f.run("selection.clear");
  f.frame();
  const ImVec2 p = f.center_of(a);
  f.drag(p.x, p.y, p.x + 90, p.y + 10);
  CHECK_EQ(f.ed.selection().back(), a);
  const DVec3 q = f.pos(a);
  CHECK(q.x > 0.5);
  CHECK(near(q.y, 0.5, 1e-6));  // 바닥(y=0)에 밑면이 닿아 있다
  // 다른 상자 위로 끌면 그 위에 올라선다
  const NodeId b = f.box(-3, 1, 0);
  f.run("transform.set", "{\"items\":[{\"id\":" + std::to_string(b) + ",\"scale\":[2,2,2]}]}");
  f.run("selection.clear");
  f.frame();
  const ImVec2 from = f.center_of(a);
  const ImVec2 to = f.screen({-3, 2, 0});
  f.drag(from.x, from.y, to.x, to.y, 10);
  CHECK(near(f.pos(a).y, 2.5, 1e-3));
}

TEST_CASE("3D 뷰: 책갈피, 고른 것 보기, 좌표로 가기, 평면도, 선택만 보기") {
  Fixture f;
  const NodeId a = f.box(30, 0.5, -20);
  const auto v = f.vp->view();
  f.move(v.x + v.w * 0.5f, v.y + v.h * 0.6f);
  f.key(ImGuiKey_1, true);  // Ctrl+1 남기기
  f.camera.yaw = 123;
  f.camera.distance = 99;
  f.key(ImGuiKey_1);  // 1 가기
  CHECK(near(f.camera.yaw, 0));
  CHECK(near(f.camera.distance, 12));
  CHECK(f.ed.settings()["view_bookmarks"]["1"].is_obj());
  f.select(a);
  f.run("view.frame");
  CHECK(near(f.camera.target.x, 30, 0.01));
  CHECK(near(f.camera.target.z, -20, 0.01));
  f.run("view.goto", R"({"cell":[2,-1]})");
  CHECK(near(f.camera.target.x, 2 * 256 + 128));
  CHECK(near(f.camera.target.z, -256 + 128));
  f.run("view.top", R"({"on":true})");
  CHECK(f.camera.ortho);
  f.key(ImGuiKey_T);
  CHECK(!f.camera.ortho);
  const NodeId b = f.box(0, 0.5, 0);
  f.select(a);
  f.run("view.isolate");
  CHECK(f.vp->node_visible(a));
  CHECK(!f.vp->node_visible(b));
  CHECK(!f.vp->city_visible());
  f.run("view.isolate");
  CHECK(f.vp->node_visible(b));
}

TEST_CASE("3D 뷰: 거리 재기와 3D 커서") {
  Fixture f;
  f.frame();
  f.key(ImGuiKey_M);
  CHECK(f.vp->tool() == Viewport::Tool::Measure);
  const ImVec2 p0 = f.screen({-2, 0, 0}), p1 = f.screen({2, 0, 0});
  f.click(p0.x, p0.y);
  f.click(p1.x, p1.y);
  CHECK(f.vp->measured().has_value());
  CHECK(near(*f.vp->measured(), 4, 0.05));
  f.key(ImGuiKey_Escape);
  CHECK(f.vp->tool() == Viewport::Tool::Select);
  // Shift+오른쪽 클릭: 3D 커서를 놓는다 (오른쪽 클릭 메뉴는 열지 않는다)
  const ImVec2 c = f.screen({1, 0, 1});
  f.move(c.x, c.y);
  f.mods(false, true);
  f.button(1, true);
  f.button(1, false);
  f.mods(false, false);
  CHECK(near(f.ed.cursor.x, 1, 0.05));
  CHECK(near(f.ed.cursor.z, 1, 0.05));
}

TEST_CASE("3D 뷰 요소 편집: Tab으로 켜고, 점을 골라 끌거나 G·Y·숫자로 옮기고, 면을 떼어 낸다") {
  Fixture f;
  const NodeId a = f.box(0, 0.5, 0);
  f.select(a);
  const auto v = f.vp->view();
  f.move(v.x + v.w * 0.5f, v.y + v.h * 0.5f);
  f.key(ImGuiKey_Tab);
  CHECK(f.vp->elem_mode() == Viewport::ElemMode::Vertex);
  CHECK(f.vp->elem_node() == a);
  // 위 앞쪽 오른쪽 꼭짓점 (0.5, 1, 0.5)을 클릭
  Json el = f.run("mesh.edit.elements", "{\"id\":" + std::to_string(a) + "}");
  int corner = -1;
  for (size_t i = 0; i < el["vertices"].size(); ++i)
    if (near(el["vertices"][i][0].as_num(), 0.5) && near(el["vertices"][i][1].as_num(), 1) && near(el["vertices"][i][2].as_num(), 0.5))
      corner = int(i);
  CHECK(corner >= 0);
  const ImVec2 p = f.screen({0.5, 1, 0.5});
  f.click(p.x, p.y);
  CHECK(f.vp->elem_selection().size() == 1 && *f.vp->elem_selection().begin() == uint32_t(corner));
  // 노드 선택은 그대로 (요소 편집 중 클릭은 노드를 고르지 않는다)
  CHECK(f.ed.selection().size() == 1 && f.ed.selection()[0] == a);
  // G, Y, 2, Enter → 그 점만 2 m 위로
  f.key(ImGuiKey_G);
  CHECK(f.vp->elem_grabbing());
  f.key(ImGuiKey_Y);
  f.key(ImGuiKey_2);
  f.key(ImGuiKey_Enter);
  CHECK(!f.vp->elem_grabbing());
  CHECK(near(prism::editor::node_world_bounds(f.ed.scene(), a).hi.y, 3, 1e-4));
  f.run("edit.undo");
  CHECK(near(prism::editor::node_world_bounds(f.ed.scene(), a).hi.y, 1, 1e-4));
  // 끌어 옮기기: 놓으면 한 번에 하나의 기록
  f.drag(p.x, p.y, p.x + 60, p.y - 40);
  CHECK(prism::editor::node_world_bounds(f.ed.scene(), a).hi.y > 1.01 || prism::editor::node_world_bounds(f.ed.scene(), a).hi.x > 0.51);
  f.run("edit.undo");
  CHECK(near(prism::editor::node_world_bounds(f.ed.scene(), a).hi.y, 1, 1e-4));
  // Delete는 요소 편집 중에 노드를 지우지 않는다
  f.key(ImGuiKey_Delete);
  CHECK(f.ed.scene().has(a));
  // 면 모드: 윗면 가운데를 클릭해 떼어 내기 (명령으로)
  f.key(ImGuiKey_3);
  CHECK(f.vp->elem_mode() == Viewport::ElemMode::Face);
  const ImVec2 top = f.screen({0.2, 1, 0.3});
  f.click(top.x, top.y);
  CHECK(f.vp->elem_selection().size() == 1);
  // Ctrl+A 모두, Esc 고른 것 비우기, Tab 끄기
  f.key(ImGuiKey_A, true);
  CHECK(f.vp->elem_selection().size() == 12);
  f.key(ImGuiKey_Escape);
  CHECK(f.vp->elem_selection().empty());
  f.key(ImGuiKey_Tab);
  CHECK(f.vp->elem_mode() == Viewport::ElemMode::Off);
  // 메시가 아니면 켜지지 않는다
  const NodeId l = NodeId(f.run("scene.create", R"({"shape":"light"})")["id"].as_num());
  f.select(l);
  std::string error;
  f.ed.run("view.elements", Json::parse(R"({"mode":"vertex"})"), "editor", &error);
  CHECK(!error.empty());
}

TEST_CASE("3D 뷰 요소 편집: 사람이 고른 점을 AI가 읽고, AI도 명령으로 고른다") {
  Fixture f;
  const NodeId a = f.box(0, 0.5, 0);
  f.select(a);
  CHECK(f.run("view.elements.selection").str("mode") == "off");
  std::string error;
  f.ed.run("view.elements.select", Json::parse(R"({"elements":[0]})"), "mcp", &error);
  CHECK(!error.empty());  // 요소 편집이 꺼져 있다
  f.run("view.elements", R"({"mode":"vertex"})");
  Json el = f.run("mesh.edit.elements", "{\"id\":" + std::to_string(a) + "}");
  int corner = -1;
  for (size_t i = 0; i < el["vertices"].size(); ++i)
    if (near(el["vertices"][i][0].as_num(), 0.5) && near(el["vertices"][i][1].as_num(), 1) && near(el["vertices"][i][2].as_num(), 0.5))
      corner = int(i);
  CHECK(corner >= 0);
  // 사람이 클릭해 고른 점을 읽는다
  const ImVec2 p = f.screen({0.5, 1, 0.5});
  f.click(p.x, p.y);
  Json s = f.run("view.elements.selection");
  CHECK(s.str("mode") == "vertex");
  CHECK(s.num("id", 0) == double(a));
  CHECK(s["elements"].size() == 1 && s["elements"][0].as_num() == double(corner));
  CHECK(near(s["center"][1].as_num(), 1));
  // AI가 고르고 더하고 빼면 3D 뷰의 선택이 바뀐다
  f.ed.run("view.elements.select", Json::parse(R"({"elements":[0,1]})"), "mcp", &error);
  CHECK(error.empty());
  CHECK(f.vp->elem_selection().size() == 2);
  f.ed.run("view.elements.select", Json::parse(R"({"elements":[1],"mode":"remove"})"), "mcp", &error);
  CHECK(f.vp->elem_selection().size() == 1);
  f.ed.run("view.elements.select", Json::parse(R"({"elements":[100000]})"), "mcp", &error);
  CHECK(!error.empty());
  CHECK(f.vp->elem_selection().size() == 1);
}

TEST_CASE("3D 뷰 도로 고치기: 도로를 고르고, 점을 끌어 옮기고, 점을 끼우고 빼고, 도로를 지운다") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":400})");
  f.run("city.road.add", R"({"pts":[[-60,0],[0,0],[60,0]]})");
  CHECK(f.run("city.info")["roads"].as_num() == 1);
  const std::string road = f.run("city.get")["city"]["roads"][0].str("id");
  f.camera.yaw = 0;
  f.camera.pitch = 70;
  f.camera.distance = 160;
  f.camera.target = {0, 0, 0};
  f.frame();
  f.run("view.city", R"({"tool":"road_edit"})");
  CHECK(f.vp->city_tool() == Viewport::CityTool::RoadEdit);
  // 가운데 점을 끌어 z 20으로
  const ImVec2 p = f.screen({0, 0, 0}), q = f.screen({0, 0, 20});
  f.move(p.x, p.y);
  f.idle();
  f.drag(p.x, p.y, q.x, q.y);
  f.idle();
  CHECK(f.vp->city_road() == road);
  CHECK(f.vp->city_road_point() == 1);
  Json pts = f.run("city.get")["city"]["roads"][0]["pts"];
  CHECK(std::abs(pts[1][1].as_num() - 20) < 1.5);
  f.run("edit.undo");
  CHECK(std::abs(f.run("city.get")["city"]["roads"][0]["pts"][1][1].as_num()) < 1e-6);
  // view.city가 고른 도로를 알려 준다 (도시 패널이 단면을 바꾼다)
  CHECK(f.run("view.city").str("road") == road);
  // I: 고른 점 뒤에 점 끼우기, Delete: 고른 점 빼기
  f.key(ImGuiKey_I);
  CHECK(f.run("city.get")["city"]["roads"][0]["pts"].size() == 4);
  f.key(ImGuiKey_Delete);
  CHECK(f.run("city.get")["city"]["roads"][0]["pts"].size() == 3);
  // 점이 아닌 도로 위를 누르면 도로만 고르고, Delete는 도로를 지운다
  const ImVec2 mid = f.screen({30, 0, 0});
  f.move(mid.x, mid.y);
  f.idle();
  f.click(mid.x, mid.y);
  f.idle();
  CHECK(f.vp->city_road() == road);
  CHECK(f.vp->city_road_point() == -1);
  // 패널·AI가 번호로 고른다: 맞는 도구가 켜지고, 없는 도로는 거절한다
  f.run("view.city", R"({"tool":"off"})");
  CHECK(f.run("view.city").str("road").empty());
  CHECK(f.run("view.city", ("{\"road\":\"" + road + "\"}").c_str()).str("road") == road);
  CHECK(f.vp->city_tool() == Viewport::CityTool::RoadEdit);
  f.run("view.city", R"({"road":"zz"})");
  CHECK(f.vp->city_road() == road);
  // Shift+누르기로 선 위에 점 끼우기
  const size_t n0 = f.run("city.get")["city"]["roads"][0]["pts"].size();
  ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true);
  f.click(mid.x, mid.y);
  ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
  f.idle();
  CHECK(f.run("city.get")["city"]["roads"][0]["pts"].size() == n0 + 1);
  // 끝점을 다른 도로 가까이 놓으면 그 도로 가운데 선에 붙는다
  f.run("city.road.add", R"({"pts":[[72,-40],[72,40]]})");
  const ImVec2 end = f.screen({60, 0, 0}), near_other = f.screen({69, 0, 1});
  f.move(end.x, end.y);
  f.idle();
  f.drag(end.x, end.y, near_other.x, near_other.y);
  f.idle();
  Json roads = f.run("city.get")["city"]["roads"];
  const Json& first = roads[0]["pts"];
  CHECK(std::abs(first[first.size() - 1][0].as_num() - 72) < 0.5);
  // 점이 아닌 곳을 눌러 도로만 고른 뒤 Delete는 도로를 지운다
  const ImVec2 left = f.screen({-30, 0, 0});
  f.click(left.x, left.y);
  f.idle();
  f.key(ImGuiKey_Delete);
  CHECK(f.run("city.info")["roads"].as_num() == 1);
}

TEST_CASE("3D 뷰 도시 도구: 점을 찍어 도로를 긋고, 칠하고, 필지로 나누고, 건물을 고르고 옮기고, 도로에 붙인다") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":400})");
  CHECK(f.run("city.info")["roads"].as_num() == 0);
  // 위에서 넓게 내려다본다
  f.camera.yaw = 0;
  f.camera.pitch = 70;
  f.camera.distance = 160;
  f.camera.target = {0, 0, 0};
  f.frame();
  f.run("view.city", R"({"tool":"road"})");
  CHECK(f.vp->city_tool() == Viewport::CityTool::Road);
  // 동서 도로: 두 점, Enter
  ImVec2 a = f.screen({-60, 0, 0}), b = f.screen({60, 0, 0});
  f.click(a.x, a.y);
  f.idle();
  f.click(b.x, b.y);
  f.idle();
  CHECK(f.vp->city_draft().size() == 2);
  f.key(ImGuiKey_Enter);
  CHECK(f.vp->city_draft().empty());
  CHECK(f.run("city.info")["roads"].as_num() == 1);
  f.run("edit.undo");
  CHECK(f.run("city.info")["roads"].as_num() == 0);
  f.run("edit.redo");
  CHECK(f.run("city.info")["roads"].as_num() == 1);
  // 남북 도로 (더블클릭으로 끝): 교차로가 생긴다
  a = f.screen({0, 0, -60});
  b = f.screen({0, 0, 60});
  f.click(a.x, a.y);
  f.idle();
  f.click(b.x, b.y);
  f.click(b.x, b.y);
  f.idle();
  CHECK(f.run("city.info")["roads"].as_num() == 2);
  CHECK(f.run("city.info")["junctions"].as_num() >= 1);
  // Backspace로 한 점 빼기, Esc 두 번이면 도구 끄기
  f.click(a.x, a.y);
  f.idle();
  CHECK(f.vp->city_draft().size() == 1);
  f.key(ImGuiKey_Backspace);
  CHECK(f.vp->city_draft().empty());
  // 도로 도구 중에는 노드를 고르지 않는다
  CHECK(f.ed.selection().empty());

  // 칠하기: 빈 땅을 끌면 새 공원 구역
  f.run("settings.set", R"({"city_paint_use":"park","city_paint_radius":8})");
  f.run("view.city", R"({"tool":"paint"})");
  const ImVec2 p0 = f.screen({25, 0, 25}), p1 = f.screen({40, 0, 35});
  f.drag(p0.x, p0.y, p1.x, p1.y);
  f.idle();
  const Json src = f.run("city.get")["city"];
  CHECK(src["zones"].size() == 1);
  CHECK(src["zones"][0].str("use") == "park");

  // 필지: 블록 안을 누르면 앞면을 따라 나눈다
  f.run("view.city", R"({"tool":"parcels"})");
  const ImVec2 pc = f.screen({-25, 0, -25});
  f.click(pc.x, pc.y);
  f.idle();
  CHECK(f.run("city.info")["parcels"].as_num() > 0);

  // 붙이기: 도로 가운데에서 조금 떨어진 곳을 누르면 3D 커서가 도로에 붙는다
  f.run("settings.set", R"({"city_snap_mode":"center"})");
  f.run("view.city", R"({"tool":"snap"})");
  const ImVec2 sp = f.screen({30, 0, 2.5});
  f.click(sp.x, sp.y);
  f.idle();
  CHECK(near(f.ed.cursor.z, 0, 0.3));
  CHECK(near(f.ed.cursor.x, 30, 1.0));

  // 건물: 예시 도시의 건물 하나를 눌러 고르고, 끌어 옮기고, R로 돌리고, Delete로 없앤다
  f.run("city.new", R"({"from":"sample"})");
  const auto* res = f.ed.city_model().result();
  CHECK(res != nullptr);
  std::string id;
  DVec3 c;
  for (const auto& bj : res->base.compiled["buildings"].arr()) {
    const auto hit = f.ed.city_model().building_at(bj.num("x", 0), bj.num("z", 0));
    if (hit && hit->id == bj.str("id") && hit->generated) {
      id = hit->id;
      c = {hit->x, 0, hit->z};
      break;
    }
  }
  CHECK(!id.empty());
  f.camera.target = c;
  f.camera.distance = 90;
  f.camera.pitch = 89;
  f.frame();
  const size_t edits0 = f.run("city.edits.list")["items"].size();
  f.run("view.city", R"({"tool":"building"})");
  const ImVec2 bc = f.screen(c);
  f.click(bc.x, bc.y);
  f.idle();
  CHECK(f.vp->city_building() == id);
  f.drag(bc.x, bc.y, bc.x + 40, bc.y);
  f.idle();
  Json edits = f.run("city.edits.list");
  CHECK(edits["items"].size() == edits0 + 1);
  bool fixed = false;
  for (const auto& e : edits["items"].arr()) fixed = fixed || (e.str("kind") == "fixed" && e.str("target") == id && e.flag("held", false));
  CHECK(fixed);
  const auto moved = f.ed.city_model().building(id);
  CHECK(moved && std::hypot(moved->x - c.x, moved->z - c.z) > 1.0);
  const double rot0 = moved ? moved->rot : 0;
  f.key(ImGuiKey_R);
  const auto turned = f.ed.city_model().building(id);
  CHECK(turned && !near(turned->rot, rot0, 1e-3));
  f.key(ImGuiKey_Delete);
  CHECK(f.vp->city_building().empty());
  edits = f.run("city.edits.list");
  bool removed = false;
  for (const auto& e : edits["items"].arr()) removed = removed || e.str("kind") == "noBuild";
  CHECK(removed);
  // Esc로 도구를 끄면 다시 노드를 고른다
  f.key(ImGuiKey_Escape);
  CHECK(f.vp->city_tool() == Viewport::CityTool::Off);
  CHECK(f.run("view.city").str("tool") == "off");
}

TEST_CASE("3D 뷰 지형 도구: 끌어 올리고, 길 모드로 점을 찍어 깎고 메운다") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":200})");
  f.camera.yaw = 0;
  f.camera.pitch = 80;
  f.camera.distance = 160;
  f.camera.target = {0, 0, 0};
  f.frame();
  auto height = [&](double x, double z) {
    return f.run("terrain.height", (R"({"x":)" + std::to_string(x) + R"(,"z":)" + std::to_string(z) + "}").c_str()).num("y", -1);
  };
  f.run("settings.set", R"({"terrain_mode":"raise","terrain_radius":20,"terrain_strength":20})");
  f.run("view.city", R"({"tool":"terrain"})");
  CHECK(f.vp->city_tool() == Viewport::CityTool::Terrain);
  // 한 획: 서쪽에서 동쪽으로 끈다
  const ImVec2 a = f.screen({-20, 0, 0}), b = f.screen({20, 0, 0});
  f.drag(a.x, a.y, b.x, b.y, 40);  // 세기는 1초에 20m, 0.7초쯤 끈다
  f.idle();
  CHECK(height(0, 0) > 3.5);
  CHECK(f.run("terrain.edits")["edits"].size() == 1);
  f.run("edit.undo");
  CHECK(near(height(0, 0), 0, 1e-6));
  f.run("edit.redo");
  // 길 모드: 두 점을 찍고 Enter. 길 높이는 양 끝 땅 높이(0)를 잇는다
  f.run("settings.set", R"({"terrain_mode":"path","terrain_width":6})");
  const ImVec2 p0 = f.screen({0, 0, -60}), p1 = f.screen({0, 0, 60});
  f.click(p0.x, p0.y);
  f.idle();
  f.click(p1.x, p1.y);
  f.idle();
  CHECK(f.vp->city_draft().size() == 2);
  f.key(ImGuiKey_Enter);
  CHECK(f.vp->city_draft().empty());
  CHECK(f.run("terrain.edits")["edits"].size() == 2);
  CHECK(std::fabs(height(0, 0)) < 0.2);  // 언덕을 가로질러 깎였다
  CHECK(height(10, 0) > 1.0);             // 길 밖은 남는다
  f.key(ImGuiKey_Escape);
  CHECK(f.vp->city_tool() == Viewport::CityTool::Off);
}

TEST_CASE("3D 뷰 지형 도구: 땅 층·풀나무·칠해 놓기를 끌어 칠하고 지우개로 걷는다") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":200})");
  f.camera.yaw = 0;
  f.camera.pitch = 80;
  f.camera.distance = 160;
  f.camera.target = {0, 0, 0};
  f.frame();
  f.run("view.city", R"({"tool":"terrain"})");
  const ImVec2 a = f.screen({-20, 0, 0}), b = f.screen({20, 0, 0});
  auto edits = [&] { return f.run("terrain.edits"); };
  // 땅 층
  f.run("settings.set", R"({"terrain_mode":"layer","terrain_layer":"rock","terrain_radius":10})");
  f.drag(a.x, a.y, b.x, b.y);
  f.idle();
  CHECK(edits()["edits"].size() == 1);
  CHECK(edits()["edits"][0].str("layer") == "rock");
  // 풀: 칠하면 심기고, 지우개로 같은 곳을 지나면 비워진다
  f.run("settings.set", R"({"terrain_mode":"foliage","terrain_foliage":"grass","terrain_density":60})");
  f.drag(a.x, a.y, b.x, b.y);
  f.idle();
  const double grass = edits().num("grass", 0);
  CHECK(grass > 200);
  f.run("settings.set", R"({"terrain_erase":true})");
  f.drag(a.x, a.y, b.x, b.y);
  f.idle();
  CHECK(edits().num("grass", 0) < grass * 0.2);
  // 칠해 놓기: 덤불을 놓고 지우개로 걷는다
  f.run("settings.set", R"({"terrain_mode":"place","terrain_erase":false,"place_source":"bush","place_density":8})");
  f.drag(a.x, a.y, b.x, b.y);
  f.idle();
  std::size_t painted = 0;
  for (const auto& [id, n] : f.ed.scene().nodes())
    if (n.components.has("painted")) ++painted;
  CHECK(painted > 10);
  f.run("settings.set", R"({"terrain_erase":true})");
  f.drag(a.x, a.y, b.x, b.y);
  f.idle();
  painted = 0;
  for (const auto& [id, n] : f.ed.scene().nodes())
    if (n.components.has("painted")) ++painted;
  CHECK(painted == 0);
  f.run("edit.undo");
  painted = 0;
  for (const auto& [id, n] : f.ed.scene().nodes())
    if (n.components.has("painted")) ++painted;
  CHECK(painted > 10);
}

TEST_CASE("3D 뷰 광원 손잡이: 범위 점·원뿔 점·방향 화살표를 끌면 값이 바뀌고, 한 번 되돌리면 돌아온다") {
  Fixture f;
  const NodeId a = NodeId(f.run("scene.create", R"({"shape":"light","position":[0,2,0],"components":{"light":{"type":"spot","range":3,"cone_deg":40}}})")["id"].as_num());
  f.select(a);
  f.frame();
  auto light = [&] { return f.ed.scene().get(a)->components["light"]; };
  // 점광원이 아니면 손잡이 셋, 점광원은 방향이 없다
  CHECK(f.vp->light_handle_screen(1).has_value());
  CHECK(f.vp->light_handle_screen(2).has_value());
  CHECK(f.vp->light_handle_screen(3).has_value());
  // 범위: 바깥으로 끌면 커진다
  {
    const ImVec2 h = *f.vp->light_handle_screen(1);
    const ImVec2 c = f.screen({0, 2, 0});
    f.drag(h.x, h.y, h.x + (h.x - c.x) * 0.8f, h.y + (h.y - c.y) * 0.8f);
    CHECK(light().num("range", 0) > 4.5);
    CHECK(f.ed.undo());
    CHECK(near(light().num("range", 0), 3));
  }
  f.idle();
  // 원뿔: 축에서 멀리 끌면 넓어진다
  {
    const ImVec2 h = *f.vp->light_handle_screen(2);
    const ImVec2 c = f.screen({0, 2, 0});
    const float dx = h.x - c.x;
    f.drag(h.x, h.y, h.x + (dx > 0 ? 60.0f : -60.0f), h.y);
    CHECK(light().num("cone_deg", 0) > 50);
    CHECK(f.ed.undo());
    CHECK(near(light().num("cone_deg", 0), 40));
  }
  f.idle();
  // 방향: 화살표 끝을 옆으로 끌면 옆을 비춘다
  {
    const ImVec2 h = *f.vp->light_handle_screen(3);
    f.drag(h.x, h.y, h.x + 120.0f, h.y - 40.0f);
    const auto l = prism::editor::node_light(f.ed.scene(), a);
    CHECK(l.has_value());
    CHECK(l->forward[0] > 0.3);  // 오른쪽(+X 쪽)으로 돌았다
    CHECK(f.ed.undo());
    const auto l2 = prism::editor::node_light(f.ed.scene(), a);
    CHECK(near(l2->forward[1], -1, 1e-6));
  }
  f.idle();
  // 오른쪽 클릭은 끌기 취소
  {
    const ImVec2 h = *f.vp->light_handle_screen(1);
    f.move(h.x, h.y);
    f.button(0, true);
    f.move(h.x + 80, h.y);
    f.move(h.x + 90, h.y);
    f.button(1, true);
    f.button(1, false);
    f.button(0, false);
    CHECK(near(light().num("range", 0), 3));
  }
  // 점광원: 방향 손잡이 없음
  f.run("scene.set", "{\"ids\":[" + std::to_string(a) + "],\"component\":\"light\",\"key\":\"type\",\"value\":\"point\"}");
  f.frame();
  CHECK(!f.vp->light_handle_screen(3).has_value());
  CHECK(!f.vp->light_handle_screen(2).has_value());
}

TEST_CASE("3D 뷰 충돌체 손잡이: 충돌체 보기를 켜면 상자 면 손잡이가 생기고, 끌면 크기가 바뀌고, 한 번 되돌리면 돌아온다") {
  Fixture f;
  const NodeId a = f.box(0, 0.5, 0);
  f.select(a);
  f.frame();
  // 충돌체 보기를 끄면 손잡이가 없다
  CHECK(!f.vp->collider_handle_screen(1).has_value());
  f.run("settings.set", R"({"show_colliders":true})");
  f.frame();
  for (int h = 1; h <= 6; ++h) CHECK(f.vp->collider_handle_screen(h).has_value());
  CHECK(!f.vp->collider_handle_screen(7).has_value());  // 상자에는 반지름 손잡이가 없다
  // +X 면을 바깥으로 끌면 X 크기가 커지고 반대 면은 그대로
  const ImVec2 h = *f.vp->collider_handle_screen(1);
  const ImVec2 c = f.screen({0, 0.5, 0});
  f.drag(h.x, h.y, h.x + (h.x - c.x) * 1.0f, h.y);
  const auto col = f.ed.scene().get(a)->components["collider"];
  CHECK(col.is_obj());
  const double sx = col["size"][0].as_num();
  CHECK(sx > 1.3);
  CHECK(near(col["center"][0].as_num() - sx / 2, -0.5, 0.06));
  CHECK(f.ed.undo());
  CHECK(!f.ed.scene().get(a)->components.has("collider"));
  f.idle();
  // 물리를 돌리는 중에는 손잡이가 없다
  f.run("play.start", R"({"mode":"none"})");
  f.frame();
  CHECK(!f.vp->collider_handle_screen(1).has_value());
  f.run("play.stop", R"({"keep":"none"})");
}

TEST_CASE("3D 뷰 월드 셀: 내린 셀의 노드는 고를 수 없고, 원점이 옮겨지면 알리고, 월드 패널이 그려진다") {
  Fixture f;
  const NodeId a = f.box(-1.5, 0.5, 0);
  f.run("selection.clear");
  f.frame();
  const ImVec2 pa = f.center_of(a);
  CHECK(f.ed.world().active());
  const auto key = f.ed.world().cell_of_local(-1.5, 0);
  const std::string k = prism::cell_key(key.first, key.second);
  f.run("world.cell.unload", "{\"cells\":[\"" + k + "\"]}");
  f.frame();
  CHECK(!f.vp->node_visible(a));
  f.click(pa.x, pa.y);
  CHECK(f.ed.selection().empty());
  f.run("world.cell.load", "{\"cells\":[\"" + k + "\"]}");
  f.frame();
  f.idle();
  f.click(pa.x, pa.y);
  CHECK_EQ(f.ed.selection().size(), size_t(1));
  // 카메라가 다른 셀로 가면 원점을 옮겼다고 알린다
  const uint64_t moves = f.ed.world().origin_moves();
  f.camera.target = {600, 0, 0};
  f.frame();
  CHECK_EQ(f.ed.world().origin_moves(), moves + 1);
  bool told = false;
  for (const auto& e : f.ed.log())
    if (e.source == "world" && e.message.find("원점을 셀") != std::string::npos) told = true;
  CHECK(told);
  CHECK_EQ(f.ed.view().cell_x, 2);
  // 월드 패널과 셀 겹침
  f.run("settings.set", R"({"show_cells":true})");
  f.ui->show_panel("world", true);
  f.frame();
  f.frame();
  CHECK(f.ui->panel_shown("world"));
  CHECK(f.ui->panel("world") != nullptr);
}

TEST_CASE("3D 뷰: 비행 기록이 길을 따라 카메라를 옮기며 프레임 시간과 메모리를 잰다 (430)") {
  Fixture f;
  for (int i = 0; i < 20; ++i) f.ed.record_frame(10.0);
  f.ed.view().mesh_bytes = 2 * 1024 * 1024;
  const double yaw0 = f.camera.yaw;
  std::string error;
  f.ed.run("perf.flythrough.start", Json::parse(R"({"path":"bookmarks"})"), "editor", &error);
  CHECK(!error.empty());  // 책갈피가 둘 없다
  Json r = f.run("perf.flythrough.start", R"({"seconds":1})");
  CHECK(r.str("path") == "orbit");
  CHECK(f.vp->flying());
  error.clear();
  f.ed.run("perf.flythrough.start", Json::object(), "editor", &error);
  CHECK(!error.empty());  // 이미 도는 중
  for (int i = 0; i < 20; ++i) f.frame();
  CHECK(f.camera.yaw > yaw0 + 10);
  CHECK(f.run("perf.flythrough.result").flag("running", false));
  for (int i = 0; i < 80 && f.vp->flying(); ++i) f.frame();
  CHECK(!f.vp->flying());
  CHECK(near(f.camera.yaw, yaw0));  // 처음 자리로
  Json res = f.run("perf.flythrough.result")["result"];
  CHECK(res.flag("finished", false));
  CHECK(res.num("frames", 0) >= 50);
  CHECK(near(res.num("avg_ms", 0), 10.0, 0.01));
  CHECK(near(res.num("memory_peak_mb", 0), 2.0, 0.01));
  CHECK(res["samples"].size() >= 50);
  bool told = false;
  for (const auto& e : f.ed.log()) told = told || e.message.find("비행 기록 끝") != std::string::npos;
  CHECK(told);
  // 점 길: 도중에 멈추면 거기까지 잰 것이 남고, restore가 거짓이면 카메라가 그 자리에 남는다
  f.run("perf.flythrough.start",
        R"({"path":"points","points":[[0,0,0],{"target":[100,0,0],"distance":50}],"seconds":10,"restore":false})");
  for (int i = 0; i < 30; ++i) f.frame();
  CHECK(f.camera.target.x > 1.0);
  res = f.run("perf.flythrough.stop");
  CHECK(!res.flag("finished", true));
  CHECK(res.str("path") == "points");
  CHECK(!f.vp->flying());
  CHECK(f.camera.target.x > 1.0);
  // 책갈피 길과 Esc로 멈추기
  f.camera.target = {0, 0, 0};
  f.vp->save_bookmark(1);
  f.camera.target = {50, 0, 0};
  f.camera.yaw = yaw0 + 170;
  f.vp->save_bookmark(2);
  CHECK(f.run("perf.flythrough.start", R"({"seconds":5})").str("path") == "bookmarks");
  CHECK(near(f.camera.target.x, 0.0, 1e-6));
  f.key(ImGuiKey_Escape);
  CHECK(!f.vp->flying());
  // 성능 패널의 메모리·비행 기록 칸
  f.ui->show_panel("perf", true);
  f.ui->focus_panel("perf");
  f.frame();
  f.frame();
  CHECK(f.ui->panel_shown("perf"));
}

TEST_CASE("3D 뷰: 컬링 명령은 설정을 바꾸고, 얼리면 카메라를 옮겨도 그 자리로 컬링한다 (429)") {
  Fixture f;
  Json r = f.run("view.cull");
  CHECK(r.flag("enabled", false));
  CHECK(r.flag("occlusion", false));
  CHECK(!r.flag("show", true));
  CHECK(!r.flag("frozen", true));
  r = f.run("view.cull", R"({"show":true,"occlusion":false})");
  CHECK(r.flag("show", false));
  CHECK(!r.flag("occlusion", true));
  CHECK(f.ed.settings().flag("culling_show", false));
  CHECK(!f.ed.settings().flag("culling_occlusion", true));
  r = f.run("view.cull", R"({"freeze":true})");
  CHECK(r.flag("frozen", false));
  CHECK(f.vp->cull_frozen().has_value());
  const DVec3 eye0 = f.vp->cull_frozen()->eye;
  f.camera.yaw += 90;
  f.frame();
  CHECK(near(f.vp->cull_frozen()->eye.x, eye0.x));
  CHECK(near(f.vp->cull_frozen()->eye.z, eye0.z));
  r = f.run("view.cull", R"({"freeze":false,"enabled":false})");
  CHECK(!r.flag("frozen", true));
  CHECK(!f.vp->cull_frozen().has_value());
  CHECK(!f.ed.settings().flag("culling", true));
  std::string error;
  f.ed.run("view.cull", Json::parse(R"({"bogus":1})"), "editor", &error);
  CHECK(!error.empty());
  // 성능 패널에 컬링 줄이 나온다
  f.ui->focus_panel("perf");
  f.frame();
  f.frame();
  CHECK(f.ui->panel_shown("perf"));
}

TEST_CASE("3D 뷰: 플레이 막대와 걷기 조작, Esc로 끝내며 남길 값을 고른다 (410·411·412)") {
  Fixture f;
  const NodeId wall = f.box(0, 0.5, -20);
  // 떨어질 상자
  const NodeId drop = NodeId(
      f.run("scene.create", R"({"name":"공","shape":"box","position":[4,6,0],"components":{"body":{"type":"dynamic"}}})")["id"].as_num());
  const ViewCamera before = f.camera;
  // Alt+P: 지금 자리에서 걷기 플레이
  ImGuiIO& io = ImGui::GetIO();
  f.mods(false, false, true);
  io.AddKeyEvent(ImGuiKey_P, true);
  f.frame();
  io.AddKeyEvent(ImGuiKey_P, false);
  f.mods(false, false, false);
  f.frame();
  CHECK(f.ed.playing());
  CHECK(f.ed.play().mode == "walk");
  // 1인칭: 카메라 눈이 플레이어 눈에 있다
  CHECK(near(f.camera.eye().y, f.ed.play().player.eye().y, 1e-3));
  CHECK(near(f.ed.play().player.feet.y, 0.0, 1e-6));
  // W를 누르고 있으면 바라보는 쪽(yaw 0 → -z)으로 걷는다. W는 3D 뷰 단축키로 가지 않는다
  const double z0 = f.ed.play().player.feet.z;
  const size_t history0 = f.ed.history().size();
  io.AddKeyEvent(ImGuiKey_W, true);
  for (int i = 0; i < 30; ++i) f.frame();
  io.AddKeyEvent(ImGuiKey_W, false);
  f.frame();
  CHECK(f.ed.play().player.feet.z < z0 - 1.0);
  CHECK(f.ed.history().size() == history0);
  // 상자는 떨어졌다
  for (int i = 0; i < 90; ++i) f.frame();
  CHECK(prism::editor::node_transform(*f.ed.scene().get(drop))["position"][1].as_num() < 1.0);
  // 멈추면 한 프레임씩
  f.run("play.pause", R"({"on":true})");
  const auto frames = f.ed.play().frames;
  f.frame();
  f.frame();
  CHECK(f.ed.play().frames == frames);
  f.run("play.step", R"({"frames":2})");
  CHECK(f.ed.play().frames == frames + 2);
  f.run("play.pause", R"({"on":false})");
  // Esc: 바뀐 것이 있으니 묻는 창. "계속"이면 그대로 돈다
  f.key(ImGuiKey_Escape);
  CHECK(f.vp->play_stop_asking());
  CHECK(f.ed.playing());
  f.frame();
  f.vp->finish_play_stop("continue");
  CHECK(!f.vp->play_stop_asking());
  CHECK(f.ed.playing());
  // 다시 Esc → 고른 것만 남기기: 상자를 빼면 남는 것이 없다
  f.key(ImGuiKey_Escape);
  CHECK(f.vp->play_stop_asking());
  f.vp->set_play_pick(drop, false);
  f.vp->finish_play_stop("ids");
  f.frame();
  CHECK(!f.ed.playing());
  CHECK(near(prism::editor::node_transform(*f.ed.scene().get(drop))["position"][1].as_num(), 6.0, 1e-9));
  // 카메라는 플레이 전으로
  CHECK(near(f.camera.yaw, before.yaw));
  CHECK(near(f.camera.distance, before.distance));
  CHECK(near(f.camera.target.z, before.target.z));
  // play_keep all이면 묻지 않고 모두 남긴다
  f.run("settings.set", R"({"play_keep":"all"})");
  f.run("play.start", R"({"mode":"none"})");
  for (int i = 0; i < 120; ++i) f.frame();
  f.key(ImGuiKey_Escape);
  CHECK(!f.ed.playing());
  CHECK(prism::editor::node_transform(*f.ed.scene().get(drop))["position"][1].as_num() < 1.0);
  CHECK(f.ed.scene().get(wall) != nullptr);
  // 막대: 플레이 전·중 모두 그려진다
  f.run("settings.set", R"({"play_keep":"none"})");
  f.run("play.start", R"({"mode":"fly","paused":true})");
  f.frame();
  f.frame();
  CHECK(f.ed.play().paused);
  f.key(ImGuiKey_Escape);
  CHECK(!f.ed.playing());
}

TEST_CASE("3D 뷰 뼈대: 관절 점을 누르면 고르고, IK를 켜고 손 끝 점을 끌면 팔꿈치까지 굽고, 한 번 되돌리면 돌아온다 (486)") {
  Fixture f;
  auto make = [&](const std::string& args) { return NodeId(f.run("scene.create", args)["id"].as_num()); };
  auto idj = [](NodeId id) { return std::to_string(id); };
  const NodeId body = make(R"({"name":"몸","shape":"empty"})");
  const NodeId arm = make(R"({"name":"팔","shape":"empty","position":[0,2,0],"parent":)" + idj(body) + "}");
  const NodeId fore = make(R"({"name":"아래팔","shape":"empty","position":[1.2,0,0],"parent":)" + idj(arm) + "}");
  const NodeId hand = make(R"({"name":"손","shape":"empty","position":[0,-1.2,0],"parent":)" + idj(fore) + "}");
  f.run("anim.setup", "{\"id\":" + idj(body) + "}");
  f.select(body);
  f.frame();
  f.idle(3);
  // 고르지 않은 관절 점을 누르면 그 관절을 고른다
  const DVec3 hw0 = prism::editor::node_world(f.ed.scene(), hand).t;
  const ImVec2 hs = f.screen(hw0);
  f.click(hs.x, hs.y);
  CHECK_EQ(f.ed.selection().size(), size_t(1));
  CHECK(f.ed.selection().front() == hand);
  f.idle();
  // IK 켜고 손 끝을 끌면 손이 따라가고 팔·아래팔이 돈다
  f.run("anim.set", "{\"id\":" + idj(body) + ",\"ik\":true}");
  f.frame();
  const DVec3 arm_rot0 = f.rot(arm);
  const ImVec2 hs2 = f.screen(hw0);
  f.drag(hs2.x, hs2.y, hs2.x - 40.0f, hs2.y - 30.0f);
  const DVec3 hw1 = prism::editor::node_world(f.ed.scene(), hand).t;
  CHECK(prism::xf::length(hw1 - hw0) > 0.2);
  CHECK(prism::xf::length(f.rot(arm) - arm_rot0) > 1.0);
  // 손 끝이 끌어 놓은 자리 근처 (화면에서)
  const ImVec2 now = f.screen(hw1);
  CHECK(std::abs(now.x - (hs2.x - 40.0f)) < 6.0f);
  CHECK(std::abs(now.y - (hs2.y - 30.0f)) < 6.0f);
  CHECK(f.ed.undo());
  CHECK(prism::xf::length(prism::editor::node_world(f.ed.scene(), hand).t - hw0) < 1e-6);
  CHECK(prism::xf::length(f.rot(arm) - arm_rot0) < 1e-6);
  // IK가 꺼져 있으면 고른 손 끝은 기즈모가 잡는다 (점이 이기지 않는다)
  f.idle();
  f.run("anim.set", "{\"id\":" + idj(body) + ",\"ik\":false}");
  f.frame();
  f.drag(hs2.x, hs2.y, hs2.x - 40.0f, hs2.y - 30.0f);
  CHECK(prism::xf::length(f.rot(arm) - arm_rot0) < 1e-6);
}

TEST_CASE("3D 뷰 소리 범위 (343): 고른 소리의 원 손잡이를 끌면 들리는 거리가 바뀌고, 한 번 되돌리면 돌아온다") {
  Fixture f;
  const NodeId s = NodeId(f.run("scene.create", R"({"shape":"sound","position":[0,1,0]})")["id"].as_num());
  f.run("scene.set", "{\"ids\":[" + std::to_string(s) + R"(],"component":"sound","value":{"clip":"tone:440","min_distance":1,"max_distance":2}})");
  f.run("selection.clear");
  f.frame();
  CHECK(!f.vp->sound_handle_screen(1).has_value());  // 고르지 않으면 손잡이가 없다
  f.select(s);
  f.frame();
  f.idle(3);
  CHECK(f.vp->sound_handle_screen(1).has_value());
  CHECK(f.vp->sound_handle_screen(2).has_value());
  // 먼 거리 손잡이를 바깥으로 끌면 먼 거리가 늘고, 가까운 거리는 그대로
  const ImVec2 c = f.screen({0, 1, 0});
  const ImVec2 h2 = *f.vp->sound_handle_screen(2);
  f.drag(h2.x, h2.y, h2.x + (h2.x - c.x) * 0.5f, h2.y);
  const Json snd = f.ed.scene().get(s)->components["sound"];
  CHECK(snd.num("max_distance", 0) > 2.6);
  CHECK(std::abs(snd.num("min_distance", 0) - 1) < 1e-9);
  CHECK(f.ed.undo());
  CHECK(std::abs(f.ed.scene().get(s)->components["sound"].num("max_distance", 0) - 2) < 1e-9);
  f.idle();
  // 가까운 거리 손잡이를 먼 거리 너머로 끌어도 먼 거리를 넘지 않는다
  const ImVec2 h1 = *f.vp->sound_handle_screen(1);
  f.drag(h1.x, h1.y, h1.x + (h1.x - c.x) * 4.0f, h1.y);
  CHECK(f.ed.scene().get(s)->components["sound"].num("min_distance", 0) <= 2.0 + 1e-9);
  CHECK(f.ed.scene().get(s)->components["sound"].num("min_distance", 0) > 1.5);
  CHECK(f.ed.undo());
  f.idle();
  // 플레이 중에는 손잡이가 없다
  f.run("play.start", R"({"mode":"none"})");
  f.frame();
  CHECK(!f.vp->sound_handle_screen(1).has_value());
  f.run("play.stop", R"({"keep":"none"})");
}

TEST_CASE("3D 뷰 곡선 점: 고른 강의 점을 끌면 물길이 바뀌고, 한 번 되돌리면 돌아온다") {
  Fixture f;
  const NodeId s = NodeId(f.run("water.river", R"({"points":[[-3,1,0],[0,1,0],[3,1,0]],"width":1})")["id"].as_num());
  f.run("selection.clear");
  f.frame();
  CHECK(!f.vp->curve_point_screen(1).has_value());  // 고르지 않으면 손잡이가 없다
  f.select(s);
  f.frame();
  f.idle(3);
  const auto p = f.vp->curve_point_screen(2);
  CHECK(p.has_value());
  if (!p) return;
  auto point = [&](int i) { return f.run("curve.info", "{\"id\":" + std::to_string(s) + "}")["points"][size_t(i)]; };
  f.drag(p->x, p->y, p->x + 40, p->y + 25);
  const Json moved = point(2);
  CHECK(std::hypot(moved[0].as_num() - 3, moved[2].as_num()) > 0.2);
  CHECK(std::abs(moved[1].as_num() - 1) < 1e-9);  // 높이는 그대로
  CHECK(std::abs(point(1)[0].as_num()) < 1e-9);   // 다른 점은 그대로
  CHECK(f.ed.undo());
  CHECK(std::abs(point(2)[0].as_num() - 3) < 1e-9);
}

TEST_CASE("3D 뷰 차로 고치기 (302): 연결을 누르면 꺼지고, 노드에서 노드로 끌면 새 연결, 되돌리면 돌아온다") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":200})");
  f.run("city.road.add", R"({"pts":[[-90,0],[90,0]],"profile":"2lane"})");
  f.run("city.road.add", R"({"pts":[[0,-90],[0,90]],"profile":"2lane"})");
  f.run("nav.set", R"({"center":[0,0],"size":64})");
  f.camera.distance = 70;
  f.camera.pitch = 70;
  f.frame();
  f.run("settings.set", R"({"nav_lane_edit":true,"show_nav":true})");
  f.frame();
  f.idle(3);
  const auto& g = f.ed.nav().lanes;
  CHECK(g.edges.size() >= 4);
  // 화면 안 연결 하나를 누른다
  int pick = -1;
  for (size_t i = 0; i < g.edges.size() && pick < 0; ++i) {
    const auto s = f.vp->lane_edge_screen(int(i));
    if (s && s->x > 20 && s->y > 20 && s->x < 780 && s->y < 580 && g.edges[i].len > 6) pick = int(i);
  }
  CHECK(pick >= 0);
  if (pick < 0) return;
  const ImVec2 m = *f.vp->lane_edge_screen(pick);
  f.click(m.x, m.y);
  f.idle(2);
  CHECK(f.run("nav.lanes").num("off", 0) == 1);
  CHECK(f.ed.undo());
  f.idle(2);
  CHECK(f.run("nav.lanes").num("off", -1) == 0);
  // 노드에서 노드로 끌기: 서로 이어지지 않은 두 노드
  int a = -1, b = -1;
  const auto& g2 = f.ed.nav().lanes;
  for (size_t i = 0; i < g2.nodes.size() && b < 0; ++i) {
    const auto si = f.vp->lane_node_screen(int(i));
    if (!si) continue;
    for (size_t j = 0; j < g2.nodes.size(); ++j) {
      if (j == i) continue;
      const auto sj = f.vp->lane_node_screen(int(j));
      if (!sj) continue;
      const float d = std::hypot(si->x - sj->x, si->y - sj->y);
      if (d < 60 || d > 300) continue;
      if (si->x < 20 || sj->x < 20 || si->x > 780 || sj->x > 780 || si->y < 20 || sj->y < 20 || si->y > 580 || sj->y > 580) continue;
      a = int(i), b = int(j);
      break;
    }
  }
  CHECK(b >= 0);
  if (b < 0) return;
  const ImVec2 sa = *f.vp->lane_node_screen(a), sb = *f.vp->lane_node_screen(b);
  f.drag(sa.x, sa.y, sb.x, sb.y, 8);
  f.idle(2);
  CHECK(f.run("nav.lanes").num("added", 0) == 1);
  CHECK(f.ed.undo());
  f.idle(2);
  CHECK(f.run("nav.lanes").num("added", -1) == 0);
  // 고치기를 끄면 누르기가 차로를 바꾸지 않는다
  f.run("settings.set", R"({"nav_lane_edit":false})");
  f.idle(2);
  f.click(m.x, m.y);
  f.idle(2);
  CHECK(f.run("nav.lanes").num("off", -1) == 0);
}

TEST_CASE("3D 뷰 군중 (303): 돌려 보는 동안 프레임마다 움직이고, 멈추면 치운다") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":200})");
  f.run("city.road.add", R"({"pts":[[-90,0],[90,0]],"profile":"2lane"})");
  f.run("nav.set", R"({"center":[0,0],"size":64})");
  f.run("nav.sim.start", R"({"people":10,"cars":3,"seed":3})");
  const double t0 = f.run("nav.sim.info").num("time", 0);
  f.idle(10);
  CHECK(f.run("nav.sim.info").num("time", 0) > t0);
  f.run("nav.sim.stop");
  f.idle(2);
  CHECK(f.ed.nav().crowd.agents().empty());
}

TEST_CASE("지형 붓: 누르는 동안 쌓이고, 프레임 속도와 상관없고, 한 획이 되돌리기 하나다") {
  double still[3], stroke[3];
  const int fps[3] = {30, 60, 144};
  for (int k = 0; k < 3; ++k) {
    Fixture f;
    f.run("city.new", R"({"from":"empty","size":400})");
    f.run("settings.set", R"({"terrain_mode":"raise","terrain_radius":20,"terrain_strength":3})");
    f.camera.pitch = 60;
    f.camera.distance = 120;
    f.run("view.city", R"({"tool":"terrain"})");
    f.idle(3);
    ImGui::GetIO().DeltaTime = 1.0f / float(fps[k]);
    auto y = [&](double x, double z) { return *f.ed.city_model().ground(x, z); };
    const ImVec2 c = f.screen({0, 0, 0}), e = f.screen({40, 0, 0});
    const size_t undo = f.ed.history_pos();
    // 가만히 1초
    f.move(c.x, c.y);
    f.button(0, true);
    f.idle(fps[k] / 2);
    const double half = y(0, 0);
    CHECK(half > 1);                              // 누르는 동안 벌써 올라왔다
    CHECK(f.ed.history_pos() == undo);         // 아직 기록은 없다
    CHECK(!f.run("city.get")["city"]["terrain"]["edits"].size());
    f.idle(fps[k] - fps[k] / 2 - 1);
    CHECK(y(0, 0) > half + 1);                    // 움직이지 않아도 계속 쌓인다
    const double held = y(0, 0);
    f.button(0, false);
    CHECK(f.ed.history_pos() == undo + 1);
    still[k] = y(0, 0);
    CHECK(std::abs(still[k] - held) < 0.15);      // 손을 떼도 튀지 않는다 (마지막 프레임 몫만)
    CHECK(f.ed.undo());
    f.idle(1);
    CHECK(near(y(0, 0), 0));
    // 1초 동안 끌기
    f.move(c.x, c.y);
    f.button(0, true);
    for (int i = 1; i <= fps[k]; ++i) f.move(c.x + (e.x - c.x) * float(i) / float(fps[k]), c.y);
    f.button(0, false);
    stroke[k] = y(20, 0);
    CHECK(f.ed.undo());
  }
  std::printf("  가만히 1초 %.3f %.3f %.3f m, 끌기 %.3f %.3f %.3f m\n", still[0], still[1], still[2], stroke[0], stroke[1], stroke[2]);
  for (int k = 0; k < 2; ++k) {
    CHECK(std::abs(still[k] - still[2]) < 0.12);
    CHECK(std::abs(stroke[k] - stroke[2]) < 0.12);
  }
}

TEST_CASE("지형 붓: Esc는 취소, 창을 벗어나거나 포커스를 잃으면 거기까지 확정") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":400})");
  f.camera.pitch = 60;
  f.camera.distance = 120;
  f.run("view.city", R"({"tool":"terrain"})");
  f.idle(3);
  auto y = [&] { return *f.ed.city_model().ground(0, 0); };
  const ImVec2 c = f.screen({0, 0, 0});
  for (const char* mode : {"raise", "layer", "foliage", "place"}) {
    f.run("settings.set", std::string(R"({"terrain_mode":")") + mode + R"("})");
    const size_t undo = f.ed.history_pos(), nodes = f.ed.scene().size();
    const auto cells = f.ed.city_model().cells();
    f.move(c.x, c.y);
    f.button(0, true);
    f.move(c.x + 60, c.y);
    f.move(c.x + 120, c.y);
    CHECK(f.vp->busy());
    if (std::string(mode) == "place") CHECK(f.ed.scene().size() > nodes);
    else CHECK(f.ed.city_model().is_live());
    f.key(ImGuiKey_Escape);
    f.idle(3);  // 아직 누르고 있어도 다시 시작하지 않는다
    f.move(c.x + 60, c.y);
    f.button(0, false);
    CHECK(!f.vp->busy());
    CHECK(f.ed.history_pos() == undo);
    CHECK(f.ed.scene().size() == nodes);
    for (const auto& [k, cell] : cells) CHECK(f.ed.city_model().cells().at(k).hash == cell.hash);
    CHECK(f.vp->city_tool() == Viewport::CityTool::Terrain);
    // 그대로 두면 한 획이 기록 하나
    f.drag(c.x, c.y, c.x + 120, c.y);
    f.idle(2);
    CHECK(f.ed.history_pos() == undo + 1);
    CHECK(f.ed.undo());
    CHECK(f.ed.scene().size() == nodes);
    f.idle(40);
  }
  f.run("settings.set", R"({"terrain_mode":"raise"})");
  // 뷰 밖에서는 쌓이지 않고, 밖에서 떼면 확정된다
  size_t undo = f.ed.history_pos();
  f.move(c.x, c.y);
  f.button(0, true);
  f.idle(10);
  f.move(-50, -50);
  const double out = y();
  f.idle(30);
  CHECK(near(y(), out));
  f.button(0, false);
  CHECK(f.ed.history_pos() == undo + 1);
  CHECK(y() > 0.2);
  // 포커스를 잃음
  undo = f.ed.history_pos();
  f.idle(40);
  f.move(c.x, c.y);
  f.button(0, true);
  f.idle(10);
  ImGui::GetIO().AddFocusEvent(false);
  f.idle(3);
  CHECK(!f.vp->busy());
  CHECK(f.ed.history_pos() == undo + 1);
  // 도구를 바꾸면 취소
  ImGui::GetIO().AddFocusEvent(true);
  f.button(0, false);
  f.idle(40);
  f.button(0, true);
  f.idle(5);
  f.run("view.city", R"({"tool":"off"})");
  CHECK(!f.ed.city_model().is_live());
  CHECK(f.ed.history_pos() == undo + 1);
}

TEST_CASE("도로: 점을 찍고 움직이는 동안, 점을 끄는 동안 도로가 바로 보인다") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":400})");
  f.camera.pitch = 60;
  f.camera.distance = 150;
  f.run("view.city", R"({"tool":"road"})");
  f.idle(3);
  auto& m = f.ed.city_model();
  auto triangles = [&] {
    size_t n = 0;
    for (const auto& [k, c] : m.cells())
      for (const auto& v : c.triangles) n += !(v.g == 0.42f && v.r < 0.17f);  // 가로수 잎은 지을 때 심는다
    return n;
  };
  const size_t empty = triangles();
  const ImVec2 a = f.screen({-40, 0, 0}), b = f.screen({30, 0, 0}), c = f.screen({30, 0, 30});
  const size_t undo = f.ed.history_pos();
  f.click(a.x, a.y);
  f.idle();
  CHECK(!m.is_live());
  f.move(b.x, b.y);
  CHECK(m.is_live());
  const size_t drawn = triangles();
  CHECK(drawn > empty);  // 도로 띠가 생겼다
  CHECK(f.ed.history_pos() == undo);
  f.click(b.x, b.y);
  f.key(ImGuiKey_Enter);
  CHECK(!m.is_live());
  CHECK(f.ed.history_pos() == undo + 1);
  CHECK(triangles() == drawn);  // 지은 것이 미리 본 것과 같다
  f.idle();
  // Esc: 점을 버리면 미리보기도 사라진다
  f.click(c.x, c.y);
  f.idle();
  f.move(a.x, a.y + 60);
  CHECK(m.is_live());
  f.key(ImGuiKey_Escape);
  CHECK(!m.is_live());
  CHECK(triangles() == drawn);
  // 점 끌기
  f.run("view.city", R"({"tool":"road_edit"})");
  f.idle(40);
  f.move(b.x, b.y);
  f.button(0, true);
  f.move(c.x, c.y - 10);
  f.move(c.x, c.y);
  CHECK(m.is_live());
  CHECK(f.ed.history_pos() == undo + 1);
  f.key(ImGuiKey_Escape);
  CHECK(!m.is_live());
  f.button(0, false);
  CHECK(f.ed.history_pos() == undo + 1);
  f.idle(40);
  f.drag(b.x, b.y, c.x, c.y);
  CHECK(f.ed.history_pos() == undo + 2);
  CHECK(std::abs(f.run("city.get")["city"]["roads"][0]["pts"][1][1].as_num() - 30) < 1);
}

TEST_CASE("스크롤 장치 가리기: 눈금·줄은 마우스, 잔 픽셀은 트랙패드, 이어지는 동안은 같은 장치") {
  using prism::ui::PointerKind;
  using prism::ui::ScrollClassifier;
  using prism::ui::ScrollEvent;
  auto first = [](ScrollEvent e) { return ScrollClassifier{}.feed(e); };
  CHECK(first({0, 100, 0, -120}) == PointerKind::Mouse);               // 윈도·리눅스 휠
  CHECK(first({0, 80, 0, -240}) == PointerKind::Mouse);                // 두 눈금
  CHECK(first({0, 4.000244140625, 0, -12}) == PointerKind::Mouse);     // 맥 휠
  CHECK(first({0, 28.001708984375, 0, -84}) == PointerKind::Mouse);    // 맥 휠, 가속
  CHECK(first({0, 99, 0, 0, true}) == PointerKind::Mouse);             // 줄 단위
  CHECK(first({0, 4, 0, -12}) == PointerKind::Trackpad);
  CHECK(first({-2, 7, 6, -21}) == PointerKind::Trackpad);
  CHECK(first({0, -1.7, 0, 120, false, true}) == PointerKind::Trackpad);  // 벌리기는 눈금이 ±120으로 온다
  CHECK(first({0, 100, 0, -120, false, true}) == PointerKind::Mouse);     // Ctrl+휠

  ScrollClassifier c;
  c.feed({0, 7, 0, -21, false, false, false, 1000});
  CHECK(c.feed({0, 40, 0, -120, false, false, false, 1016}) == PointerKind::Trackpad);  // 관성 중 우연히 120
  CHECK(c.feed({0, 100, 0, -120, false, false, false, 2000}) == PointerKind::Mouse);    // 쉬었다가 휠
  CHECK(c.feed({0, 3, 0, -9, false, false, false, 2010}) == PointerKind::Trackpad);
}

TEST_CASE("3D 뷰 트랙패드: 스크롤은 옮기고, Shift는 제자리에서 돌리고, 벌리면 다가가고, 마우스 휠은 그대로다") {
  Fixture f;
  const auto v = f.vp->view();
  f.move(v.x + v.w * 0.5f, v.y + v.h * 0.5f);
  f.frame();
  double t = 1000;
  auto scroll = [&](prism::ui::ScrollEvent e) {
    e.time_ms = t += 500;
    f.vp->scroll(e);
    f.frame();
    f.frame();
  };
  auto same = [](DVec3 a, DVec3 b) { return prism::xf::length(a - b) < 1e-6; };
  // 스크롤: 가운데 끌기와 같은 이동
  ViewCamera want = f.camera;
  want.pan(20, 10, v);
  scroll({-20, -10, 60, 30});
  CHECK(same(f.camera.target, want.target));
  CHECK(near(f.camera.yaw, want.yaw));
  CHECK(near(f.camera.distance, want.distance));
  CHECK(f.run("view.state").str("pointer") == "trackpad");

  // Shift+스크롤: 오른쪽 끌기와 같다. 눈은 제자리
  ViewCamera c0 = f.camera;
  scroll({-20, -10, 60, 30, false, false, true});
  CHECK(near(f.camera.yaw, std::fmod(c0.yaw - 20 * 0.2 + 360, 360)));
  CHECK(near(f.camera.pitch, c0.pitch + 10 * 0.2));
  CHECK(same(f.camera.eye(), c0.eye()));

  c0 = f.camera;
  scroll({0, -10, 0, 120, false, true});  // 벌리기
  CHECK(near(f.camera.distance, c0.distance * std::exp(-0.1), 1e-6));
  CHECK(near(f.camera.yaw, c0.yaw));

  c0 = f.camera;
  scroll({0, 100, 0, -120});  // 마우스 휠 한 눈금
  CHECK(near(f.camera.distance, c0.distance / 0.88, 1e-4));
  CHECK(same(f.camera.target, c0.target));
  CHECK(f.run("view.state").str("pointer") == "mouse");

  // 설정이 짐작을 이긴다
  f.run("settings.set", R"({"view_pointer":"mouse"})");
  c0 = f.camera;
  scroll({0, 7, 0, -21});
  CHECK(same(f.camera.target, c0.target));
  CHECK(f.camera.distance > c0.distance);
  f.run("settings.set", R"({"view_pointer":"trackpad","trackpad_speed":2})");
  want = f.camera;
  want.pan(0, 200, v);
  scroll({0, -100, 0, 120});
  CHECK(near(f.camera.distance, want.distance));
  CHECK(same(f.camera.target, want.target));

  // 뷰 밖에서 온 것은 카메라를 움직이지 않는다
  f.move(2, 2);
  f.frame();
  c0 = f.camera;
  scroll({-20, -10, 60, 30});
  CHECK(same(f.camera.target, c0.target));
}

TEST_CASE("3D 뷰 오른쪽 끌기: 마우스를 잡아 두고 움직인 양만 넣어도 제자리에서 둘러본다") {
  Fixture f;
  const auto v = f.vp->view();
  const float x = v.x + v.w * 0.5f, y = v.y + v.h * 0.5f;
  f.move(x, y);
  f.button(1, true);
  f.move(x + 6, y);  // 여기서 앱이 마우스를 잡는다
  const ViewCamera c0 = f.camera;
  f.vp->look_motion(50, 20);
  f.frame();
  CHECK(near(f.camera.yaw, std::fmod(c0.yaw - 50 * 0.2 + 360, 360)));
  CHECK(near(f.camera.pitch, c0.pitch + 20 * 0.2));
  CHECK(prism::xf::length(f.camera.eye() - c0.eye()) < 1e-6);
  const ViewCamera c1 = f.camera;
  f.frame();  // 한 번 넣은 것은 한 번만
  CHECK(near(f.camera.yaw, c1.yaw));
  f.button(1, false);
  f.frame();
  f.vp->look_motion(50, 0);  // 떼고 난 뒤 늦게 온 것은 버린다
  f.frame();
  f.frame();
  CHECK(near(f.camera.yaw, c1.yaw));
  CHECK(f.run("view.state").num("menu", -1) == 0);  // 끌었으면 메뉴가 뜨지 않는다
}

TEST_CASE("도시: 3D 뷰에서 도시를 눌러 통째로 고르고 Delete로 지운다") {
  Fixture f;
  f.run("city.new", R"({"from":"empty","size":200})");
  const NodeId box = NodeId(f.run("scene.create", R"({"name":"상자","shape":"box","position":[0,0.5,0]})")["id"].as_num());
  f.run("selection.clear");
  f.camera.pitch = 60;
  f.frame();
  const ImVec2 ground = f.screen({4, 0, 0}), on_box = f.screen({0, 0.5, 0});
  f.click(on_box.x, on_box.y);  // 노드가 먼저다
  f.idle();
  CHECK(f.ed.selection() == std::vector<NodeId>{box});
  CHECK(!f.ed.city_selected());
  f.click(ground.x, ground.y);
  f.idle();
  CHECK(f.ed.selection().empty());
  CHECK(f.ed.city_selected());
  f.key(ImGuiKey_Delete);
  CHECK(f.ed.scene().city().is_null());
  CHECK(f.ed.scene().get(box) != nullptr);
  f.key(ImGuiKey_Delete);  // 더 지울 것이 없다
  CHECK(f.ed.scene().get(box) != nullptr);
  f.run("edit.undo");
  CHECK(f.ed.scene().city().is_obj());
  // 도시 밖 하늘·바닥을 누르면 고르기가 풀린다
  f.run("city.select");
  f.run("city.remove");
  f.click(ground.x, ground.y);
  CHECK(!f.ed.city_selected());
}

TEST_CASE("3D 뷰 관절·바퀴·래그돌: 고르면 선이 더 그려지고, 안 고르면 충돌체 보기를 켤 때만") {
  Fixture f;
  const NodeId a = f.box(0, 0.5, 0), b = f.box(2, 0.5, 0);
  const auto lines = [&] {
    f.frame();
    f.frame();
    int n = 0;
    for (const ImDrawList* dl : ImGui::GetDrawData()->CmdLists) n += dl->VtxBuffer.Size;
    return n;
  };
  const std::string id = std::to_string(a), other = std::to_string(b);
  const auto set = [&](const char* comp, const std::string& value) {
    f.ed.scene().set_component(a, comp, prism::editor::Json::parse(value));
  };
  f.select(b);
  const int far = lines();
  f.select(a);
  const int base = lines();
  for (const char* type : {"hinge", "ball", "slider", "spring", "fixed"}) {
    set("joint", std::string(R"({"type":")") + type + R"(","to":"","limited":true,"min":-0.5,"max":0.8})");
    CHECK(lines() > base);
  }
  f.select(b);
  CHECK_EQ(lines(), far);
  f.run("settings.set", R"({"show_colliders":true})");
  const int with = lines();
  f.ed.scene().remove_component(a, "joint");
  CHECK(lines() < with);
  f.run("settings.set", R"({"show_colliders":false})");
  f.select(a);
  set("wheel", R"({"radius":0.4})");
  CHECK(lines() > base);
  f.ed.scene().remove_component(a, "wheel");
}
