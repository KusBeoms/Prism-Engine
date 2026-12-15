// 에디터 화면 파일들이 같이 쓰는 작은 도구 (editor_ui*.cpp 안에서만 쓴다).
#pragma once

#include <imgui.h>

#include <string>

#include "prism/editor/scene.hpp"

namespace prism::ui::uc {

using editor::Json;

// 없거나 다른 꼴이면 빈 목록 (std::get 예외를 피한다)
inline const Json::Array& items(const Json& j) {
  static const Json::Array empty;
  return j.is_arr() ? j.arr() : empty;
}
inline const Json::Object& members(const Json& j) {
  static const Json::Object empty;
  return j.is_obj() ? j.obj() : empty;
}

#if IMGUI_VERSION_NUM >= 19110
inline constexpr ImGuiChildFlags kChildBorder = ImGuiChildFlags_Borders;
#else
inline constexpr ImGuiChildFlags kChildBorder = ImGuiChildFlags_Border;
#endif

inline const ImVec4 kRed{0.95f, 0.35f, 0.35f, 1.0f};
inline const ImVec4 kAmber{0.95f, 0.75f, 0.30f, 1.0f};
inline const ImVec4 kDim{0.55f, 0.55f, 0.60f, 1.0f};
inline const ImVec4 kAi{0.72f, 0.55f, 1.0f, 1.0f};  // AI(MCP)가 한 일의 색
inline const ImVec4 kGreen{0.45f, 0.85f, 0.50f, 1.0f};

// std::string을 직접 고치는 InputText
inline int resize_cb(ImGuiInputTextCallbackData* d) {
  if (d->EventFlag == ImGuiInputTextFlags_CallbackResize) {
    auto* s = static_cast<std::string*>(d->UserData);
    s->resize(size_t(d->BufTextLen));
    d->Buf = s->data();
  }
  return 0;
}
inline bool input_string(const char* id, std::string* s, ImGuiInputTextFlags flags = 0, const char* hint = nullptr) {
  flags |= ImGuiInputTextFlags_CallbackResize;
  if (hint) return ImGui::InputTextWithHint(id, hint, s->data(), s->capacity() + 1, flags, resize_cb, s);
  return ImGui::InputText(id, s->data(), s->capacity() + 1, flags, resize_cb, s);
}

inline void help_marker(const std::string& text) {
  if (text.empty()) return;
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", text.c_str());
}

// ImGui 1.92.8에서 AddRect 인자 순서가 바뀌었다: 테두리 하나는 이것으로
inline void outline(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float thickness = 1.0f) {
  dl->AddLine(a, {b.x, a.y}, col, thickness);
  dl->AddLine({b.x, a.y}, b, col, thickness);
  dl->AddLine(b, {a.x, b.y}, col, thickness);
  dl->AddLine({a.x, b.y}, a, col, thickness);
}

}  // namespace prism::ui::uc
