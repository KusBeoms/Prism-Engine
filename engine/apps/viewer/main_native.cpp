// prism_viewer: SDL3 창에 표본 도시와 에디터 화면(패널·팔레트·인스펙터·3D 뷰 조작)을 그린다.
//   3D 뷰 조작(고르기·기즈모·카메라)은 웹과 같은 코드(ui::Viewport)가 한다. 조작 표는 docs/guide/editor.md.
//   단축키는 에디터 키맵을 따른다(맥은 Cmd가 Ctrl). 화면 저장 PNG는 실행한 폴더에 생긴다.
//   창을 닫으면 끝난다 (Esc는 선택 해제).
// 편집 화면: 기본은 런타임 디버그 화면(성능·알림)만 (에디터 재구성 5단계). --edit-panels면 예전 ImGui 편집 화면.
// 검사용: prism_viewer --frames N [--png 출력.png]
//   N 프레임을 그리고 끝낸다. 마지막 프레임을 읽어 3D 뷰에 도시가, 옆에 패널이 그려졌는지 보고,
//   검증 오류가 있으면 실패한다.
// 종료 코드: 0 통과, 1 실패, 2 창이나 Vulkan 장치를 못 만듦(테스트는 건너뜀).
//   PRISM_REQUIRE_WINDOW가 있으면(CI) 창이나 장치를 못 만들어도 1로 실패한다.
#include <vulkan/vulkan.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <functional>
#include <memory>
#include <string>

#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "image.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "sdl_imgui.hpp"
#include "viewer_commands.hpp"

namespace {

struct Args {
  int frames = 0;  // 0이면 창을 닫을 때까지
  std::string png;
  bool edit_panels = false;  // 예전 ImGui 편집 화면 (기본은 디버그 화면만, 편집은 editor-app)
};

Args parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    std::string s = argv[i];
    if (s == "--frames" && i + 1 < argc) a.frames = std::atoi(argv[++i]);
    else if (s == "--png" && i + 1 < argc) a.png = argv[++i];
    else if (s == "--edit-panels") a.edit_panels = true;
  }
  return a;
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
  // 설정·자동 저장·복구 파일 폴더 (맥: ~/Library/Application Support/Prism, PRISM_HOME으로 바꿈)
  editor.use_data_dir(editor::Editor::default_data_dir());
  std::printf("작업 폴더: %s\n", editor.data_dir().empty() ? "(없음, 자동 저장 꺼짐)" : editor.data_dir().c_str());
  std::string plugin_error;
  if (!kernel.plugins().add_builtin(&plugin_error) || !kernel.plugins().start(&plugin_error))
    std::fprintf(stderr, "플러그인: %s\n", plugin_error.c_str());
  // 소리 장치 (343·344): 오디오 스레드가 에디터 섞개에서 두 채널 float를 당겨 간다. 없으면 소리 없이 돈다.
  SDL_AudioStream* audio_stream = nullptr;
  if (!std::getenv("PRISM_NO_AUDIO") && SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, 48000};
    auto pull = [](void* user, SDL_AudioStream* stream, int additional, int) {
      static thread_local std::vector<float> buf;
      const int frames = additional / int(2 * sizeof(float));
      if (frames <= 0) return;
      buf.resize(size_t(frames) * 2);
      static_cast<editor::Editor*>(user)->audio().mix(buf.data(), frames, 48000);
      SDL_PutAudioStreamData(stream, buf.data(), frames * int(2 * sizeof(float)));
    };
    audio_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, pull, &editor);
    if (audio_stream && SDL_ResumeAudioStreamDevice(audio_stream)) {
      editor.audio().set_device(true, 48000);
      std::printf("소리 장치: %s\n", SDL_GetCurrentAudioDriver() ? SDL_GetCurrentAudioDriver() : "?");
    } else {
      std::printf("소리 장치 없음: %s\n", SDL_GetError());
    }
  } else {
    std::printf("소리 장치 없음\n");
  }
  ui::ViewCamera& orbit = state.orbit;
  scene::RenderTargets targets;
  bool running = true, ok = true;
  int frame = 0;
  {  // 에디터 화면은 장치보다 먼저 사라진다
    viewer::EditorView view;
    if (!view.init(*device, editor, state.orbit, scene::kCityBase, city, &error)) {
      std::fprintf(stderr, "에디터 화면 준비 실패: %s\n", error.c_str());
      return 1;
    }
    state.view = &view;
    std::printf("UI 글꼴: %s\n", view.font().empty() ? "(기본 글꼴)" : view.font().c_str());
    // 편집은 새 에디터(editor-app)가 한다: 창으로 띄우면 런타임 디버그 화면만. 검사(--frames)는 패널까지 본다
    view.ui().debug_only = !args.edit_panels && args.frames == 0;
    // "찾기" 단추: 운영체제 파일 창 (답은 나중에 올 수 있다)
    ui::set_file_dialog([window](bool save, const std::string& current, std::function<void(std::string)> done) {
      auto* box = new std::function<void(std::string)>(std::move(done));
      static const SDL_DialogFileFilter kFilters[] = {
          {"모델·씬", "gltf;glb;fbx;obj;usd;usda;usdz;stl;ply;dae;3ds;pscene"}, {"모든 파일", "*"}};
      auto answer = [](void* user, const char* const* files, int) {
        std::unique_ptr<std::function<void(std::string)>> fn(static_cast<std::function<void(std::string)>*>(user));
        (*fn)(files && files[0] ? std::string(files[0]) : std::string());
      };
      const char* where = current.empty() ? nullptr : current.c_str();
      if (save) SDL_ShowSaveFileDialog(answer, box, window, kFilters, 2, where);
      else SDL_ShowOpenFileDialog(answer, box, window, kFilters, 2, where, false);
    });
    Uint64 last = SDL_GetTicksNS();
    float view_ratio = 1.0f;
    while (running) {
      SDL_Event e;
      while (SDL_PollEvent(&e)) {
        viewer::sdl_event_to_imgui(e);  // 마우스·키는 모두 에디터 화면으로 (3D 뷰 조작도 그 안에서 한다)
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) running = false;
        if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) view.drop_file(e.drop.data, e.drop.x, e.drop.y);
      }
      int w = 0, h = 0, lw = 0, lh = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      SDL_GetWindowSize(window, &lw, &lh);
      if (w <= 0 || h <= 0 || lw <= 0 || lh <= 0) {
        SDL_Delay(16);  // 접혀 있다
        continue;
      }
      if (!targets.ensure(*device, uint32_t(w), uint32_t(h))) {
        std::fprintf(stderr, "타깃을 만들지 못함: %s\n", device->last_error().c_str());
        ok = false;
        break;
      }
      const Uint64 now = SDL_GetTicksNS();
      const float dt = float(double(now - last) * 1e-9);
      last = now;
      editor.record_frame(double(dt) * 1000.0);
      view_ratio = float(w) / float(lw);
      view.begin_frame(float(lw), float(lh), view_ratio, dt);
      viewer::sdl_sync_text_input(window);
      view.draw_scene(targets);
      if (!view.render(targets.color)) {
        std::fprintf(stderr, "UI 그리기 실패: %s\n", view.error().c_str());
        ok = false;
        break;
      }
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
      const auto r = view.ui().view();
      device->read_texture(targets.color, [&](bool read_ok, std::span<const uint8_t> rgba) {
        if (!read_ok) {
          std::fprintf(stderr, "픽셀 읽기 실패: %s\n", device->last_error().c_str());
          ok = false;
          return;
        }
        if (!args.png.empty() && !image::write_png(args.png, rgba, targets.width, targets.height))
          std::fprintf(stderr, "PNG 쓰기 실패: %s\n", args.png.c_str());
        const uint32_t tw = targets.width, th = targets.height;
        const float k = view_ratio;
        const auto sky = [](uint8_t cr, uint8_t cg, uint8_t cb) {
          auto close_to = [](uint8_t c, float f) { return std::abs(int(c) - int(f * 255.0f + 0.5f)) <= 3; };
          return close_to(cr, scene::kSkyClear[0]) && close_to(cg, scene::kSkyClear[1]) && close_to(cb, scene::kSkyClear[2]);
        };
        const auto dark = [](uint8_t cr, uint8_t cg, uint8_t cb) { return cr < 60 && cg < 60 && cb < 70; };
        const int city_pct = 100 - percent_in(rgba, tw, th, int(r.x * k), int(r.y * k), int((r.x + r.w) * k),
                                              int((r.y + r.h) * k), sky);
        const int left = percent_in(rgba, tw, th, int(10 * k), int((r.y + r.h * 0.7f) * k), int(200 * k),
                                    int((r.y + r.h * 0.9f) * k), dark);
        std::printf("마지막 프레임 %ux%u, 3D 뷰 (%.0f,%.0f %.0fx%.0f)를 도시가 덮은 비율 %d%%, 왼쪽 패널 %d%%\n", tw, th,
                    r.x, r.y, r.w, r.h, city_pct, left);
        if (city_pct < 40) {
          std::fprintf(stderr, "도시가 거의 안 보임\n");
          ok = false;
        }
        if (left < 70) {
          std::fprintf(stderr, "에디터 패널이 안 보임\n");
          ok = false;
        }
      });
    }
    state.view = nullptr;  // 화면이 사라진 뒤에도 viewer.stats를 부른다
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
  if (audio_stream) {
    editor.audio().set_device(false, 0);
    SDL_DestroyAudioStream(audio_stream);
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
