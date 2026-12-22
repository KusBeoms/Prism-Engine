// 화면 글꼴: 쓰려고 했지만 글꼴에 없는 글자를 모으는지 본다 (글꼴 없는 웹 판은 한글이 "??"로 보인다)
#include <imgui.h>

#include <string>

#include "check.hpp"
#include "prism/ui/imgui_renderer.hpp"

#if IMGUI_VERSION_NUM >= 19200
TEST_CASE("화면 글꼴: 글꼴에 없는 글자를 겹치지 않게 차례로 알려 준다") {
  ImGuiContext* before = ImGui::GetCurrentContext();
  ImGuiContext* ctx = ImGui::CreateContext();
  ImGui::SetCurrentContext(ctx);
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = {640, 480};
  io.DeltaTime = 1.0f / 60.0f;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  CHECK_EQ(prism::ui::load_fonts(io, 15.0f, {}), std::string(""));  // 기본 글꼴은 영문만 있다

  auto draw = [](const char* text) {
    ImGui::NewFrame();
    ImGui::GetForegroundDrawList()->AddText({10, 10}, IM_COL32_WHITE, text);
    ImGui::Render();
  };
  draw("1.00 m");
  CHECK_EQ(prism::ui::missing_glyphs(*io.Fonts), std::string(""));
  draw("로가 1.00 m 가로");
  CHECK_EQ(prism::ui::missing_glyphs(*io.Fonts), std::string("가로"));

  for (ImTextureData* t : ImGui::GetPlatformIO().Textures) t->SetStatus(ImTextureStatus_Destroyed);
  ImGui::DestroyContext(ctx);
  ImGui::SetCurrentContext(before);
}
#endif
