// 에디터 화면 테스트의 공통 틀: GPU 없이 ImGui 프레임을 돌린다.
#pragma once

#include <imgui.h>

#include <memory>
#include <string>

#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "prism/ui/editor_ui.hpp"

namespace prism::test {

using prism::editor::Json;
using prism::editor::NodeId;

struct UiFixture {
  prism::Kernel kernel;
  prism::editor::Editor ed{kernel};
  ImGuiContext* ctx = nullptr;
  std::unique_ptr<prism::ui::EditorUi> ui;
  UiFixture() {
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
    ui = std::make_unique<prism::ui::EditorUi>(ed);
  }
  ~UiFixture() {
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

}  // namespace prism::test
