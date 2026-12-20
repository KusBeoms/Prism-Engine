// prism_app: 빌드한 게임처럼 도는 앱의 시험판 (에디터 재구성 계획서 6단계).
//   백엔드(C++ 엔진)가 SDL3 창에 3D 장면을 Vulkan으로 그리고, 그 위에 투명한 운영체제 웹뷰가 2D 화면(HTML·CSS·JS)을
//   겹친다. 화면은 앱 이름 창 하나로 보인다. 페이지는 window.prism.call(명령, 인자)로 엔진 명령을 부르고,
//   window.prism.on("frame", fn)으로 프레임 정보를 받는다. 3D 프레임은 페이지를 거치지 않는다.
//   웹뷰는 지금 맥만 있다. 다른 운영체제에서는 3D 화면만 뜨고 이유를 알린다.
//   2D 화면 목록은 ui 플러그인(ui.screen.*)에 있다. 앱은 시작할 때 --ui 페이지를 "main" 화면으로 더하고,
//   "ui.screen" 토픽을 받아 보이는 화면을 웹뷰에 띄운다. 게임 상태 값(ui.state.set)은 "ui.state" 토픽으로 받아
//   프레임마다 바뀐 것만 페이지에 한 번 보낸다(prism.on('state')).
// 조작: 3D 화면에서 왼쪽 끌기 = 돌기, 휠 = 당기기. 단추 등 UI 영역은 웹뷰가 받는다.
// 실행: prism_app [--ui 페이지.html | --screens 화면폴더]  (기본: 실행 파일 옆 ui/index.html)
//   --screens: 에디터가 씬 옆 <씬>.assets/ui에 저장한 2D 화면 폴더 (screens.json과 <화면>/<파일>)
// 검사: prism_app --frames N [--expect-ui]
//   --expect-ui: 웹뷰를 띄웠다면 페이지가 엔진에 첫 메시지를 보낼 때까지(최대 20초) 기다리고, 안 오면 실패한다.
// 종료 코드: 0 통과, 1 실패, 2 창이나 Vulkan 장치를 못 만듦(테스트는 건너뜀).
#include <vulkan/vulkan.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "city_renderer.hpp"
#include "prism/city/json.hpp"
#include "prism/kernel/kernel.hpp"
#include "prism/plugin_abi.h"
#include "ui_bridge.hpp"
#include "viewer_commands.hpp"
#include "webview_overlay.hpp"

namespace {

struct Args {
  int frames = 0;
  bool expect_ui = false;
  std::string ui;
  std::string screens;  // 2D 화면 폴더 (에디터가 씬 옆 <씬>.assets/ui에 저장한 것). 있으면 --ui 대신
};

Args parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
    if (s == "--frames" && i + 1 < argc) a.frames = std::atoi(argv[++i]);
    else if (s == "--ui" && i + 1 < argc) a.ui = argv[++i];
    else if (s == "--screens" && i + 1 < argc) a.screens = argv[++i];
    else if (s == "--expect-ui") a.expect_ui = true;
  }
  if (a.ui.empty()) {
    const char* base = SDL_GetBasePath();  // 끝에 / 가 붙어 있다
    a.ui = std::string(base ? base : "") + "ui/index.html";
  }
  return a;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace prism;
  const int kSkip = std::getenv("PRISM_REQUIRE_WINDOW") ? 1 : 2;
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    std::fprintf(stderr, "SDL_Init 실패: %s\n", SDL_GetError());
    return kSkip;
  }
  const Args args = parse(argc, argv);
  SDL_SetAppMetadata("Prism App", "0.1", "dev.prism.app");
  SDL_Window* window =
      SDL_CreateWindow("Prism App", 1280, 800, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (!window) {
    std::fprintf(stderr, "창을 만들지 못함: %s\n", SDL_GetError());
    SDL_Quit();
    return kSkip;
  }

  gpu::SurfaceDesc surface;
  Uint32 ext_count = 0;
  const char* const* exts = SDL_Vulkan_GetInstanceExtensions(&ext_count);
  if (exts) surface.instance_extensions.assign(exts, exts + ext_count);
  surface.create_surface = [window](void* instance) -> uint64_t {
    VkSurfaceKHR s = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(window, static_cast<VkInstance>(instance), nullptr, &s)) return 0;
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

  scene::CityRenderer city;
  if (!city.init(*device, &error)) {
    std::fprintf(stderr, "도시 준비 실패: %s\n", error.c_str());
    return 1;
  }
  // 엔진 명령: 페이지(웹뷰)·MCP·에디터가 모두 같은 명령을 부른다
  Kernel kernel;
  viewer::ViewerState state;
  state.city = &city;
  state.backend = "vulkan";
  state.adapter = device->info().adapter;
  viewer::register_commands(kernel, state);
  std::string plugin_error;
  if (!kernel.plugins().add_builtin(&plugin_error) || !kernel.plugins().start(&plugin_error))
    std::fprintf(stderr, "플러그인: %s\n", plugin_error.c_str());

  bool page_spoke = false;
  app::UiBridge bridge([&](const std::string& name, const std::string& json) {
    char* out = prism_command_call_as(name.c_str(), json.c_str(), "ui");
    std::string r = out ? out : "";
    prism_string_free(out);
    return r;
  });
  // 화면 폴더 = --screens 폴더(화면마다 <폴더>/<이름>/), 없으면 --ui 페이지가 있는 폴더. 페이지는 이 폴더 안 파일만 읽는다
  const bool per_screen = !args.screens.empty();
  const size_t slash = args.ui.find_last_of("/\\");
  const std::string root = per_screen ? args.screens : slash == std::string::npos ? std::string(".") : args.ui.substr(0, slash);
  const std::string entry = slash == std::string::npos ? args.ui : args.ui.substr(slash + 1);
  std::string why;
  auto overlay = app::WebviewOverlay::create(window, root, bridge, &why);
  if (overlay) std::printf("2D 화면 폴더: %s\n", root.c_str());
  else std::printf("2D 화면 없음: %s\n", why.c_str());
  // 엔진 버스 → 다리·웹뷰. 메시지는 kernel.frame()에서 한 번에 온다
  struct Screens {
    app::WebviewOverlay* overlay;
    std::string root, shown;
    bool per_screen;
  } screens{overlay.get(), root, {}, per_screen};
  kernel.bus().subscribe(kernel.bus().topic("ui.state"), [](void* user, const void* msg, uint32_t size) {
    static_cast<app::UiBridge*>(user)->on_state(std::string_view(static_cast<const char*>(msg), size));
  }, &bridge);
  kernel.bus().subscribe(kernel.bus().topic("ui.screen"), [](void* user, const void* msg, uint32_t size) {
    auto* sc = static_cast<Screens*>(user);
    const std::string text(static_cast<const char*>(msg), size);
    if (!sc->overlay || !city::Json::valid(text)) return;
    const city::Json m = city::Json::parse(text);
    const std::string name = m.str("name");
    if (m["visible"].is_bool() && m["visible"].as_bool() && !m.has("removed")) {
      // 한 번에 한 화면 (가장 최근에 보인 것). 보이는 화면의 파일이 바뀌면(에디터·AI가 고침) 다시 읽는다
      const bool changed = m["changed"].is_bool() && m["changed"].as_bool();
      if (sc->shown != name || changed)
        sc->overlay->navigate(sc->root + "/" + (sc->per_screen ? name + "/" : std::string()) + m.str("entry"));
      sc->shown = name;
      sc->overlay->set_visible(true);
    } else if (sc->shown == name) {
      sc->overlay->set_visible(false);
      sc->shown.clear();
    }
  }, &screens);
  if (per_screen) {
    // 폴더의 screens.json과 파일을 읽는다 (보이는 화면이 "ui.screen" 토픽으로 와서 웹뷰에 뜬다)
    city::Json a = city::Json::object();
    a.set("path", root);
    a.set("load", true);
    char* out = prism_command_call_as("ui.root.set", a.stringify().c_str(), "app");
    std::printf("ui.root.set %s: %s\n", root.c_str(), out ? out : "(null)");
    prism_string_free(out);
  } else {
    city::Json a = city::Json::object();
    a.set("name", "main");
    a.set("entry", entry);
    a.set("template", false);  // 페이지는 --ui 폴더에 이미 있다
    char* out = prism_command_call_as("ui.screen.add", a.stringify().c_str(), "app");
    std::printf("ui.screen.add main: %s\n", out ? out : "(null)");
    prism_string_free(out);
  }

  scene::RenderTargets targets;
  bool running = true, ok = true, dragging = false;
  int frame = 0;
  Uint64 last = SDL_GetTicksNS();
  const Uint64 start = last;
  double frame_ms = 0;
  while (running) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      // 웹뷰가 UI 영역의 마우스를 먼저 가져가므로, 여기 오는 마우스는 3D 화면 몫이다
      if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) running = false;
      else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) dragging = true;
      else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) dragging = false;
      else if (e.type == SDL_EVENT_MOUSE_MOTION && dragging) state.orbit.orbit(e.motion.xrel, e.motion.yrel);
      else if (e.type == SDL_EVENT_MOUSE_WHEEL) state.orbit.zoom(e.wheel.y);
    }
    int w = 0, h = 0, lw = 0, lh = 0;
    SDL_GetWindowSizeInPixels(window, &w, &h);
    SDL_GetWindowSize(window, &lw, &lh);
    if (w <= 0 || h <= 0 || lw <= 0 || lh <= 0) {
      SDL_Delay(16);
      continue;
    }
    if (!targets.ensure(*device, uint32_t(w), uint32_t(h))) {
      std::fprintf(stderr, "타깃을 만들지 못함: %s\n", device->last_error().c_str());
      ok = false;
      break;
    }
    const ui::ViewRect rect{0, 0, float(lw), float(lh)};
    city.draw(*device, targets.color, targets.depth, targets.width, targets.height,
              state.orbit.camera(scene::kCityBase, rect, float(lw), float(lh)));
    if (!device->present(targets.color, targets.width, targets.height)) {
      std::fprintf(stderr, "화면에 보이기 실패: %s\n", device->last_error().c_str());
      ok = false;
      break;
    }
    const Uint64 now = SDL_GetTicksNS();
    frame_ms = double(now - last) * 1e-6;
    last = now;
    ++frame;
    state.width = targets.width;
    state.height = targets.height;
    state.frames = uint64_t(frame);
    kernel.frame();
    if (overlay) {
      const std::string js =
          bridge.frame_topic(double(now - start) * 1e-9, {uint64_t(frame), frame_ms, targets.width, targets.height});
      if (!js.empty()) overlay->eval(js);
      const std::string values = bridge.state_topic();
      if (!values.empty()) overlay->eval(values);
    }
    page_spoke = page_spoke || bridge.messages() > 0;
    if (args.frames > 0 && frame >= args.frames) {
      const bool waiting_page = args.expect_ui && overlay && !page_spoke;
      if (!waiting_page) running = false;
      else if (double(now - start) * 1e-9 > 20.0) {
        std::fprintf(stderr, "페이지가 20초 안에 엔진에 메시지를 보내지 않음\n");
        ok = false;
        running = false;
      }
    }
  }
  if (overlay) std::printf("페이지에서 받은 메시지 %zu개, 명령 호출 %zu번\n", bridge.messages(), bridge.calls());
  overlay.reset();
  device.reset();
  SDL_DestroyWindow(window);
  SDL_Quit();
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    ok = false;
  }
  if (ok && args.frames > 0) std::printf("앱 통과 (%d프레임)\n", frame);
  return ok ? 0 : 1;
}
