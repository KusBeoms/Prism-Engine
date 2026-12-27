// prism_app: 게임 플레이어. 에디터에서 내보낸 게임을 에디터 없이 켠다.
//   SDL3 창에 엔진이 3D 장면을 그리고(맥 Metal, 윈도우·리눅스 Vulkan. 장치가 되면 하드웨어 광선), 그 위에 투명한
//   운영체제 웹뷰가 2D 화면(HTML·CSS·JS)을 겹친다. 메뉴·패널·MCP·디버그 화면은 없다.
// 게임: 실행 파일과 함께 있는 게임 폴더(game_files.hpp)를 저절로 찾는다. 씬을 열고 play.start를 부르면 플러그인
//   (스크립트·물리·소리)이 돈다. 저장 자료와 기록(game.log)은 앱 id마다 다른 폴더에 둔다.
// 2D 화면: ui 플러그인(ui.screen.*)이 목록을 갖고, 앱은 "ui.screen" 토픽을 받아 보이는 화면마다 웹뷰를 하나씩 띄운다.
//   페이지는 window.prism.call(명령, 인자)와 prism.on('state'·'frame')을 쓴다. 상태 값은 프레임마다 바뀐 것만 한 번 간다.
// 키: F11 또는 Alt+Enter = 전체 화면. 나머지는 게임이 정한다.
//
// 실행: prism_app [게임 폴더 | 프로젝트.prism]
//   게임이 없으면 엔진 시험판으로 뜬다: [--ui 페이지.html | --screens 화면폴더] (기본: 실행 파일 옆 ui/index.html)
// 검사: --frames N [--png 그림] [--report 결과.json] [--expect-ui]
//   결과에는 render.info, 프레임 시간, 경고·오류가 들어간다. 게임에서는 경고창을 띄우지 않는다.
//   --expect-ui: 페이지가 엔진에 첫 메시지를 보낼 때까지(최대 20초) 기다리고, 안 오면 실패한다.
// 종료 코드: 0 통과, 1 실패, 2 창이나 GPU 장치를 못 만듦(테스트는 건너뜀).
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "editor_view.hpp"
#include "game_files.hpp"
#include "image.hpp"
#include "keys.hpp"
#include "prism/city/json.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/game_input.hpp"
#include "prism/image/zip.hpp"
#include "prism/kernel/kernel.hpp"
#include "prism/plugin_abi.h"
#include "sdl_imgui.hpp"
#include "sdl_surface.hpp"
#include "ui_bridge.hpp"
#include "viewer_commands.hpp"
#include "webview_overlay.hpp"

namespace {

namespace fs = std::filesystem;
using prism::city::Json;

struct Args {
  int frames = 0;
  bool expect_ui = false;
  std::string game, ui, screens, png, report;
};

Args parse(int argc, char** argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    const std::string s = argv[i];
    const bool more = i + 1 < argc;
    if (s == "--frames" && more) a.frames = std::atoi(argv[++i]);
    else if (s == "--ui" && more) a.ui = argv[++i];
    else if (s == "--screens" && more) a.screens = argv[++i];
    else if (s == "--png" && more) a.png = argv[++i];
    else if (s == "--report" && more) a.report = argv[++i];
    else if (s == "--expect-ui") a.expect_ui = true;
    else if (!s.starts_with("-")) a.game = s;
  }
  return a;
}

bool korean() {
  int n = 0;
  SDL_Locale** list = SDL_GetPreferredLocales(&n);
  const bool ko = n > 0 && list[0]->language && std::string(list[0]->language) == "ko";
  SDL_free(list);
  return ko;
}

// 게임을 못 켜는 까닭을 사람에게 보여 준다 (터미널 없이 켠 앱이라 글만 남기면 모른다)
void tell(bool quiet, SDL_Window* window, const std::string& title, const std::string& ko, const std::string& en, const std::string& detail) {
  std::fprintf(stderr, "%s: %s\n", ko.c_str(), detail.c_str());
  if (!quiet) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), ((korean() ? ko : en) + "\n\n" + detail).c_str(), window);
}

std::string text_of(const fs::path& p) {
  const std::u8string s = p.u8string();
  return {s.begin(), s.end()};
}

// 화면 하나 = 웹뷰 하나와 그 페이지의 다리
struct ScreenView {
  prism::app::UiBridge bridge;
  std::unique_ptr<prism::app::WebviewOverlay> overlay;
  explicit ScreenView(prism::app::UiBridge::Call call) : bridge(std::move(call)) {}
};

// 보이는 2D 화면들
class Screens {
public:
  std::string root;
  bool per_screen = true;  // 화면마다 <root>/<이름>/ 폴더
  std::string why;         // 웹뷰를 못 띄운 까닭
  std::function<void(const std::string&, bool)> on_key;
  std::function<void(const std::string&, double, int)> on_action;
  std::function<void(double, double)> on_look;

  /** 게임의 화면은 이 명령만 부른다: 스크립트에 알리기, 값, 화면 바꾸기, 소리. 시험판(limit 거짓)은 모두 */
  bool limit = false;

  explicit Screens(SDL_Window* w) : window_(w) {}

  void on_screen(const std::string& text) {
    if (!Json::valid(text)) return;
    const Json m = Json::parse(text);
    const std::string name = m.str("name");
    if (!m.flag("visible", false) || m.has("removed")) {
      shown_.erase(name);
      return;
    }
    const std::string file = root + "/" + (per_screen ? name + "/" : std::string()) + m.str("entry");
    auto it = shown_.find(name);
    if (it != shown_.end() && !m.flag("changed", false)) return;
    if (it == shown_.end()) {
      auto v = std::make_unique<ScreenView>([this](const std::string& cmd, const std::string& json) {
        static const std::set<std::string> kAllowed{"script.event", "ui.state.get", "ui.state.set", "ui.screen.show",
                                                    "ui.screen.list", "audio.play", "audio.stop"};
        if (limit && !kAllowed.count(cmd)) return std::string(R"({"ok":false,"error":"게임 화면에서는 쓸 수 없는 명령"})");
        char* out = prism_command_call_as(cmd.c_str(), json.c_str(), "ui");
        std::string r = out ? out : "";
        prism_string_free(out);
        return r;
      });
      v->bridge.on_key = [this](const std::string& code, bool down) { if (on_key) on_key(code, down); };
      v->bridge.on_action = [this](const std::string& action, double value, int player) { if (on_action) on_action(action, value, player); };
      v->bridge.on_look = [this](double dx, double dy) { if (on_look) on_look(dx, dy); };
      for (const auto& [k, message] : state_) v->bridge.on_state(message);  // 화면이 뜨기 전에 정해진 값
      std::string reason;
      v->overlay = prism::app::WebviewOverlay::create(window_, root, v->bridge, &reason);
      if (!v->overlay) {
        if (why.empty()) std::fprintf(stderr, "2D 화면 없음: %s\n", reason.c_str());
        why = reason;
        return;
      }
      it = shown_.emplace(name, std::move(v)).first;
    }
    it->second->overlay->navigate(file);
    it->second->overlay->set_visible(true);
  }
  void on_state(const std::string& text) {
    if (Json::valid(text)) state_[Json::parse(text).str("key")] = text;
    for (auto& [name, v] : shown_) v->bridge.on_state(text);
  }
  void frame(double now, const prism::app::FrameInfo& info, bool interactive) {
    for (auto& [name, v] : shown_) {
      v->bridge.interactive = interactive;
      v->overlay->tick();
      if (const std::string js = v->bridge.frame_topic(now, info); !js.empty()) v->overlay->eval(js);
      if (const std::string js = v->bridge.state_topic(); !js.empty()) v->overlay->eval(js);
      messages_ = std::max(messages_, v->bridge.messages());
    }
  }
  size_t shown() const { return shown_.size(); }
  size_t messages() const { return messages_; }
  void clear() { shown_.clear(); }

private:
  SDL_Window* window_;
  std::map<std::string, std::unique_ptr<ScreenView>> shown_;
  std::map<std::string, std::string> state_;  // 키 → 마지막 메시지
  size_t messages_ = 0;
};

// 온라인 게임: 보이지 않는 웹뷰 하나가 웹소켓을 연다 (net.js. 브라우저 판과 같은 글). 페이지는 net.pump만 부르고,
// 콘텐츠 규칙(CSP)으로 프로젝트에 정해 둔 서버 하나에만 닿는다
class Online {
public:
  std::string why;
  /** server가 비었으면 아무것도 만들지 않는다 */
  void open(SDL_Window* window, const fs::path& folder, const std::string& server) {
    if (server.empty()) return;
    const size_t host = server.find("://"), path = host == std::string::npos ? host : server.find('/', host + 3);
    std::error_code ec;
    fs::create_directories(folder, ec);
    const fs::path page = folder / "index.html";
    std::ofstream(page, std::ios::trunc)
        << "<!doctype html><meta charset=\"utf-8\"><meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; script-src 'unsafe-inline'; connect-src "
        << server.substr(0, path) << "\"><style>html{background:transparent}</style><script type=\"module\">\n" << kNet
        << "\nconst tick = prismNet((args) => prism.call('net.pump', args));\nsetInterval(tick, 8);\n</script>";
    view_ = std::make_unique<ScreenView>([](const std::string& cmd, const std::string& json) {
      if (cmd != "net.pump") return std::string(R"({"ok":false,"error":"쓸 수 없는 명령"})");
      char* out = prism_command_call_as(cmd.c_str(), json.c_str(), "ui");
      std::string r = out ? out : "";
      prism_string_free(out);
      return r;
    });
    view_->overlay = prism::app::WebviewOverlay::create(window, text_of(folder), view_->bridge, &why, true);
    if (!view_->overlay) return;
    view_->overlay->navigate(text_of(page));
    view_->overlay->set_visible(true);  // 숨기면 운영체제가 페이지를 재운다. 투명하고 마우스는 받지 않는다
  }
  void frame() {
    if (view_ && view_->overlay) view_->overlay->tick();
  }
  void clear() { view_.reset(); }

private:
  static constexpr const char* kNet =
#include "net.inc"
      ;
  std::unique_ptr<ScreenView> view_;
};

// 게임 입력: SDL 사건을 이름 붙인 키로 (prism/editor/game_input.hpp)
class Input {
public:
  Input(prism::editor::GameInput& in, SDL_Window* w) : in_(in), window_(w) {}
  ~Input() { close(); }

  void event(const SDL_Event& e) {
    switch (e.type) {
      case SDL_EVENT_KEY_DOWN:
      case SDL_EVENT_KEY_UP:
        if (!e.key.repeat)
          if (const std::string c = prism::app::key_code(e.key.scancode); !c.empty()) in_.key(c, e.type == SDL_EVENT_KEY_DOWN);
        break;
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP:
        if (e.button.button >= 1 && e.button.button <= 3) in_.mouse_button(e.button.button - 1, e.type == SDL_EVENT_MOUSE_BUTTON_DOWN);
        break;
      case SDL_EVENT_MOUSE_MOTION: in_.mouse_move(double(e.motion.xrel), double(e.motion.yrel)); break;
      case SDL_EVENT_MOUSE_WHEEL: in_.wheel(-double(e.wheel.y)); break;
      case SDL_EVENT_WINDOW_FOCUS_LOST: in_.release_all(); break;
      case SDL_EVENT_GAMEPAD_ADDED:
        for (int i = 0; i < int(pads_.size()); ++i)  // 뽑혔던 패드는 빈 첫 자리로 돌아온다
          if (!pads_[size_t(i)] && slot(e.gdevice.which) < 0 && (pads_[size_t(i)] = SDL_OpenGamepad(e.gdevice.which))) in_.pad_connected(i, true);
        break;
      case SDL_EVENT_GAMEPAD_REMOVED:
        if (const int i = slot(e.gdevice.which); i >= 0) {
          SDL_CloseGamepad(pads_[size_t(i)]);
          pads_[size_t(i)] = nullptr;
          in_.pad_connected(i, false);
        }
        break;
      case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (const int b = web_button(SDL_GamepadButton(e.gbutton.button)); b >= 0) in_.pad_button(b, e.gbutton.down ? 1.0 : 0.0, slot(e.gbutton.which));
        break;
      case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const double v = std::clamp(double(e.gaxis.value) / 32767.0, -1.0, 1.0);
        const int pad = slot(e.gaxis.which);  // 다섯째 패드부터는 -1이라 버려진다
        switch (e.gaxis.axis) {
          case SDL_GAMEPAD_AXIS_LEFTX: in_.pad_axis(0, v, pad); break;
          case SDL_GAMEPAD_AXIS_LEFTY: in_.pad_axis(1, v, pad); break;
          case SDL_GAMEPAD_AXIS_RIGHTX: in_.pad_axis(2, v, pad); break;
          case SDL_GAMEPAD_AXIS_RIGHTY: in_.pad_axis(3, v, pad); break;
          case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: in_.pad_button(6, v, pad); break;
          case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: in_.pad_button(7, v, pad); break;
          default: break;
        }
        break;
      }
      default: break;
    }
  }
  // 게임이 마우스를 가두고 싶어 하면 맞춘다
  bool sync_mouse() {
    const bool want = in_.want_mouse_lock() && (SDL_GetWindowFlags(window_) & SDL_WINDOW_INPUT_FOCUS);
    if (want != SDL_GetWindowRelativeMouseMode(window_)) SDL_SetWindowRelativeMouseMode(window_, want);
    return want;
  }
  // 게임이 정한 진동을 패드에 넘긴다 (못 하는 패드는 SDL이 거절하고 끝난다)
  void rumble() {
    for (const auto& r : in_.take_rumble())
      if (SDL_Gamepad* p = pads_[size_t(r.pad)]) SDL_RumbleGamepad(p, Uint16(r.strong * 65535), Uint16(r.weak * 65535), Uint32(r.seconds * 1000));
  }
  void close() {
    for (SDL_Gamepad*& p : pads_)
      if (p) SDL_CloseGamepad(std::exchange(p, nullptr));
  }

private:
  int slot(SDL_JoystickID id) const {
    for (size_t i = 0; i < pads_.size(); ++i)
      if (pads_[i] && SDL_GetGamepadID(pads_[i]) == id) return int(i);
    return -1;
  }
  // 웹 표준 배치 번호
  static int web_button(SDL_GamepadButton b) {
    switch (b) {
      case SDL_GAMEPAD_BUTTON_SOUTH: return 0;
      case SDL_GAMEPAD_BUTTON_EAST: return 1;
      case SDL_GAMEPAD_BUTTON_WEST: return 2;
      case SDL_GAMEPAD_BUTTON_NORTH: return 3;
      case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return 4;
      case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return 5;
      case SDL_GAMEPAD_BUTTON_BACK: return 8;
      case SDL_GAMEPAD_BUTTON_START: return 9;
      case SDL_GAMEPAD_BUTTON_LEFT_STICK: return 10;
      case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return 11;
      case SDL_GAMEPAD_BUTTON_DPAD_UP: return 12;
      case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return 13;
      case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return 14;
      case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return 15;
      case SDL_GAMEPAD_BUTTON_GUIDE: return 16;
      default: return -1;
    }
  }
  prism::editor::GameInput& in_;
  SDL_Window* window_;
  std::array<SDL_Gamepad*, prism::editor::GameInput::kPads> pads_{};  // 자리 = 플레이어
};

// 웹뷰가 넘긴 키를 3D 화면이 받은 것처럼 SDL 사건으로 다시 넣는다
void push_key(SDL_Window* window, const std::string& code, bool down) {
  const SDL_Scancode s = prism::app::key_scan(code);
  if (s == SDL_SCANCODE_UNKNOWN) return;
  SDL_Event e{};
  e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  e.key.windowID = SDL_GetWindowID(window);
  e.key.scancode = s;
  e.key.key = SDL_GetKeyFromScancode(s, SDL_KMOD_NONE, false);
  e.key.mod = SDL_GetModState();
  e.key.down = down;
  SDL_PushEvent(&e);
}

struct Audio {
  prism::editor::Editor& editor;
  SDL_AudioStream* stream = nullptr;
  explicit Audio(prism::editor::Editor& ed) : editor(ed) {
    if (std::getenv("PRISM_NO_AUDIO") || !SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, 48000};
    auto pull = [](void* user, SDL_AudioStream* s, int additional, int) {
      static thread_local std::vector<float> buf;
      const int frames = additional / int(2 * sizeof(float));
      if (frames <= 0) return;
      buf.resize(size_t(frames) * 2);
      static_cast<prism::editor::Editor*>(user)->audio().mix(buf.data(), frames, 48000);
      SDL_PutAudioStreamData(s, buf.data(), frames * int(2 * sizeof(float)));
    };
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, pull, &ed);
    if (stream && SDL_ResumeAudioStreamDevice(stream)) editor.audio().set_device(true, 48000);
  }
  ~Audio() {
    if (!stream) return;
    editor.audio().set_device(false, 0);
    SDL_DestroyAudioStream(stream);
  }
};

bool has_scripts(const fs::path& project) {
  prism::image::ZipReader zip;
  std::string error;
  if (!zip.open(project, &error)) return false;
  return std::any_of(zip.entries().begin(), zip.entries().end(), [](const auto& e) { return !e.folder && e.name.starts_with("scripts/"); });
}

}  // namespace

int main(int argc, char** argv) {
  using namespace prism;
  const int kSkip = std::getenv("PRISM_REQUIRE_WINDOW") ? 1 : 2;
  const Args args = parse(argc, argv);
  const bool quiet = args.frames > 0;
  const char* base_text = SDL_GetBasePath();  // 끝에 / 가 붙어 있다
  const std::string base = base_text ? base_text : "";
  const fs::path base_path(std::u8string(base.begin(), base.end()));

  app::Game game;
  const fs::path where = !args.game.empty() ? fs::path(std::u8string(args.game.begin(), args.game.end()))
                         : args.ui.empty() && args.screens.empty() ? app::find_game(base_path) : fs::path();
  const bool playing = !where.empty();
  std::string error;
  const bool found = !playing || app::load_game(where, &game, &error);
  SDL_SetAppMetadata(playing ? game.name.c_str() : "Prism App", game.version.c_str(), playing ? game.id.c_str() : "dev.prism.app");
  if (!found) {
    tell(quiet, nullptr, game.name, "게임 파일을 읽을 수 없습니다. 앱을 다시 받아 주세요.", "The game files could not be read. Please download the app again.", error);
    return 1;
  }
#if defined(__linux__)
  // 2D 화면을 겹치려면 창 자리를 알아야 해서 X11(XWayland)을 먼저 쓴다 (webview_overlay_linux.cpp)
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "x11,wayland,offscreen");
#endif
  if (!SDL_Init(SDL_INIT_VIDEO | (playing ? SDL_INIT_GAMEPAD : 0))) {
    std::fprintf(stderr, "SDL_Init 실패: %s\n", SDL_GetError());
    return kSkip;
  }
  int win_w = playing ? game.width : 1280, win_h = playing ? game.height : 800;
  if (SDL_Rect r; SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &r) && r.w > 0 && r.h > 0) {
    win_w = std::min(win_w, r.w);
    win_h = std::min(win_h, r.h);
  }
  SDL_Window* window = SDL_CreateWindow(playing ? game.name.c_str() : "Prism App", win_w, win_h,
                                        app::surface_window_flag() | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                            (playing && game.fullscreen ? SDL_WINDOW_FULLSCREEN : 0));
  if (!window) {
    tell(quiet || !playing, nullptr, game.name, "창을 만들지 못했습니다. 그래픽 드라이버(Vulkan 1.3)를 최신으로 바꿔 주세요.",
         "Could not open a window. Please update your graphics driver (Vulkan 1.3).", SDL_GetError());
    SDL_Quit();
    return kSkip;
  }

  const gpu::SurfaceDesc surface = app::sdl_surface(window);
  uint32_t validation_errors = 0;
  auto device = gpu::create_native_device(
      {.validation = !playing, .validation_error_sink = &validation_errors, .surface = &surface}, &error);
  if (!device) {
    tell(quiet || !playing, window, game.name, "이 컴퓨터의 그래픽 장치로는 켤 수 없습니다. 그래픽 드라이버를 최신으로 바꿔 주세요.",
         "This computer's graphics device is not supported. Please update your graphics driver.", error);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return kSkip;
  }

  const fs::path home = playing ? app::save_dir(game.id) : fs::path();
  std::ofstream log_file;
  if (!home.empty()) {
    std::error_code ec;
    fs::create_directories(home, ec);
    app::WebviewOverlay::data_dir = text_of(home / "webview");
    log_file.open(home / "game.log", std::ios::trunc);
  }
  auto log = [&](const std::string& line) {
    std::fprintf(stderr, "%s\n", line.c_str());
    if (log_file) log_file << line << std::endl;
  };

  bool ok = true;
  int frame = 0;
  Json problems = Json::array();
  {
    scene::CityRenderer city;
    if (!city.init(*device, &error)) {
      tell(quiet, window, game.name, "그리기를 준비하지 못했습니다.", "Could not prepare rendering.", error);
      return 1;
    }
    Kernel kernel;
    kernel.log().set_sink([&](const LogRecord& r) {
      if (r.level >= PRISM_LOG_WARN) problems.push(r.plugin + ": " + r.message);
      log((r.level >= PRISM_LOG_ERROR ? "[error] " : r.level == PRISM_LOG_WARN ? "[warn] " : "[info] ") + r.plugin + ": " + r.message);
    });
    viewer::ViewerState state;
    state.city = &city;
    state.backend = gpu::native_backend() == gpu::Backend::Metal ? "metal" : "vulkan";
    state.adapter = device->info().adapter;
    state.hardware_rays = device->ray_query();
    viewer::register_commands(kernel, state);
    editor::Editor editor(kernel);
    editor.set_recovery(false);  // 게임을 끄는 것은 저장 안 한 작업이 아니다
    if (!home.empty()) editor.use_data_dir(text_of(home));
    if (!kernel.plugins().add_builtin(&error) || !kernel.plugins().start(&error)) log("[error] 플러그인: " + error);
    log("장치: " + state.adapter + " (" + state.backend + ")");
    Audio audio(editor);

    viewer::EditorView view;
    if (!view.init(*device, editor, state.orbit, scene::kCityBase, city, &error)) {
      tell(quiet, window, game.name, "그리기를 준비하지 못했습니다.", "Could not prepare rendering.", error);
      return 1;
    }
    state.view = &view;
    view.ui().host_mode = view.viewport().html_chrome = true;
    view.ui().game_mode = view.viewport().game_mode = true;

    // 엔진 버스 → 화면들. 메시지는 kernel.frame()에서 한 번에 온다
    Screens screens(window);
    screens.on_key = [&](const std::string& code, bool down) { push_key(window, code, down); };
    screens.on_action = [&](const std::string& action, double value, int player) { editor.game_input().touch(action, value, player); };
    screens.on_look = [&](double dx, double dy) { editor.game_input().mouse_move(dx, dy); };
    kernel.bus().subscribe(kernel.bus().topic("ui.state"), [](void* user, const void* msg, uint32_t size) {
      static_cast<Screens*>(user)->on_state(std::string(static_cast<const char*>(msg), size));
    }, &screens);
    kernel.bus().subscribe(kernel.bus().topic("ui.screen"), [](void* user, const void* msg, uint32_t size) {
      static_cast<Screens*>(user)->on_screen(std::string(static_cast<const char*>(msg), size));
    }, &screens);

    auto run = [&](const char* name, const Json& a) {
      error.clear();
      return editor.run(name, a, "editor", &error);
    };
    std::string mode = game.mode;
    screens.limit = playing;
    if (playing) {
      Json a = Json::object();
      a.set("path", text_of(game.project));
      run("file.open", a);
      if (error.empty() && !game.scene.empty() && editor.scene().name() != game.scene) {
        a = Json::object();
        a.set("name", game.scene);
        run("scene.open", a);
      }
      if (!error.empty()) {
        tell(quiet, window, game.name, "게임을 열지 못했습니다. 앱을 다시 받아 주세요.", "Could not open the game. Please download the app again.", error);
        return 1;
      }
      screens.root = run("ui.root.get", Json::object()).str("path");
      if (mode.empty()) mode = has_scripts(game.project) ? "game" : "walk";
      if (mode == "game") {  // 게임을 만든 사람이 담은 스크립트라 묻지 않고 켠다
        a = Json::object();
        a.set("on", true);
        run("script.allow", a);
      }
    } else {
      // 시험판: 화면 폴더 = --screens 폴더, 없으면 --ui 페이지가 있는 폴더
      const std::string page = args.ui.empty() ? base + "ui/index.html" : args.ui;
      const size_t slash = page.find_last_of("/\\");
      screens.per_screen = !args.screens.empty();
      screens.root = screens.per_screen ? args.screens : slash == std::string::npos ? "." : page.substr(0, slash);
      Json a = Json::object();
      if (screens.per_screen) {
        a.set("path", screens.root);
        a.set("load", true);
        run("ui.root.set", a);
      } else {
        a.set("name", "main");
        a.set("entry", slash == std::string::npos ? page : page.substr(slash + 1));
        a.set("template", false);  // 페이지는 --ui 폴더에 이미 있다
        run("ui.screen.add", a);
      }
      if (!error.empty()) log("[error] 2D 화면: " + error);
    }

    Online online;
    if (playing && mode == "game" && !home.empty()) {
      online.open(window, home / "net", run("net.server.get", Json::object()).str("url"));
      if (!online.why.empty()) log("[error] 온라인 연결을 쓸 수 없음: " + online.why);
    }

    Input input(editor.game_input(), window);
    scene::RenderTargets targets;
    bool running = true;
    uint64_t log_seen = 0;
    std::vector<double> times;  // 검사: 프레임 시간(ms)
    const Uint64 start = SDL_GetTicksNS();
    Uint64 last = start;
    while (running) {
      SDL_Event e;
      while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) running = false;
        if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
            (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT)))) {
          SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
          continue;
        }
        // 웹뷰가 UI 영역의 마우스를 먼저 가져가므로, 여기 오는 마우스는 3D 화면 몫이다
        viewer::sdl_event_to_imgui(e);
        input.event(e);
      }
      int w = 0, h = 0, lw = 0, lh = 0;
      SDL_GetWindowSizeInPixels(window, &w, &h);
      SDL_GetWindowSize(window, &lw, &lh);
      if (w <= 0 || h <= 0 || lw <= 0 || lh <= 0 || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED)) {
        SDL_Delay(16);
        last = SDL_GetTicksNS();  // 접어 둔 시간은 게임에 흐르지 않는다
        continue;
      }
      if (!targets.ensure(*device, uint32_t(w), uint32_t(h))) {
        log("[error] 타깃을 만들지 못함: " + device->last_error());
        ok = false;
        break;
      }
      const Uint64 now = SDL_GetTicksNS();
      const double frame_ms = double(now - last) * 1e-6;
      last = now;
      editor.record_frame(frame_ms);
      if (args.frames > 0 && frame > 30) times.push_back(frame_ms);
      view.begin_frame(float(lw), float(lh), float(w) / float(lw), float(frame_ms * 1e-3));
      view.draw_scene(targets);
      if (!view.render(targets.color) || !device->present(targets.color, targets.width, targets.height)) {
        log("[error] 그리지 못함: " + (view.error().empty() ? device->last_error() : view.error()));
        ok = false;
        break;
      }
      ++frame;
      // 검사: 멈춘 것인지 느린 것인지 기록만 보고 알 수 있게 (1, 2, 3장째와 10장마다)
      if (args.frames > 0 && (frame <= 3 || frame % 10 == 0))
        std::fprintf(stderr, "%d장째, %.1f초\n", frame, double(SDL_GetTicksNS() - start) * 1e-9);
      state.width = targets.width;
      state.height = targets.height;
      state.frames = uint64_t(frame);
      if (playing && frame == 1) {  // 첫 프레임이 카메라를 시작 자리에 놓았다
        Json a = Json::object();
        a.set("mode", mode);
        run("play.start", a);
        if (!error.empty() && mode != "walk") {
          log("[warn] " + mode + " 방식으로 시작하지 못해 걷기로: " + error);
          a.set("mode", "walk");
          run("play.start", a);
        }
        if (!error.empty()) {
          log("[error] 플레이를 시작하지 못함: " + error);
          ok = false;
          break;
        }
      }
      kernel.frame();
      for (const editor::LogEntry& l : editor.log()) {
        if (l.seq <= log_seen) continue;
        log_seen = l.seq;
        if (l.level == "info") continue;
        problems.push(l.level + ": " + l.message);
        log("[" + l.level + "] " + l.source + ": " + l.message);
      }
      const bool locked = input.sync_mouse();
      input.rumble();
      screens.frame(double(now - start) * 1e-9, {uint64_t(frame), frame_ms, targets.width, targets.height}, !locked);
      online.frame();
      if (args.frames > 0 && frame >= args.frames) {
        const bool waiting_page = args.expect_ui && screens.shown() > 0 && screens.messages() == 0;
        if (!waiting_page) running = false;
        else if (double(now - start) * 1e-9 > 20.0) {
          log("[error] 페이지가 20초 안에 엔진에 메시지를 보내지 않음");
          ok = false;
          running = false;
        }
      }
    }

    if (ok && !args.png.empty())
      device->read_texture(targets.color, [&](bool read_ok, std::span<const uint8_t> rgba) {
        if (!read_ok || !image::write_png(args.png, rgba, targets.width, targets.height)) {
          log("[error] 그림을 저장하지 못함: " + args.png);
          ok = false;
        }
      });
    if (!args.report.empty()) {
      std::sort(times.begin(), times.end());
      auto at = [&](double q) { return times.empty() ? 0.0 : times[size_t(q * double(times.size() - 1))]; };
      Json r = Json::object(), ms = Json::object();
      r.set("name", game.name);
      r.set("backend", state.backend);
      r.set("adapter", state.adapter);
      r.set("scene", editor.scene().name());
      r.set("frames", double(frame));
      ms.set("median", at(0.5));
      ms.set("p95", at(0.95));
      ms.set("max", at(1.0));
      r.set("frame_ms", std::move(ms));
      r.set("render", run("render.info", Json::object()));
      r.set("gpu", run("perf.gpu", Json::object()));
      r.set("play", run("play.state", Json::object()));
      r.set("screens", double(screens.shown()));
      r.set("page_messages", double(screens.messages()));
      r.set("screen_error", screens.why);
      r.set("problems", problems);
      std::ofstream(fs::path(std::u8string(args.report.begin(), args.report.end())), std::ios::trunc) << r.stringify() << "\n";
    }
    online.clear();
    screens.clear();
    state.view = nullptr;
  }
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
