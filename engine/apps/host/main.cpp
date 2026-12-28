// prism_editor_host: 에디터 엔진을 네이티브(맥은 Metal, 윈도우·리눅스는 Vulkan)로 돌리는 호스트.
// Electron 에디터의 main 프로세스가 띄운다. 웹(WASM·WebGPU) 엔진과 같은 명령·같은 변경 묶음을 내고,
// 3D 뷰(에디터 오버레이 포함)를 창 없이 그려 그림 파일로 넘긴다. 소리도 이 프로그램이 낸다.
// 네이티브에서만 되는 패스(광선 질의 등)가 그대로 보인다.
//
//   prism_editor_host [--in 요청] [--out 답] [--frames 그림파일 | fd:N] [--frame-out 그림답] [--journal 파일] [--no-gpu | --need-gpu]
//     --frames fd:N: 그림을 파일 대신 물려받은 소켓으로 보낸다 (맥·리눅스 에디터. --frame-out과 같이 쓴다)
//     요청·답·그림답은 관이다: 맥·리눅스는 부른 쪽이 만든 FIFO, 윈도우는 이 프로그램이 만드는 이름 있는 파이프.
//     --in/--out이 없으면 stdin/stdout. 로그는 stderr로 간다.
//     --journal: 저장 안 한 작업을 때때로 이 파일에 적는다. 갑자기 끝나면 --rescue로 되살린다
//     --no-gpu: 장치를 찾지 않고 명령만 받는다 (검사용), --need-gpu: 3D 뷰를 그릴 수 없으면 까닭을 적고 3으로 끝난다
//   prism_editor_host --no-gpu --rescue <journal> <나갈 .prism>
//     적어 둔 작업을 프로젝트 파일 하나로 만들고 끝난다
// 말은 host_protocol.hpp.
#include <imgui.h>
#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#endif
#if PRISM_HOST_AUDIO
#include <SDL3/SDL.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "change_stamp.hpp"
#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "host_protocol.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace {

using prism::host::Json;

// 키 코드(KeyboardEvent.code) → ImGui 키 (웹 판 main_web.cpp와 같은 표)
ImGuiKey key_of(const std::string& c) {
  if (c.size() == 4 && c.compare(0, 3, "Key") == 0 && c[3] >= 'A' && c[3] <= 'Z') return ImGuiKey(ImGuiKey_A + (c[3] - 'A'));
  if (c.size() == 6 && c.compare(0, 5, "Digit") == 0 && c[5] >= '0' && c[5] <= '9') return ImGuiKey(ImGuiKey_0 + (c[5] - '0'));
  if (c.size() >= 2 && c.size() <= 3 && c[0] == 'F') {
    const int n = std::atoi(c.c_str() + 1);
    if (n >= 1 && n <= 12) return ImGuiKey(ImGuiKey_F1 + (n - 1));
  }
  static const struct {
    const char* code;
    ImGuiKey key;
  } table[] = {
      {"Tab", ImGuiKey_Tab}, {"ArrowLeft", ImGuiKey_LeftArrow}, {"ArrowRight", ImGuiKey_RightArrow},
      {"ArrowUp", ImGuiKey_UpArrow}, {"ArrowDown", ImGuiKey_DownArrow}, {"PageUp", ImGuiKey_PageUp},
      {"PageDown", ImGuiKey_PageDown}, {"Home", ImGuiKey_Home}, {"End", ImGuiKey_End}, {"Insert", ImGuiKey_Insert},
      {"Delete", ImGuiKey_Delete}, {"Backspace", ImGuiKey_Backspace}, {"Space", ImGuiKey_Space},
      {"Enter", ImGuiKey_Enter}, {"NumpadEnter", ImGuiKey_KeypadEnter}, {"Escape", ImGuiKey_Escape},
      {"Quote", ImGuiKey_Apostrophe}, {"Comma", ImGuiKey_Comma}, {"Minus", ImGuiKey_Minus}, {"Period", ImGuiKey_Period},
      {"Slash", ImGuiKey_Slash}, {"Semicolon", ImGuiKey_Semicolon}, {"Equal", ImGuiKey_Equal},
      {"BracketLeft", ImGuiKey_LeftBracket}, {"Backslash", ImGuiKey_Backslash}, {"BracketRight", ImGuiKey_RightBracket},
      {"Backquote", ImGuiKey_GraveAccent}, {"ShiftLeft", ImGuiKey_LeftShift}, {"ShiftRight", ImGuiKey_RightShift},
      {"ControlLeft", ImGuiKey_LeftCtrl}, {"ControlRight", ImGuiKey_RightCtrl}, {"AltLeft", ImGuiKey_LeftAlt},
      {"AltRight", ImGuiKey_RightAlt}, {"MetaLeft", ImGuiKey_LeftCtrl}, {"MetaRight", ImGuiKey_RightCtrl}};
  for (const auto& t : table)
    if (c == t.code) return t.key;
  return ImGuiKey_None;
}

// 창 없이 그린다: 장치, 도시, 에디터 화면, 그릴 곳
struct ViewRenderer final : prism::host::Renderer {
  std::unique_ptr<prism::gpu::Device> device;
  prism::scene::CityRenderer city;
  prism::viewer::ViewerState state;
  prism::viewer::EditorView view;
  prism::scene::RenderTargets targets;
  prism::editor::Editor* editor = nullptr;
  using Clock = std::chrono::steady_clock;
  Clock::time_point began{}, ended{};  // 지난 프레임을 시작한 때와 다 그린 때
  bool free_run = false;               // 지난 프레임을 제한 없이 그렸다
  std::vector<Json> pending;  // 다음 프레임에 넣을 입력 (ImGui 컨텍스트는 begin_frame이 고른다)

  bool init(prism::Kernel& kernel, prism::editor::Editor& ed, std::string* error) {
    editor = &ed;
    device = prism::gpu::create_native_device({}, error);
    if (!device) return false;
    state.backend = device->info().backend == prism::gpu::Backend::Metal ? "metal" : "vulkan";
    state.adapter = device->info().adapter;
    state.hardware_rays = device->ray_query();
    if (!city.init(*device, error)) return false;
    state.city = &city;  // 이 뒤로 뷰어 명령이 이 상태를 쓴다
    prism::viewer::register_commands(kernel, state);
    if (!view.init(*device, ed, state.orbit, prism::scene::kCityBase, city, error)) return false;
    state.view = &view;
    viewing = true;
    view.ui().host_mode = true;              // 창 틀은 Electron(HTML)이 그린다
    view.viewport().html_chrome = true;      // 3D 뷰 도구 줄·플레이 막대도 HTML
    ed.can_uncap = true;                     // 창에 바로 그리지 않아 화면 주사율을 기다릴 일이 없다
    return true;
  }

  void input(const Json& e) override { pending.push_back(e); }

  void apply_input() {
    ImGuiIO& io = ImGui::GetIO();
    for (const Json& e : pending) {
      const std::string t = e.str("t");
      if (t == "move") io.AddMousePosEvent(float(e.num("x", 0)), float(e.num("y", 0)));
      else if (t == "look") view.viewport().look_motion(e.num("dx", 0), e.num("dy", 0));
      else if (t == "button") {
        const int b = int(e.num("b", 0));
        const int ib = b == 0 ? 0 : b == 2 ? 1 : b == 1 ? 2 : -1;  // 브라우저 0 왼 1 가운데 2 오른 → ImGui 0 왼 1 오른 2 가운데
        if (ib >= 0) io.AddMouseButtonEvent(ib, e.flag("down", false));
      } else if (t == "wheel") {
        prism::ui::ScrollEvent s;
        s.dx = e.num("dx", 0);
        s.dy = e.num("dy", 0);
        s.tick_x = e.num("wx", 0);
        s.tick_y = e.num("wy", 0);
        s.lines = e.flag("lines", false);
        s.ctrl = e.flag("ctrl", false) || e.flag("meta", false);
        s.shift = e.flag("shift", false);
        s.time_ms = e.num("time", 0);
        view.viewport().scroll(s);
      }
      else if (t == "key") {
        io.AddKeyEvent(ImGuiMod_Ctrl, e.flag("ctrl", false) || e.flag("meta", false));
        io.AddKeyEvent(ImGuiMod_Shift, e.flag("shift", false));
        io.AddKeyEvent(ImGuiMod_Alt, e.flag("alt", false));
        if (const ImGuiKey k = key_of(e.str("code")); k != ImGuiKey_None) io.AddKeyEvent(k, e.flag("down", false));
        if (const std::string s = e.str("s"); !s.empty()) io.AddInputCharactersUTF8(s.c_str());
      } else if (t == "text") io.AddInputCharactersUTF8(e.str("s").c_str());
      else if (t == "focus") io.AddFocusEvent(e.flag("on", true));
    }
    pending.clear();
  }

  bool begin(float width, float height, float ratio, float dt, std::string* why) override {
    const uint32_t w = uint32_t(width * ratio + 0.5f), h = uint32_t(height * ratio + 0.5f);
    if (!targets.ensure(*device, w, h)) {
      *why = "그릴 곳을 만들지 못함: " + device->last_error();
      return false;
    }
    // 입력은 begin_frame 앞에: begin_frame이 우리 ImGui 컨텍스트를 고르므로, 처음 한 번은 그 뒤에 쌓여도 다음 프레임에 들어간다
    if (ImGui::GetCurrentContext()) apply_input();
    const auto start = Clock::now();
    const auto ms = [](Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); };
    if (began != Clock::time_point{}) {
      const double gap = ms(start - began);
      if (start - ended < std::chrono::milliseconds(500)) editor->record_frame(gap);  // 3D 뷰가 숨어 쉰 시간은 프레임 시간이 아니다
      // 제한을 풀면 에디터가 청하지 않은 프레임이 사이에 끼므로, 흐른 시간은 에디터의 dt 대신 여기서 잰다 (끈 바로 뒤의 프레임까지)
      if (free_run || editor->uncapped()) dt = float(std::min(0.25, gap / 1000.0));
    }
    free_run = editor->uncapped();
    began = start;
    view.begin_frame(width, height, ratio, dt);
    view.draw_scene(targets);
    if (!view.render(targets.color)) {
      *why = "UI 그리기 실패: " + view.error();
      return false;
    }
    state.width = w;
    state.height = h;
    ++state.frames;
    const bool sent = device->start_read(targets.color);
    editor->record_cpu(ms(Clock::now() - start));
    if (sent) return true;
    *why = "그림을 읽지 못함: " + device->last_error();
    return false;
  }
  bool ready() override { return device->read_ready(); }
  bool finish(const Sink& sink, std::string* why) override {
    const uint32_t w = state.width, h = state.height;
    bool read = false, ok = false;
    device->finish_read([&](bool good, std::span<const uint8_t> rgba) {
      read = good && rgba.size() >= size_t(w) * h * 4;
      if (read) ok = sink(w, h, rgba.first(size_t(w) * h * 4));
    });
    ended = Clock::now();
    if (!read) {
      *why = "그림을 읽지 못함: " + device->last_error();
      return false;
    }
    return ok;
  }

  bool viewing = false;  // view.init까지 됐다
  ~ViewRenderer() override {
    if (viewing) view.shutdown();
  }
};

std::string take(char* p) {
  std::string s = p ? p : "";
  prism_string_free(p);
  return s;
}

// 저장 안 한 작업을 적어 둔다: 고친 뒤 손을 멈춘 때, 계속 고치고 있으면 적는 데 걸린 시간의 30배마다 (끊김을 3% 안으로)
class Journal {
public:
  explicit Journal(std::string path) : path_(std::move(path)) {}
  void tick(prism::editor::Editor& ed) {
    if (path_.empty() || ed.playing()) return;  // 플레이 중 상태는 적지 않는다
    const auto now = Clock::now();
    uint64_t rev = ed.asset_changes() * 1000003ull + ed.history_pos() * 31ull + ed.history().size();
    for (const auto& n : ed.scene_order())
      if (auto* sc = ed.scene(n)) rev = rev * 1000003ull + sc->revision();
    if (rev != seen_) {
      seen_ = rev;
      changed_ = now;
    }
    if (seen_ == written_) return;
    const auto idle = now - changed_, since = now - last_;
    // 적는 값이 싼 씬은 고치는 중에도 자주 적는다. 비싼 씬은 끌기가 끊기지 않게 드물게
    const auto busy_gap = cost_ < std::chrono::milliseconds(10) ? Clock::duration(std::chrono::milliseconds(200))
                                                                : std::max<Clock::duration>(std::chrono::seconds(5), cost_ * 30);
    if (idle < std::chrono::milliseconds(700) ? since < busy_gap : since < std::max<Clock::duration>(std::chrono::seconds(1), cost_ * 10)) return;
    std::string error;
    // 못 적으면 (윈도우에서 다른 프로그램이 파일을 쥐고 있거나 디스크가 찼다) 적은 것으로 치지 않고 다음 차례에 다시 한다
    const bool ok = ed.write_work(path_, &error);
    if (ok) written_ = seen_;
    else if (!told_) std::fprintf(stderr, "[host] 작업을 적어 두지 못함: %s\n", error.c_str());
    told_ = !ok;  // 못 적는 동안 거듭 알리지 않는다
    last_ = Clock::now();
    cost_ = last_ - now;
  }
  // 아직 적지 못한 것이 있다: 요청이 없어도 tick을 불러야 한다
  bool waiting() const { return seen_ != written_; }

private:
  using Clock = std::chrono::steady_clock;
  std::string path_;
  uint64_t seen_ = 0, written_ = 0;
  Clock::time_point changed_{}, last_{};
  Clock::duration cost_{};
  bool told_ = false;
};

// 답이 없는 그리기를 끊는다: GPU가 멈추면 에디터까지 끝없이 기다린다. 넘기면 프로그램을 끝내고, 에디터는 적어 둔 작업으로 이어 간다.
// 끝낼 때(닫기 요청 뒤)에도 같은 까닭으로 시간을 둔다.
class Watchdog {
public:
  Watchdog() : thread_([this] {
    while (!stop_.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(200));
      const int64_t until = until_.load();
      if (until && now() > until) {
        std::fprintf(stderr, "[host] 그래픽 장치가 답하지 않아 끝냄\n");
        std::fflush(stderr);
        std::_Exit(3);
      }
    }
  }) {}
  ~Watchdog() {
    stop_.store(true);
    thread_.join();
  }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;
  void arm(int seconds) { until_.store(now() + int64_t(seconds) * 1000); }
  void disarm() { until_.store(0); }

private:
  static int64_t now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  std::atomic<int64_t> until_{0};
  std::atomic<bool> stop_{false};
  std::thread thread_;  // 위의 것이 다 만들어진 뒤에 돈다
};

// 소리: 스피커를 열고 에디터 섞개에서 당겨 간다 (prism_viewer와 같은 길). 장치가 없으면 소리 없이 돈다
struct Audio {
  explicit Audio([[maybe_unused]] prism::editor::Editor& editor) {
#if PRISM_HOST_AUDIO
    if (std::getenv("PRISM_NO_AUDIO") || !SDL_InitSubSystem(SDL_INIT_AUDIO)) return;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, 48000};
    auto pull = [](void* user, SDL_AudioStream* to, int additional, int) {
      if (additional <= 0) return;
      auto* self = static_cast<Audio*>(user);
      const int frames = additional / int(2 * sizeof(float));
      if (self->buf.size() < size_t(frames) * 2) self->buf.resize(size_t(frames) * 2);
      self->ed->audio().mix(self->buf.data(), frames, 48000);
      SDL_PutAudioStreamData(to, self->buf.data(), frames * int(2 * sizeof(float)));
    };
    ed = &editor;
    stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, pull, this);
    if (stream && SDL_ResumeAudioStreamDevice(stream)) editor.audio().set_device(true, 48000);
#endif
  }
  ~Audio() {
#if PRISM_HOST_AUDIO
    if (stream) {
      ed->audio().set_device(false, 0);
      SDL_DestroyAudioStream(stream);
    }
    SDL_Quit();
#endif
  }
  Audio(const Audio&) = delete;
  Audio& operator=(const Audio&) = delete;
#if PRISM_HOST_AUDIO
  prism::editor::Editor* ed = nullptr;
  SDL_AudioStream* stream = nullptr;
  std::vector<float> buf;
#endif
};

// 관을 연다. 윈도우는 여기서 만들고 에디터가 붙기를 기다린다 (이 컴퓨터 안에서만, 한 번만 붙을 수 있다)
std::FILE* open_channel(const std::string& path, const char* mode) {
#if defined(_WIN32)
  if (path.rfind("\\\\.\\pipe\\", 0) == 0) {
    const HANDLE h = CreateNamedPipeA(path.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE,
                                      PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 16, 1 << 16, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return nullptr;
    if (!ConnectNamedPipe(h, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) {
      CloseHandle(h);
      return nullptr;
    }
    const bool write = mode[0] == 'w';
    const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(h), (write ? _O_WRONLY : _O_RDONLY) | _O_BINARY);
    return fd < 0 ? nullptr : _fdopen(fd, write ? "wb" : "rb");
  }
#endif
  return std::fopen(path.c_str(), mode);
}

// 그림 답과 픽셀을 따로 도는 스레드가 보낸다: 에디터 main이 명령 답을 막고 기다리는 동안에는 소켓을 읽지 못하므로,
// 여기서 막혀도 명령에는 답해야 서로 물리지 않는다. 버퍼는 돌려 쓴다 (에디터는 두 장까지만 겹쳐 묻는다)
class FrameOut {
public:
  FrameOut(std::FILE* done, int fd) : done_(done), fd_(fd), thread_([this] { run(); }) {}
  ~FrameOut() {
    {
      std::unique_lock lock(mutex_);
      changed_.wait_for(lock, std::chrono::seconds(2), [this] { return (queue_.empty() && !busy_) || failed_; });  // 보내던 것은 마저
      stop_ = true;
#if !defined(_WIN32)
      if (busy_) ::shutdown(fd_, SHUT_RDWR);  // 받는 쪽이 읽지 않는다: 막힌 쓰기를 푼다
#endif
    }
    changed_.notify_all();
    thread_.join();
  }
  FrameOut(const FrameOut&) = delete;
  FrameOut& operator=(const FrameOut&) = delete;

  // 다음 send의 답에 딸린 픽셀
  bool pixels(std::span<const uint8_t> head, std::span<const uint8_t> rgba) {
    {
      std::lock_guard lock(mutex_);
      if (failed_) return false;
      if (!spare_.empty()) {
        next_ = std::move(spare_.back());
        spare_.pop_back();
      }
    }
    next_.resize(head.size() + rgba.size());
    std::memcpy(next_.data(), head.data(), head.size());
    std::memcpy(next_.data() + head.size(), rgba.data(), rgba.size());
    return true;
  }
  bool send(std::string text) {
    text += '\n';
    std::lock_guard lock(mutex_);
    if (failed_) return false;
    queue_.push_back({std::move(text), std::exchange(next_, {})});
    changed_.notify_all();
    return true;
  }

private:
  struct Item {
    std::string text;
    std::vector<uint8_t> pixels;
  };
  void run() {
    std::unique_lock lock(mutex_);
    for (;;) {
      changed_.wait(lock, [this] { return stop_ || !queue_.empty(); });
      if (stop_) return;
      Item item = std::move(queue_.front());
      queue_.pop_front();
      busy_ = true;
      lock.unlock();
      const bool ok = std::fwrite(item.text.data(), 1, item.text.size(), done_) == item.text.size() && std::fflush(done_) == 0 && write_all(item.pixels);
      lock.lock();
      busy_ = false;
      failed_ = failed_ || !ok;
      if (!item.pixels.empty() && spare_.size() < 2) spare_.push_back(std::move(item.pixels));
      changed_.notify_all();
    }
  }
  bool write_all(std::span<const uint8_t> b) const {
#if defined(_WIN32)
    return b.empty();
#else
    while (!b.empty()) {
      const ssize_t n = ::write(fd_, b.data(), b.size());
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return false;
      b = b.subspan(size_t(n));
    }
    return true;
#endif
  }

  std::FILE* done_;
  int fd_;
  std::mutex mutex_;
  std::condition_variable changed_;
  std::deque<Item> queue_;
  std::vector<uint8_t> next_;
  std::vector<std::vector<uint8_t>> spare_;
  bool busy_ = false, failed_ = false, stop_ = false;
  std::thread thread_;  // 위의 것이 다 만들어진 뒤에 돈다
};

}  // namespace

// 한 줄을 읽는다. 맥의 std::ifstream은 버퍼(4KB)가 다 찰 때까지 기다려, 관(FIFO)으로 온 짧은 요청에서 멈춘다.
// getc는 온 만큼만 받는다.
bool read_line(std::FILE* in, std::string& line) {
  line.clear();
  for (int c = 0; (c = std::getc(in)) != EOF;) {
    if (c == '\n') return true;
    line.push_back(static_cast<char>(c));
  }
  return !line.empty();
}

// 요청을 따로 읽어 쌓는다. GPU가 그리는 동안에도 명령에 바로 답해, 에디터 화면이 그리기를 기다리지 않게 한다.
class Inbox {
public:
  explicit Inbox(std::FILE* in) : thread_([this, in] {
    for (std::string line; read_line(in, line);) {
      const bool last = line.find("\"quit\":true") != std::string::npos;
      std::unique_lock lock(mutex_);
      lines_.push_back(std::move(line));
      changed_.notify_all();
      if (!last) continue;
      changed_.wait(lock, [this] { return settled_ || stop_; });  // 정말 끝내라는 말이면 더 읽지 않는다 (통로가 안 닫혀도 끝난다)
      if (stop_) break;
      settled_ = false;
    }
    std::lock_guard lock(mutex_);
    closed_ = true;
    changed_.notify_all();
  }) {}
  ~Inbox() {
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
    }
    changed_.notify_all();
    thread_.join();
  }
  Inbox(const Inbox&) = delete;
  Inbox& operator=(const Inbox&) = delete;

  enum class Got { Line, Nothing, Closed };
  // 다음 요청. 명령이 그림보다 먼저다. drawing이면 그림 요청은 두고, 올 것이 없으면 잠깐만 기다린다.
  // peek이면 와 있는 것만 보고, nap이면 0.2초까지만 기다린다
  Got next(std::string& line, bool drawing, bool peek, bool nap) {
    std::unique_lock lock(mutex_);
    const auto pick = [&] {
      auto it = std::find_if(lines_.begin(), lines_.end(), [](const std::string& l) { return !prism::host::Host::is_frame(l); });
      return it == lines_.end() && !drawing ? lines_.begin() : it;
    };
    const auto any = [&] { return pick() != lines_.end() || closed_; };
    if (drawing) changed_.wait_for(lock, std::chrono::microseconds(300), any);
    else if (!peek && nap) changed_.wait_for(lock, std::chrono::milliseconds(200), any);
    else if (!peek) changed_.wait(lock, any);
    const auto it = pick();
    if (it == lines_.end()) return closed_ && !drawing ? Got::Closed : Got::Nothing;
    line = std::move(*it);
    lines_.erase(it);
    return Got::Line;
  }
  // 받은 줄을 다 처리했다
  void settled(const std::string& line) {
    if (line.find("\"quit\":true") == std::string::npos) return;
    std::lock_guard lock(mutex_);
    settled_ = true;
    changed_.notify_all();
  }

private:
  std::mutex mutex_;
  std::condition_variable changed_;
  std::deque<std::string> lines_;
  bool closed_ = false, settled_ = false, stop_ = false;
  std::thread thread_;  // 위의 것이 다 만들어진 뒤에 돈다
};

int main(int argc, char** argv) {
  std::string in_path, out_path, frames_path, done_path, journal_path, rescue_from, rescue_to;
  bool gpu = true, need_gpu = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--in" && i + 1 < argc) in_path = argv[++i];
    else if (a == "--out" && i + 1 < argc) out_path = argv[++i];
    else if (a == "--frames" && i + 1 < argc) frames_path = argv[++i];
    else if (a == "--frame-out" && i + 1 < argc) done_path = argv[++i];
    else if (a == "--journal" && i + 1 < argc) journal_path = argv[++i];
    else if (a == "--rescue" && i + 2 < argc) {
      rescue_from = argv[++i];
      rescue_to = argv[++i];
    } else if (a == "--no-gpu") gpu = false;
    else if (a == "--need-gpu") need_gpu = true;
    else {
      std::fprintf(stderr, "쓰는 법: prism_editor_host [--in 요청] [--out 답] [--frames 그림파일] [--frame-out 그림답] [--journal 파일] "
                           "[--no-gpu | --need-gpu] [--rescue 적어 둔 작업 나갈.prism]\n");
      return 2;
    }
  }
  int pixels_fd = -1;
#if !defined(_WIN32)
  if (frames_path.starts_with("fd:")) {
    pixels_fd = std::atoi(frames_path.c_str() + 3);
    if (pixels_fd < 3 || done_path.empty()) {
      std::fprintf(stderr, "[host] --frames fd:N은 N이 3 이상이고 --frame-out이 있어야 한다\n");
      return 2;
    }
    frames_path.clear();
  }
  std::signal(SIGPIPE, SIG_IGN);  // 에디터가 먼저 끝나면 쓰기가 실패로 돌아오게 한다: 그때 하던 작업을 복구 파일에 적고 끝난다
#endif
  Watchdog watchdog;  // 에디터보다 오래 산다: 끝낼 때 복구 파일을 쓰다 멈추는 것도 본다
  prism::Kernel kernel;
  std::string error;
  if (!kernel.plugins().add_builtin(&error) || !kernel.plugins().start(&error)) {
    std::fprintf(stderr, "[host] 플러그인을 올리지 못함: %s\n", error.c_str());
    return 1;
  }
  prism::editor::Editor editor(kernel);
  editor.use_data_dir(prism::editor::Editor::default_data_dir());
  if (!rescue_from.empty()) {
    if (editor.rescue_work(rescue_from, rescue_to, &error)) {
      std::fflush(nullptr);
      std::_Exit(0);  // 살린 씬을 이 프로그램의 "저장 안 한 작업"으로 또 남기지 않는다
    }
    std::fprintf(stderr, "[host] %s\n", error.c_str());
    std::_Exit(1);
  }
  // 그리개는 실패해도 main 끝까지 둔다: 뷰어 명령(viewer.*)이 그 상태를 가리킨다
  auto view = std::make_unique<ViewRenderer>();
  ViewRenderer* renderer = nullptr;
  if (gpu) {
    if (view->init(kernel, editor, &error)) renderer = view.get();
    else if (need_gpu) {
      std::fprintf(stderr, "[host] 그래픽 장치를 쓰지 못함: %s\n", error.c_str());
      return 3;
    } else std::fprintf(stderr, "[host] 3D 뷰를 그리지 못해 명령만 받는다: %s\n", error.c_str());
  }
  if (!view->state.city) {
    // 장치가 없어 뷰어 명령을 못 올렸다: 웹 판과 같은 목록이 되게 상태만으로 올린다
    view->state.backend = "none";
    prism::viewer::register_commands(kernel, view->state);
  }
  prism::viewer::ChangeStamp stamp;
  prism::host::Host host(
      {.call = [](const std::string& name, const std::string& args, const std::string& origin) {
         return take(prism_command_call_as(name.c_str(), args.c_str(), origin.c_str()));
       },
       .list = [] { return take(prism_command_list()); },
       .changes = [&] { return stamp.next(editor); },
       .tick = [&] { kernel.frame(); }},
      renderer, frames_path);

  std::FILE* in = in_path.empty() ? stdin : open_channel(in_path, "rb");
  std::FILE* out = out_path.empty() ? stdout : open_channel(out_path, "wb");
  std::FILE* done = done_path.empty() ? out : open_channel(done_path, "wb");
  if (!in || !out || !done) {
    std::fprintf(stderr, "[host] 요청·답 통로를 열지 못함\n");
    return 1;
  }
  std::fprintf(stderr, "[host] 준비됨 (%s%s%s)\n", renderer ? view->state.backend.c_str() : "장치 없음", renderer ? ", " : "", view->state.adapter.c_str());
  std::unique_ptr<FrameOut> frames;
  if (pixels_fd >= 0) {
    frames = std::make_unique<FrameOut>(done, pixels_fd);
    host.send_frames_to([&](auto head, auto rgba) { return frames->pixels(head, rgba); });
  }
  std::unique_ptr<Audio> audio;
  if (renderer) audio = std::make_unique<Audio>(editor);
  Journal journal(journal_path);
  const auto send = [](std::FILE* to, std::string text) {
    text += '\n';
    return std::fwrite(text.data(), 1, text.size(), to) == text.size() && std::fflush(to) == 0;  // 거짓이면 에디터가 끝났다
  };
  const auto send_done = [&](std::string text) { return frames ? frames->send(std::move(text)) : send(done, std::move(text)); };
  {
    Inbox inbox(in);
    std::string line;
    // 최대 FPS 재기 (perf.uncap): 에디터가 청한 그림 사이를 스스로 그린 프레임으로 채운다.
    // 에디터가 0.5초 동안 청하지 않으면 (3D 뷰를 닫았거나 창을 내렸다) 쉰다
    using Clock = std::chrono::steady_clock;
    Clock::time_point asked{};
    for (bool ok = true; ok && !host.done();) {
      if (host.drawing() && host.frame_ready()) {
        const std::string reply = host.finish_frame();
        if (!reply.empty()) {
          ok = send_done(reply);
          asked = Clock::now();
        }
        watchdog.disarm();
        journal.tick(editor);
        continue;
      }
      const bool free_run = !host.drawing() && editor.uncapped() && Clock::now() - asked < std::chrono::milliseconds(500);
      const Inbox::Got got = inbox.next(line, host.drawing(), free_run, journal.waiting());
      if (got == Inbox::Got::Closed) break;
      if (got == Inbox::Got::Nothing && free_run) {
        watchdog.arm(180);
        if (!host.repeat_frame()) asked = {};  // 못 그리면 에디터가 다시 청할 때까지 쉰다
        continue;
      }
      if (got == Inbox::Got::Nothing && !host.drawing()) journal.tick(editor);
      if (got == Inbox::Got::Nothing || line.empty()) continue;
      // 명령은 오래 걸려도 된다(큰 모델 가져오기). 그림만 시간을 본다
      if (prism::host::Host::is_frame(line)) watchdog.arm(180);
      else watchdog.disarm();
      prism::host::Host::Frame frame;
      const std::string reply = host.handle(line, &frame);
      if (!frame.pending) ok = frame.asked ? send_done(reply) : send(out, reply);
      // 그리기 전에도 적는다: 고친 것을 처음 그리다가 멈추거나 죽는 일이 가장 흔하다. 그릴 장치가 없어도 적어 둔다
      if (!frame.pending) journal.tick(editor);
      if (host.drawing()) watchdog.arm(180);
      else watchdog.disarm();
      if (ok && !host.done()) inbox.settled(line);
    }
    if (host.drawing())
      if (std::string reply = host.finish_frame(); !reply.empty()) send_done(std::move(reply));  // 기다리는 쪽이 있으면 받는다
    if (!host.done()) watchdog.arm(30);  // 통로가 닫혔다: 읽는 쪽도 곧 끝난다
  }
  watchdog.arm(30);
  frames.reset();
  audio.reset();
  if (host.carried()) std::_Exit(0);  // 작업은 다른 엔진이 이어받았다: 복구 파일로 또 남기지 않는다
  return 0;
}
