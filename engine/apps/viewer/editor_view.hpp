// 뷰어의 에디터 화면 층: ImGui 컨텍스트, 글꼴, RHI 그리개, EditorUi를 묶는다.
// 네이티브(SDL3)와 웹(캔버스)이 같은 코드를 쓴다. 앱은 입력만 ImGuiIO에 넣고
// begin_frame → (도시 그리기) → render 순서로 부른다.
#pragma once

#include <memory>
#include <string>

#include "prism/editor/editor.hpp"
#include "prism/gpu/device.hpp"
#include "prism/ui/editor_ui.hpp"
#include "prism/ui/imgui_renderer.hpp"

namespace prism::viewer {

class EditorView {
public:
  EditorView() = default;
  ~EditorView();
  EditorView(const EditorView&) = delete;
  EditorView& operator=(const EditorView&) = delete;

  // ImGui 컨텍스트를 만들고 글꼴·그리개를 준비한다. font_paths가 비면 운영체제 기본 글꼴을 찾는다.
  bool init(gpu::Device& device, editor::Editor& editor, std::string* error = nullptr);
  // 창의 논리 크기, 픽셀 비율, 지난 프레임부터 흐른 시간(초). 이 안에서 NewFrame과 UI 그리기를 한다.
  void begin_frame(float width, float height, float pixel_ratio, float dt);
  // UI를 target 위에 겹쳐 그린다 (target 크기는 width×pixel_ratio).
  bool render(gpu::TextureHandle target);
  void shutdown();

  ui::EditorUi& ui() { return *ui_; }
  // 마우스·키보드를 UI가 쓰는지 (아니면 카메라가 받는다)
  bool wants_mouse() const;
  bool wants_text() const;
  const std::string& font() const { return font_; }
  const std::string& error() const { return error_; }

private:
  ImGuiContext* context_ = nullptr;
  std::unique_ptr<ui::ImGuiRenderer> renderer_;
  std::unique_ptr<ui::EditorUi> ui_;
  std::string font_;
  std::string error_;
};

}  // namespace prism::viewer
