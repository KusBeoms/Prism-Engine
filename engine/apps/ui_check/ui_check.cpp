#include "ui_check.hpp"

#include <imgui.h>

#include <cmath>
#include <cstdio>
#include <memory>

#include "prism/ui/imgui_renderer.hpp"

namespace prism::ui_check {
namespace {

std::unique_ptr<ui::ImGuiRenderer> g_renderer;
ImGuiContext* g_context = nullptr;

constexpr ImGuiWindowFlags kPlain = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoFocusOnAppearing;

void window(const char* name, ImVec2 pos, ImVec2 size, ImVec4 bg) {
  ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
  ImGui::SetNextWindowSize(size, ImGuiCond_Always);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, bg);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::Begin(name, nullptr, kPlain);
}

void end_window() {
  ImGui::End();
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor();
}

}  // namespace

gpu::TextureHandle draw(gpu::Device& device, std::string* error) {
  auto fail = [&](std::string why) {
    if (error) *error = std::move(why) + " (" + device.last_error() + ")";
    return gpu::TextureHandle{};
  };
  // 앱이 그린 텍스처 하나: 초록으로 지운 32x32 (뷰포트 그림 자리)
  gpu::TextureHandle viewport = device.create_texture({32, 32, gpu::Format::RGBA8Unorm});
  if (!viewport.id) return fail("뷰포트 텍스처");
  gpu::PassDesc green;
  green.color = viewport;
  green.clear[0] = 0, green.clear[1] = 1, green.clear[2] = 0, green.clear[3] = 1;
  device.render(green, {});

  gpu::TextureHandle target = device.create_texture({kWidth, kHeight, gpu::Format::RGBA8Unorm});
  if (!target.id) return fail("타깃");
  // 먼저 바탕색으로 지운다. UI는 그 위에 겹쳐 그린다(load).
  gpu::PassDesc bg;
  bg.color = target;
  bg.clear[0] = 0.1f, bg.clear[1] = 0.2f, bg.clear[2] = 0.3f, bg.clear[3] = 1;
  device.render(bg, {});

  IMGUI_CHECKVERSION();
  g_context = ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.LogFilename = nullptr;
  ui::add_default_font(io.Fonts);
  g_renderer = std::make_unique<ui::ImGuiRenderer>();
  if (!g_renderer->init(device)) return fail("그리개: " + g_renderer->error());

  io.DisplaySize = ImVec2(float(kWidth), float(kHeight));
  io.DisplayFramebufferScale = ImVec2(1, 1);
  for (int frame = 0; frame < 3; ++frame) {
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
    // 빨강 창 위에 반투명 파랑 창이 겹친다.
    window("A", ImVec2(10, 10), ImVec2(100, 80), ImVec4(1, 0, 0, 1));
    ImGui::TextUnformatted("Prism UI");
    end_window();
    window("B", ImVec2(60, 40), ImVec2(100, 80), ImVec4(0, 0, 1, 0.5f));
    end_window();
    // 뷰포트 텍스처를 그대로 보여 준다(40x40, 창 안쪽 여백 8 뒤)
    window("C", ImVec2(200, 20), ImVec2(100, 100), ImVec4(0, 0, 0, 0));
    ImGui::Image(ui::to_imgui(viewport), ImVec2(40, 40));
    end_window();
    // 잘라내기: 큰 노란 사각형을 (150,150)-(170,170)로 자른다.
    ImDrawList* fg = ImGui::GetForegroundDrawList();
    fg->PushClipRect(ImVec2(150, 150), ImVec2(170, 170));
    fg->AddRectFilled(ImVec2(100, 100), ImVec2(300, 190), IM_COL32(255, 255, 0, 255));
    fg->PopClipRect();
    ImGui::Render();
    if (frame == 2 && !g_renderer->render(ImGui::GetDrawData(), target, /*load=*/true))
      return fail("UI 그리기: " + g_renderer->error());
  }
  if (g_renderer->last_draws() == 0) return fail("UI 그리기가 하나도 없음");
  if (error && !g_renderer->error().empty()) *error = g_renderer->error();
  return target;
}

void shutdown() {
  if (g_renderer) g_renderer->shutdown();
  g_renderer.reset();
  if (g_context) ImGui::DestroyContext(g_context);
  g_context = nullptr;
}

std::string check(std::span<const uint8_t> rgba, uint32_t width, uint32_t height) {
  if (rgba.size() < size_t(width) * height * 4) return "픽셀이 모자람";
  auto px = [&](uint32_t x, uint32_t y) { return rgba.data() + (size_t(y) * width + x) * 4; };
  auto near = [&](uint32_t x, uint32_t y, int r, int g, int b, int tol, const char* what) -> std::string {
    const uint8_t* p = px(x, y);
    if (std::abs(p[0] - r) > tol || std::abs(p[1] - g) > tol || std::abs(p[2] - b) > tol) {
      char buf[160];
      std::snprintf(buf, sizeof buf, "%s (%u,%u): (%d,%d,%d), 기대 (%d,%d,%d)", what, x, y, p[0], p[1], p[2], r, g, b);
      return buf;
    }
    return {};
  };
  std::string why;
  if (!(why = near(2, 2, 26, 51, 77, 3, "바탕(UI 밖)")).empty()) return why;
  if (!(why = near(15, 80, 255, 0, 0, 3, "빨강 창")).empty()) return why;
  if (!(why = near(100, 80, 128, 0, 128, 6, "빨강 위 반투명 파랑")).empty()) return why;
  if (!(why = near(150, 110, 13, 25, 166, 6, "바탕 위 반투명 파랑")).empty()) return why;
  if (!(why = near(228, 48, 0, 255, 0, 3, "뷰포트 텍스처")).empty()) return why;
  if (!(why = near(160, 160, 255, 255, 0, 3, "잘라낸 안쪽")).empty()) return why;
  if (!(why = near(175, 160, 26, 51, 77, 3, "잘라낸 바깥")).empty()) return why;
  if (!(why = near(145, 175, 26, 51, 77, 3, "잘라낸 바깥(왼쪽 아래)")).empty()) return why;
  // 글자: 빨강 창 첫 줄(18..80, 18..32)에 흰색에 가까운 픽셀이 있어야 한다.
  int text = 0;
  for (uint32_t y = 16; y < 34; ++y)
    for (uint32_t x = 16; x < 100; ++x) {
      const uint8_t* p = px(x, y);
      if (p[1] > 120 && p[2] > 120) ++text;
    }
  if (text < 20) return "글자가 안 보임 (흰 픽셀 " + std::to_string(text) + "개)";
  return {};
}

}  // namespace prism::ui_check
