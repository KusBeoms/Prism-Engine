#include "editor_view.hpp"

#include <imgui.h>

#include <algorithm>

namespace prism::viewer {

EditorView::~EditorView() { shutdown(); }

bool EditorView::init(gpu::Device& device, editor::Editor& editor, std::string* error) {
  IMGUI_CHECKVERSION();
  context_ = ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;  // 패널 배치 저장은 C1-7에서 에디터 설정으로
  io.LogFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  // 맥의 Cmd는 앱이 Ctrl로 넣는다 (에디터 단축키가 "Ctrl+Z" 하나로 맞도록). ImGui가 다시 바꾸지 않게 끈다.
  io.ConfigMacOSXBehaviors = false;
  ImGui::StyleColorsDark();
  ImGuiStyle& style = ImGui::GetStyle();
  style.WindowRounding = 0.0f;
  style.FrameRounding = 3.0f;
  style.GrabRounding = 3.0f;
  style.WindowBorderSize = 1.0f;
  style.Colors[ImGuiCol_WindowBg].w = 0.96f;
  const double scale = std::clamp(editor.settings().num("ui_scale", 1.0), 0.5, 3.0);
  style.ScaleAllSizes(float(scale));
  font_ = ui::load_fonts(io, float(15.0 * scale), ui::default_font_paths());
  renderer_ = std::make_unique<ui::ImGuiRenderer>();
  if (!renderer_->init(device)) {
    error_ = "UI 그리개: " + renderer_->error();
    if (error) *error = error_;
    return false;
  }
  ui_ = std::make_unique<ui::EditorUi>(editor);
  return true;
}

void EditorView::begin_frame(float width, float height, float pixel_ratio, float dt) {
  ImGui::SetCurrentContext(context_);
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = ImVec2(width, height);
  io.DisplayFramebufferScale = ImVec2(pixel_ratio, pixel_ratio);
  io.DeltaTime = dt > 0 ? dt : 1.0f / 60.0f;
  ImGui::NewFrame();
  ui_->draw();
}

bool EditorView::render(gpu::TextureHandle target) {
  ImGui::Render();
  if (!renderer_->render(ImGui::GetDrawData(), target, true)) {
    error_ = renderer_->error();
    return false;
  }
  return true;
}

void EditorView::shutdown() {
  if (!context_) return;
  ImGui::SetCurrentContext(context_);
  ui_.reset();
  if (renderer_) renderer_->shutdown();
  renderer_.reset();
  ImGui::DestroyContext(context_);
  context_ = nullptr;
}

bool EditorView::wants_mouse() const { return context_ && (ImGui::GetIO().WantCaptureMouse || !ui_->view_hovered()); }
bool EditorView::wants_text() const { return context_ && ImGui::GetIO().WantTextInput; }

}  // namespace prism::viewer
