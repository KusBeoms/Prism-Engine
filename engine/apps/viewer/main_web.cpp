// 웹 뷰어: 브라우저 캔버스(#canvas)에 창 뷰어와 같은 도시와 에디터 화면(ImGui 패널)을 WebGPU로 그린다.
//   3D 뷰에서 왼쪽 끌기: 돌리기, 오른쪽(또는 가운데) 끌기: 옮기기, 휠: 확대·축소, F: 처음 자리.
//   패널 위의 마우스·키보드는 에디터가 받는다. 맥의 Cmd는 Ctrl로 넣는다.
// 카메라 명령(viewer.camera.*, viewer.stats)은 prism_command_call로 JS에 내보낸다.
// TS 에디터와 MCP는 editor/native-bridge.ts로 그 명령을 부른다.
// 검사: 페이지가 --check 인자를 주면 30프레임 뒤 마지막 그림을 읽어 prism_check_result()에 JSON을 낸다.
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "image.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace {

constexpr const char* kCanvas = "#canvas";
constexpr int kCheckFrames = 30;

struct App {
  prism::Kernel kernel;
  prism::viewer::ViewerState state;
  // 에디터 코어: TS 에디터와 MCP 다리의 호출이 C++ 실행 취소 기록·MCP 규칙을 지난다.
  prism::editor::Editor editor{kernel};
  std::unique_ptr<prism::gpu::Device> device;
  prism::scene::CityRenderer city;
  prism::scene::RenderTargets targets;
  std::unique_ptr<prism::viewer::EditorView> view;
  bool camera_drag = false;  // 3D 뷰에서 시작한 끌기만 카메라가 받는다
  double last_ms = 0;
  float dpr = 1.0f;
  uint32_t validation_errors = 0;
  bool check = false;
  bool checking = false;  // 픽셀 읽기를 기다리는 중
  bool stopped = false;
  std::string result;     // 비어 있으면 검사가 아직 안 끝남
};

App* g_app = nullptr;

void finish(const std::string& why, int coverage, int panel = 0) {
  App& a = *g_app;
  std::string reason = why;
  if (reason.empty() && a.validation_errors > 0)
    reason = "WebGPU 검증 오류 " + std::to_string(a.validation_errors) + "개";
  a.result = std::string("{\"ok\":") + (reason.empty() ? "true" : "false") + ",\"why\":" + prism::json_quote(reason) +
             ",\"adapter\":" + prism::json_quote(a.state.adapter) + ",\"width\":" + std::to_string(a.state.width) +
             ",\"height\":" + std::to_string(a.state.height) + ",\"coverage\":" + std::to_string(coverage) +
             ",\"panel\":" + std::to_string(panel) + ",\"ui_font\":" + prism::json_quote(a.view ? a.view->font() : "") +
             ",\"validation_errors\":" + std::to_string(a.validation_errors) + "}";
  std::printf("결과: %s\n", a.result.c_str());
}

// 사각형(픽셀) 안에서 조건에 맞는 픽셀 비율(%)
template <class F>
int percent_in(std::span<const uint8_t> rgba, uint32_t w, uint32_t h, int x0, int y0, int x1, int y1, F pred) {
  x0 = std::clamp(x0, 0, int(w)); x1 = std::clamp(x1, 0, int(w));
  y0 = std::clamp(y0, 0, int(h)); y1 = std::clamp(y1, 0, int(h));
  int hit = 0, total = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const size_t i = (size_t(y) * w + size_t(x)) * 4;
      hit += pred(rgba[i], rgba[i + 1], rgba[i + 2]) ? 1 : 0;
      ++total;
    }
  return total ? hit * 100 / total : 0;
}

void check_last_frame() {
  App& a = *g_app;
  a.checking = true;
  a.device->read_texture(a.targets.color, [](bool ok, std::span<const uint8_t> rgba) {
    App& a = *g_app;
    if (!ok) {
      finish("픽셀 읽기 실패: " + a.device->last_error(), 0);
      return;
    }
    prism::image::write_png("/out.png", rgba, a.targets.width, a.targets.height);
    // 3D 뷰 자리에서는 도시가, 왼쪽 아래 패널 자리에서는 어두운 에디터 패널이 보여야 한다
    const auto r = a.view->ui().view();
    const float k = a.dpr;
    const uint32_t tw = a.targets.width, th = a.targets.height;
    auto sky = [](uint8_t cr, uint8_t cg, uint8_t cb) {
      auto close_to = [](uint8_t c, float f) { return std::abs(int(c) - int(f * 255.0f + 0.5f)) <= 3; };
      return close_to(cr, prism::scene::kSkyClear[0]) && close_to(cg, prism::scene::kSkyClear[1]) &&
             close_to(cb, prism::scene::kSkyClear[2]);
    };
    auto dark = [](uint8_t cr, uint8_t cg, uint8_t cb) { return cr < 60 && cg < 60 && cb < 70; };
    const int pct = 100 - percent_in(rgba, tw, th, int(r.x * k), int(r.y * k), int((r.x + r.w) * k),
                                     int((r.y + r.h) * k), sky);
    const int panel = percent_in(rgba, tw, th, int(10 * k), int((r.y + r.h * 0.7f) * k), int(200 * k),
                                 int((r.y + r.h * 0.9f) * k), dark);
    std::printf("마지막 프레임 %ux%u, 3D 뷰 (%.0f,%.0f %.0fx%.0f)를 도시가 덮은 비율 %d%%, 왼쪽 패널 %d%%\n", tw, th, r.x,
                r.y, r.w, r.h, pct, panel);
    finish(pct < 40 ? "도시가 거의 안 보임" : panel < 70 ? "에디터 패널이 안 보임" : "", pct, panel);
  });
}

EM_BOOL frame(double, void*) {
  App& a = *g_app;
  if (a.stopped) return EM_FALSE;
  // 캔버스의 CSS 크기 × 기기 픽셀 비율만큼 그린다(레티나에서도 또렷하게).
  double css_w = 0, css_h = 0;
  emscripten_get_element_css_size(kCanvas, &css_w, &css_h);
  const double dpr = emscripten_get_device_pixel_ratio();
  const int w = int(std::lround(css_w * dpr)), h = int(std::lround(css_h * dpr));
  if (w <= 0 || h <= 0) return EM_TRUE;  // 숨어 있다
  int cur_w = 0, cur_h = 0;
  emscripten_get_canvas_element_size(kCanvas, &cur_w, &cur_h);
  if (cur_w != w || cur_h != h) emscripten_set_canvas_element_size(kCanvas, w, h);

  if (!a.targets.ensure(*a.device, uint32_t(w), uint32_t(h))) {
    a.stopped = true;
    if (a.check) finish("타깃을 만들지 못함: " + a.device->last_error(), 0);
    return EM_FALSE;
  }
  const double now = emscripten_get_now();
  const float dt = a.last_ms > 0 ? float((now - a.last_ms) / 1000.0) : 1.0f / 60.0f;
  a.last_ms = now;
  a.editor.view().frame_ms = double(dt) * 1000.0;
  a.dpr = float(dpr);
  a.view->begin_frame(float(css_w), float(css_h), float(dpr), dt);
  a.city.draw(*a.device, a.targets.color, a.targets.depth, a.targets.width, a.targets.height, a.state.orbit.camera());
  if (!a.view->render(a.targets.color)) {
    std::fprintf(stderr, "UI 그리기 실패: %s\n", a.view->error().c_str());
    a.stopped = true;
    if (a.check) finish("UI 그리기 실패: " + a.view->error(), 0);
    return EM_FALSE;
  }
  if (!a.device->present(a.targets.color, a.targets.width, a.targets.height)) {
    std::fprintf(stderr, "캔버스에 보이기 실패: %s\n", a.device->last_error().c_str());
    a.stopped = true;
    if (a.check) finish("캔버스에 보이기 실패: " + a.device->last_error(), 0);
    return EM_FALSE;
  }
  a.state.width = a.targets.width;
  a.state.height = a.targets.height;
  ++a.state.frames;
  a.kernel.frame();
  if (a.check && !a.checking) {
    if (a.state.frames < uint64_t(kCheckFrames)) a.state.orbit.orbit(3.0, 0.0);
    else check_last_frame();
  }
  return EM_TRUE;
}

// KeyboardEvent.code → ImGuiKey (자판 배치와 상관없는 물리 키)
ImGuiKey key_of(const char* code) {
  const std::string c = code;
  if (c.size() == 4 && c.compare(0, 3, "Key") == 0 && c[3] >= 'A' && c[3] <= 'Z') return ImGuiKey(ImGuiKey_A + (c[3] - 'A'));
  if (c.size() == 6 && c.compare(0, 5, "Digit") == 0 && c[5] >= '0' && c[5] <= '9')
    return ImGuiKey(ImGuiKey_0 + (c[5] - '0'));
  if (c.size() >= 2 && c[0] == 'F' && c.size() <= 3) {
    const int n = std::atoi(c.c_str() + 1);
    if (n >= 1 && n <= 12) return ImGuiKey(ImGuiKey_F1 + (n - 1));
  }
  static const struct { const char* code; ImGuiKey key; } table[] = {
      {"Tab", ImGuiKey_Tab}, {"ArrowLeft", ImGuiKey_LeftArrow}, {"ArrowRight", ImGuiKey_RightArrow},
      {"ArrowUp", ImGuiKey_UpArrow}, {"ArrowDown", ImGuiKey_DownArrow}, {"PageUp", ImGuiKey_PageUp},
      {"PageDown", ImGuiKey_PageDown}, {"Home", ImGuiKey_Home}, {"End", ImGuiKey_End}, {"Insert", ImGuiKey_Insert},
      {"Delete", ImGuiKey_Delete}, {"Backspace", ImGuiKey_Backspace}, {"Space", ImGuiKey_Space},
      {"Enter", ImGuiKey_Enter}, {"NumpadEnter", ImGuiKey_KeypadEnter}, {"Escape", ImGuiKey_Escape},
      {"Quote", ImGuiKey_Apostrophe}, {"Comma", ImGuiKey_Comma}, {"Minus", ImGuiKey_Minus}, {"Period", ImGuiKey_Period},
      {"Slash", ImGuiKey_Slash}, {"Semicolon", ImGuiKey_Semicolon}, {"Equal", ImGuiKey_Equal},
      {"BracketLeft", ImGuiKey_LeftBracket}, {"Backslash", ImGuiKey_Backslash}, {"BracketRight", ImGuiKey_RightBracket},
      {"Backquote", ImGuiKey_GraveAccent}, {"ControlLeft", ImGuiKey_LeftCtrl}, {"ControlRight", ImGuiKey_RightCtrl},
      {"MetaLeft", ImGuiKey_LeftCtrl}, {"MetaRight", ImGuiKey_RightCtrl}, {"ShiftLeft", ImGuiKey_LeftShift},
      {"ShiftRight", ImGuiKey_RightShift}, {"AltLeft", ImGuiKey_LeftAlt}, {"AltRight", ImGuiKey_RightAlt}};
  for (const auto& t : table)
    if (c == t.code) return t.key;
  return ImGuiKey_None;
}

void mods_of(bool ctrl, bool shift, bool alt, bool meta) {
  ImGuiIO& io = ImGui::GetIO();
  io.AddKeyEvent(ImGuiMod_Ctrl, ctrl || meta);  // 맥의 Cmd도 Ctrl로: 에디터 단축키 "Ctrl+Z"가 Cmd+Z가 된다
  io.AddKeyEvent(ImGuiMod_Shift, shift);
  io.AddKeyEvent(ImGuiMod_Alt, alt);
}

// "a", "ㅎ" 처럼 글자 하나인지 ("Shift", "Enter" 같은 이름은 아니다)
bool single_utf8_char(const char* s) {
  const size_t len = std::strlen(s);
  if (len == 0) return false;
  const auto lead = static_cast<unsigned char>(s[0]);
  const size_t want = lead < 0x80 ? 1 : lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 0;
  return want == len && (len > 1 || lead >= 0x20);
}

int imgui_button(unsigned short b) { return b == 0 ? 0 : b == 2 ? 1 : b == 1 ? 2 : -1; }

EM_BOOL on_mouse_move(int, const EmscriptenMouseEvent* e, void*) {
  App& a = *g_app;
  ImGui::GetIO().AddMousePosEvent(float(e->clientX), float(e->clientY));
  if (!a.camera_drag) return EM_FALSE;
  if (e->buttons & 1) a.state.orbit.orbit(double(e->movementX), double(e->movementY));
  else if (e->buttons & (2 | 4)) a.state.orbit.pan(double(e->movementX), double(e->movementY), a.state.height ? double(a.state.height) / a.dpr : 1.0);
  return EM_TRUE;
}

EM_BOOL on_mouse_button(int type, const EmscriptenMouseEvent* e, void*) {
  App& a = *g_app;
  ImGuiIO& io = ImGui::GetIO();
  io.AddMousePosEvent(float(e->clientX), float(e->clientY));
  mods_of(e->ctrlKey, e->shiftKey, e->altKey, e->metaKey);
  const bool down = type == EMSCRIPTEN_EVENT_MOUSEDOWN;
  if (down && !a.view->wants_mouse()) a.camera_drag = true;
  if (const int b = imgui_button(e->button); b >= 0) io.AddMouseButtonEvent(b, down);
  if (!down && e->buttons == 0) a.camera_drag = false;
  return EM_TRUE;
}

EM_BOOL on_wheel(int, const EmscriptenWheelEvent* e, void*) {
  App& a = *g_app;
  // 픽셀 단위면 100픽셀을 한 눈금으로 친다. 아래로 굴리면 멀어진다.
  const double steps = e->deltaMode == DOM_DELTA_PIXEL ? e->deltaY / 100.0 : e->deltaY;
  const double side = e->deltaMode == DOM_DELTA_PIXEL ? e->deltaX / 100.0 : e->deltaX;
  if (a.view->wants_mouse()) ImGui::GetIO().AddMouseWheelEvent(float(-side), float(-steps));
  else a.state.orbit.zoom(-steps);
  return EM_TRUE;
}

// 브라우저가 꼭 받아야 하는 키(새로 고침, 개발자 도구, 탭·창)는 막지 않는다
bool browser_key(const EmscriptenKeyboardEvent* e) {
  const std::string c = e->code;
  if (c == "F5" || c == "F11" || c == "F12") return true;
  if (e->ctrlKey || e->metaKey) {
    if (c == "KeyR" || c == "KeyT" || c == "KeyN" || c == "KeyW" || c == "KeyQ" || c == "KeyL" || c == "Tab") return true;
    if (e->shiftKey && (c == "KeyI" || c == "KeyJ")) return true;
    if (e->altKey && c == "KeyI") return true;
  }
  return false;
}

EM_BOOL on_key(int type, const EmscriptenKeyboardEvent* e, void*) {
  App& a = *g_app;
  ImGuiIO& io = ImGui::GetIO();
  const bool down = type == EMSCRIPTEN_EVENT_KEYDOWN;
  mods_of(e->ctrlKey, e->shiftKey, e->altKey, e->metaKey);
  if (const ImGuiKey k = key_of(e->code); k != ImGuiKey_None) io.AddKeyEvent(k, down);
  if (down) {
    // 글자: key가 글자 하나(여러 바이트 UTF-8 포함)면 넣는다. Ctrl·Cmd와 함께면 단축키라 넣지 않는다.
    const bool one_char = single_utf8_char(e->key);
    if (one_char && !e->ctrlKey && !e->metaKey) io.AddInputCharactersUTF8(e->key);
    // F: 카메라 처음 자리. 글자 칸에 있거나 키맵이 F를 쓰면 에디터에 맡긴다.
    if (std::strcmp(e->code, "KeyF") == 0 && !e->ctrlKey && !e->metaKey && !e->altKey && !a.view->wants_text() &&
        a.editor.command_for_key("F").empty())
      a.state.orbit = prism::scene::OrbitCamera{};
  }
  return browser_key(e) ? EM_FALSE : EM_TRUE;
}

}  // namespace

extern "C" EMSCRIPTEN_KEEPALIVE const char* prism_check_result() { return g_app ? g_app->result.c_str() : ""; }

int main(int argc, char** argv) {
  using namespace prism;
  g_app = new App;  // 페이지가 살아 있는 동안 남는다
  for (int i = 1; i < argc; ++i)
    if (std::strcmp(argv[i], "--check") == 0) g_app->check = true;
  g_app->state.backend = "webgpu";
  g_app->state.city = &g_app->city;
  viewer::register_commands(g_app->kernel, g_app->state);
  std::string plugin_error;
  if (!g_app->kernel.plugins().add_builtin(&plugin_error) || !g_app->kernel.plugins().start(&plugin_error))
    std::fprintf(stderr, "플러그인: %s\n", plugin_error.c_str());

  gpu::SurfaceDesc surface;
  surface.canvas_selector = kCanvas;
  gpu::create_webgpu_device(
      {.validation = true, .validation_error_sink = &g_app->validation_errors, .surface = &surface},
      [](std::unique_ptr<gpu::Device> device, std::string error) {
        App& a = *g_app;
        if (!device) {
          finish("WebGPU 장치를 만들지 못함: " + error, 0);
          return;
        }
        a.device = std::move(device);
        a.state.adapter = a.device->info().adapter;
        std::printf("장치: %s (%s)\n", a.state.adapter.c_str(), a.device->info().driver.c_str());
        if (!a.city.init(*a.device, &error)) {
          finish("도시 준비 실패: " + error, 0);
          return;
        }
        std::printf("도시: 삼각형 %zu개, 건물 %d, 소품 %d, 나무 %d\n", a.city.mesh().triangles.size() / 3,
                    a.city.mesh().buildings, a.city.mesh().props, a.city.mesh().trees);
        a.view = std::make_unique<viewer::EditorView>();
        if (!a.view->init(*a.device, a.editor, &error)) {
          finish("에디터 화면 준비 실패: " + error, 0);
          return;
        }
        std::printf("UI 글꼴: %s\n", a.view->font().empty() ? "(기본 글꼴, 한글 없음)" : a.view->font().c_str());
        emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, on_mouse_move);
        emscripten_set_mousedown_callback(kCanvas, nullptr, EM_TRUE, on_mouse_button);
        emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, on_mouse_button);
        emscripten_set_wheel_callback(kCanvas, nullptr, EM_TRUE, on_wheel);
        emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, on_key);
        emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, on_key);
        emscripten_request_animation_frame_loop(frame, nullptr);
      });
  return 0;  // 런타임은 살아 있고 콜백이 이어서 돈다
}
