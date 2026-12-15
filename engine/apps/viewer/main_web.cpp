// 웹 뷰어: 브라우저 캔버스(#canvas)에 창 뷰어와 같은 도시를 WebGPU로 그린다.
//   왼쪽 끌기: 돌리기, 오른쪽(또는 가운데) 끌기: 옮기기, 휠: 확대·축소, F: 처음 자리.
// 카메라 명령(viewer.camera.*, viewer.stats)은 prism_command_call로 JS에 내보낸다.
// TS 에디터와 MCP는 editor/native-bridge.ts로 그 명령을 부른다.
// 검사: 페이지가 --check 인자를 주면 30프레임 뒤 마지막 그림을 읽어 prism_check_result()에 JSON을 낸다.
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "city_renderer.hpp"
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
  uint32_t validation_errors = 0;
  bool check = false;
  bool checking = false;  // 픽셀 읽기를 기다리는 중
  bool stopped = false;
  std::string result;     // 비어 있으면 검사가 아직 안 끝남
};

App* g_app = nullptr;

void finish(const std::string& why, int coverage) {
  App& a = *g_app;
  std::string reason = why;
  if (reason.empty() && a.validation_errors > 0)
    reason = "WebGPU 검증 오류 " + std::to_string(a.validation_errors) + "개";
  a.result = std::string("{\"ok\":") + (reason.empty() ? "true" : "false") + ",\"why\":" + prism::json_quote(reason) +
             ",\"adapter\":" + prism::json_quote(a.state.adapter) + ",\"width\":" + std::to_string(a.state.width) +
             ",\"height\":" + std::to_string(a.state.height) + ",\"coverage\":" + std::to_string(coverage) +
             ",\"validation_errors\":" + std::to_string(a.validation_errors) + "}";
  std::printf("결과: %s\n", a.result.c_str());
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
    const int pct = prism::scene::covered_percent(rgba);
    std::printf("마지막 프레임 %ux%u, 도시가 덮은 비율 %d%%\n", a.targets.width, a.targets.height, pct);
    finish(pct < 40 ? "도시가 거의 안 보임" : "", pct);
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
  a.city.draw(*a.device, a.targets.color, a.targets.depth, a.targets.width, a.targets.height, a.state.orbit.camera());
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

EM_BOOL on_mouse_move(int, const EmscriptenMouseEvent* e, void*) {
  App& a = *g_app;
  if (e->buttons & 1) a.state.orbit.orbit(double(e->movementX), double(e->movementY));
  else if (e->buttons & (2 | 4)) a.state.orbit.pan(double(e->movementX), double(e->movementY), a.state.height ? double(a.state.height) : 1.0);
  return e->buttons ? EM_TRUE : EM_FALSE;
}

EM_BOOL on_wheel(int, const EmscriptenWheelEvent* e, void*) {
  // 픽셀 단위면 100픽셀을 한 눈금으로 친다. 아래로 굴리면 멀어진다.
  const double steps = e->deltaMode == DOM_DELTA_PIXEL ? e->deltaY / 100.0 : e->deltaY;
  g_app->state.orbit.zoom(-steps);
  return EM_TRUE;
}

EM_BOOL on_key(int, const EmscriptenKeyboardEvent* e, void*) {
  if (std::strcmp(e->key, "f") == 0 || std::strcmp(e->key, "F") == 0) {
    g_app->state.orbit = prism::scene::OrbitCamera{};
    return EM_TRUE;
  }
  return EM_FALSE;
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
        emscripten_set_mousemove_callback(kCanvas, nullptr, EM_TRUE, on_mouse_move);
        emscripten_set_wheel_callback(kCanvas, nullptr, EM_TRUE, on_wheel);
        emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, on_key);
        emscripten_request_animation_frame_loop(frame, nullptr);
      });
  return 0;  // 런타임은 살아 있고 콜백이 이어서 돈다
}
