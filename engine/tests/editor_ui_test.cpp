// 에디터 화면 테스트: GPU 없이 ImGui 프레임을 돌려 패널이 그려지고, 단축키·팔레트·폼·확인 창·알림이
// 에디터 명령(같은 기록, 같은 검사)으로 이어지는지 본다.
#include <imgui.h>

#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "prism/ui/editor_ui.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
using prism::ui::EditorUi;

namespace {

struct Fixture {
  Kernel kernel;
  Editor ed{kernel};
  ImGuiContext* ctx = nullptr;
  std::unique_ptr<EditorUi> ui;
  Fixture() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    ctx = ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigMacOSXBehaviors = false;  // 맥에서도 Ctrl은 Ctrl (앱은 Cmd를 Ctrl로 넣는다)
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
  }
  ~Fixture() {
    ui.reset();
    ImGui::DestroyContext(ctx);
  }
  // 한 프레임: before에서 입력을 넣는다
  void frame() {
    ImGui::NewFrame();
    ui->draw();
    ImGui::Render();
#if IMGUI_VERSION_NUM >= 19200
    // 그리개 대신 텍스처를 받은 것으로 둔다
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
  void key(ImGuiKey k, bool ctrl = false, bool shift = false) {
    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, ctrl);
    io.AddKeyEvent(ImGuiMod_Shift, shift);
    io.AddKeyEvent(k, true);
    frame();
    io.AddKeyEvent(k, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    io.AddKeyEvent(ImGuiMod_Shift, false);
    frame();
  }
  Json run(const char* name, const char* args = "{}", const char* origin = "editor") {
    std::string error;
    return ed.run(name, Json::parse(args), origin, &error);
  }
  NodeId make(const char* args) { return NodeId(run("scene.create", args)["id"].as_num()); }
};

}  // namespace

TEST_CASE("에디터 화면: 빈 씬과 노드가 있는 씬을 그린다") {
  Fixture f;
  f.frame();
  f.frame();
  const NodeId a = f.make(R"({"name":"상자","shape":"box"})");
  f.make(R"({"name":"나무"})");
  f.run("selection.set", (R"({"ids":[)" + std::to_string(a) + "]}").c_str());
  for (int i = 0; i < 3; ++i) f.frame();
  // 패널이 덮지 않은 곳이 3D 뷰
  const auto v = f.ui->view();
  CHECK(v.w > 400 && v.h > 300);
  CHECK(v.x >= 200);
  f.ui->show_panel("outliner", false);
  f.ui->show_panel("bottom", false);
  f.frame();
  CHECK(f.ui->view().x < 10);
  CHECK(f.ui->view().h > v.h);
}

TEST_CASE("에디터 화면: 단축키가 에디터 명령과 같은 기록으로 간다") {
  Fixture f;
  const NodeId a = f.make(R"({"name":"상자"})");
  f.frame();
  const size_t before = f.ed.scene().size();
  f.key(ImGuiKey_D, true);  // Ctrl+D 복제
  CHECK_EQ(f.ed.scene().size(), before + 1);
  f.key(ImGuiKey_Z, true);  // Ctrl+Z
  CHECK_EQ(f.ed.scene().size(), before);
  f.key(ImGuiKey_Z, true, true);  // Ctrl+Shift+Z
  CHECK_EQ(f.ed.scene().size(), before + 1);
  f.run("selection.set", (R"({"ids":[)" + std::to_string(a) + "]}").c_str());
  f.key(ImGuiKey_Delete);
  CHECK(f.ed.scene().get(a) == nullptr);
  f.key(ImGuiKey_Z, true);
  CHECK(f.ed.scene().get(a) != nullptr);
  CHECK(f.ui->press_key("ctrl+d"));
  CHECK(!f.ui->press_key("Ctrl+Alt+F9"));
  CHECK_EQ(EditorUi::key_name(ImGuiKey_D, true, true, false), std::string("Ctrl+Shift+D"));
  CHECK_EQ(EditorUi::key_name(ImGuiKey_F1, false, false, false), std::string("F1"));
  CHECK_EQ(EditorUi::key_name(ImGuiKey_LeftCtrl, true, false, false), std::string());
}

TEST_CASE("에디터 화면: Ctrl+K 팔레트, 인자 폼, 되돌리기 어려운 명령 확인") {
  Fixture f;
  f.frame();
  f.key(ImGuiKey_K, true);
  CHECK(f.ui->palette_open());
  f.frame();
  f.ui->close_popups();
  f.frame();
  CHECK(!f.ui->palette_open());

  // 인자가 필요한 명령은 폼을 연다 (MCP 도구와 같은 스키마)
  const std::string first = f.ed.active_scene();
  f.run("scene.new", R"({"name":"둘째"})");
  Json open = Json::object();
  open.set("name", first);
  f.ed.run("scene.open", open);
  const NodeId a = f.make(R"({"name":"상자"})");
  (void)a;
  CHECK(f.ui->invoke("scene.copyto").is_null());
  CHECK_EQ(f.ui->form_command(), std::string("scene.copyto"));
  f.frame();
  CHECK(!f.ui->submit_form());  // scene이 비어 있다
  CHECK(!f.ui->form_error().empty());
  f.ui->form_args().set("scene", "둘째");
  CHECK(f.ui->submit_form());
  f.frame();
  CHECK_EQ(f.ed.scene("둘째")->size(), size_t(1));
  CHECK_EQ(f.ed.history().back().command, std::string("scene.copyto"));

  // 되돌리기 어려운 명령: 확인 창 → 취소하면 아무 일도 없다
  CHECK(f.ui->invoke("plugin.scaffold", Json::parse(R"({"name":"acme.trees","dir":"/nonexistent/x/y"})")).is_null());
  CHECK_EQ(f.ui->confirm_command(), std::string("plugin.scaffold"));
  f.frame();
  CHECK(f.ui->confirm(false));
  CHECK(f.ui->confirm_command().empty());
  f.frame();
}

TEST_CASE("에디터 화면: 알림은 잠깐 뜨고, MCP 확인 대기와 AI 표시를 그린다") {
  Fixture f;
  f.frame();
  f.ed.notify("warn", "시험 경고", "test");
  f.frame();
  CHECK(f.ui->toasts() >= 1);

  const NodeId a = f.make(R"({"name":"상자"})");
  f.run("mcp.set", R"({"approval":true})");
  auto r = f.ed.call("scene.rename", (R"({"id":)" + std::to_string(a) + R"(,"name":"AI 상자"})"), "mcp");
  CHECK(r.ok);
  CHECK_EQ(f.ed.pending().size(), size_t(1));
  f.ui->show_panel("bottom", true);
  for (int i = 0; i < 3; ++i) f.frame();
  f.run("mcp.approve", (R"({"id":)" + std::to_string(f.ed.pending()[0].id) + "}").c_str());
  CHECK_EQ(f.ed.scene().get(a)->name, std::string("AI 상자"));
  // AI가 바꾼 노드를 뷰포트에 표시 (화면 좌표를 주면 고리를 그린다)
  int asked = 0;
  f.ui->project = [&](NodeId, float* x, float* y) {
    ++asked;
    *x = 600;
    *y = 300;
    return true;
  };
  f.frame();
  CHECK(asked > 0);
  f.ui->open_help("scene.copyto");
  CHECK_EQ(f.ui->help_command(), std::string("scene.copyto"));
  f.frame();
  // ui.* 명령도 커널에 있다 (팔레트에서 찾을 수 있게). MCP에서는 부를 수 없다.
  CHECK(f.ed.meta("ui.palette").has_value());
  CHECK(!f.ed.call("ui.palette", "{}", "mcp").ok);
}
