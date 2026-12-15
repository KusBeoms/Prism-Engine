// prism_viewer: SDL3 창에 표본 도시를 그린다. 마우스로 둘러본다.
//   왼쪽 끌기: 돌리기, 오른쪽(또는 가운데) 끌기: 옮기기, 휠: 확대·축소, F: 처음 자리, Esc: 끝.
// 검사용: prism_viewer --frames N [--png 출력.png]
//   N 프레임을 그리고 끝낸다. 마지막 프레임을 읽어 도시가 그려졌는지 보고, 검증 오류가 있으면 실패한다.
// 종료 코드: 0 통과, 1 실패, 2 창이나 Vulkan 장치를 못 만듦(테스트는 건너뜀).
//   PRISM_REQUIRE_WINDOW가 있으면(CI) 창이나 장치를 못 만들어도 1로 실패한다.
#include <vulkan/vulkan.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "city_renderer.hpp"
#include "image.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace {

struct Args {
  int frames = 0;  // 0이면 창을 닫을 때까지
  std::string png;
};

Args parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    std::string s = argv[i];
    if (s == "--frames" && i + 1 < argc) a.frames = std::atoi(argv[++i]);
    else if (s == "--png" && i + 1 < argc) a.png = argv[++i];
  }
  return a;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace prism;
  const Args args = parse(argc, argv);
  const int kSkip = std::getenv("PRISM_REQUIRE_WINDOW") ? 1 : 2;
  SDL_SetAppMetadata("Prism Engine Viewer", "0.1", "dev.prism.viewer");
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "SDL_Init 실패: %s\n", SDL_GetError());
    return kSkip;
  }
  SDL_Window* window = SDL_CreateWindow("Prism Engine", 1280, 800,
                                        SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!window) {
    std::fprintf(stderr, "창을 만들지 못함: %s\n", SDL_GetError());
    SDL_Quit();
    return kSkip;
  }
  std::printf("SDL 영상 드라이버: %s\n", SDL_GetCurrentVideoDriver());

  gpu::SurfaceDesc surface;
  Uint32 ext_count = 0;
  const char* const* exts = SDL_Vulkan_GetInstanceExtensions(&ext_count);
  if (exts) surface.instance_extensions.assign(exts, exts + ext_count);
  surface.create_surface = [window](void* instance) -> uint64_t {
    VkSurfaceKHR s = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(window, static_cast<VkInstance>(instance), nullptr, &s)) {
      std::fprintf(stderr, "SDL_Vulkan_CreateSurface: %s\n", SDL_GetError());
      return 0;
    }
    uint64_t raw = 0;
    std::memcpy(&raw, &s, sizeof s);
    return raw;
  };

  uint32_t validation_errors = 0;
  std::string error;
  auto device = gpu::create_vulkan_device(
      {.validation = true, .validation_error_sink = &validation_errors, .surface = &surface}, &error);
  if (!device) {
    std::fprintf(stderr, "Vulkan 장치를 만들지 못함: %s\n", error.c_str());
    SDL_DestroyWindow(window);
    SDL_Quit();
    return kSkip;
  }
  const auto info = device->info();
  std::printf("장치: %s (%s), 검증 레이어 %s\n", info.adapter.c_str(), info.driver.c_str(),
              info.validation ? "켜짐" : "없음");
  if (!info.validation && std::getenv("PRISM_REQUIRE_VALIDATION")) {
    std::fprintf(stderr, "검증 레이어가 없다\n");
    return 1;
  }

  scene::CityRenderer city;
  if (!city.init(*device, &error)) {
    std::fprintf(stderr, "도시 준비 실패: %s\n", error.c_str());
    return 1;
  }
  std::printf("도시: 삼각형 %zu개, 건물 %d, 소품 %d, 나무 %d\n", city.mesh().triangles.size() / 3,
              city.mesh().buildings, city.mesh().props, city.mesh().trees);

  // 카메라는 명령으로도 움직인다: TS 에디터와 MCP가 prism_command_call로 viewer.camera.* 를 부른다.
  Kernel kernel;
  viewer::ViewerState state;
  state.city = &city;
  state.backend = "vulkan";
  state.adapter = info.adapter;
  viewer::register_commands(kernel, state);
  // 에디터 코어: 모든 명령 호출이 실행 취소 기록·MCP 규칙·인자 검사를 지난다.
  editor::Editor editor(kernel);
  scene::OrbitCamera& orbit = state.orbit;
  scene::RenderTargets targets;
  bool running = true, ok = true;
  int frame = 0;
  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      switch (e.type) {
        case SDL_EVENT_QUIT: running = false; break;
        case SDL_EVENT_KEY_DOWN:
          if (e.key.key == SDLK_ESCAPE) running = false;
          if (e.key.key == SDLK_F) orbit = scene::OrbitCamera{};
          break;
        case SDL_EVENT_MOUSE_MOTION: {
          int ww = 0, wh = 0;
          SDL_GetWindowSize(window, &ww, &wh);
          if (e.motion.state & SDL_BUTTON_LMASK) orbit.orbit(e.motion.xrel, e.motion.yrel);
          else if (e.motion.state & (SDL_BUTTON_RMASK | SDL_BUTTON_MMASK)) orbit.pan(e.motion.xrel, e.motion.yrel, wh);
          break;
        }
        case SDL_EVENT_MOUSE_WHEEL: orbit.zoom(e.wheel.y); break;
        default: break;
      }
    }
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    if (w <= 0 || h <= 0) {
      SDL_Delay(16);  // 접혀 있다
      continue;
    }
    if (!targets.ensure(*device, uint32_t(w), uint32_t(h))) {
      std::fprintf(stderr, "타깃을 만들지 못함: %s\n", device->last_error().c_str());
      ok = false;
      break;
    }
    city.draw(*device, targets.color, targets.depth, targets.width, targets.height, orbit.camera());
    if (!device->present(targets.color, targets.width, targets.height)) {
      std::fprintf(stderr, "화면에 보이기 실패: %s\n", device->last_error().c_str());
      ok = false;
      break;
    }
    ++frame;
    state.width = targets.width;
    state.height = targets.height;
    state.frames = uint64_t(frame);
    kernel.frame();
    if (args.frames > 0) {
      orbit.orbit(3.0, 0.0);  // 검사 중에도 카메라가 움직여 매 프레임 다른 그림을 낸다
      if (frame >= args.frames) running = false;
    }
  }

  if (ok && args.frames > 0) {
    device->read_texture(targets.color, [&](bool read_ok, std::span<const uint8_t> rgba) {
      if (!read_ok) {
        std::fprintf(stderr, "픽셀 읽기 실패: %s\n", device->last_error().c_str());
        ok = false;
        return;
      }
      if (!args.png.empty() && !image::write_png(args.png, rgba, targets.width, targets.height))
        std::fprintf(stderr, "PNG 쓰기 실패: %s\n", args.png.c_str());
      const int pct = scene::covered_percent(rgba);
      std::printf("마지막 프레임 %ux%u, 도시가 덮은 비율 %d%%\n", targets.width, targets.height, pct);
      if (pct < 40) {
        std::fprintf(stderr, "도시가 거의 안 보임\n");
        ok = false;
      }
    });
  }
  if (ok && args.frames > 0) {
    // C API로 명령을 불러 본다(웹·TS·MCP가 쓰는 길과 같다).
    char* out = prism_command_call("viewer.stats", "{}");
    std::printf("viewer.stats: %s\n", out ? out : "(null)");
    const bool stats_ok = out && std::strstr(out, "\"ok\":true") &&
                          std::strstr(out, ("\"frames\":" + std::to_string(frame)).c_str());
    prism_string_free(out);
    if (!stats_ok) {
      std::fprintf(stderr, "viewer.stats 결과가 맞지 않음\n");
      ok = false;
    }
  }
  device.reset();
  SDL_DestroyWindow(window);
  SDL_Quit();
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    ok = false;
  }
  if (ok && args.frames > 0) std::printf("뷰어 통과 (%d프레임)\n", frame);
  return ok ? 0 : 1;
}
