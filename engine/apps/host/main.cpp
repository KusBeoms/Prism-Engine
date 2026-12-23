// prism_editor_host: 에디터 엔진을 네이티브(Vulkan)로 돌리는 호스트 (에디터 재구성 계획서 4단계).
// Electron 에디터의 main 프로세스가 띄운다. 웹(WASM·WebGPU) 엔진과 같은 명령·같은 변경 묶음을 내고,
// 3D 뷰(에디터 오버레이 포함)를 창 없이 Vulkan으로 그려 그림 파일로 넘긴다 (방식 B: 복사).
// 네이티브에서만 되는 패스(광선 질의 등)가 그대로 보인다.
//
//   prism_editor_host [--in 요청FIFO] [--out 답FIFO] [--frames 그림파일] [--no-gpu]
//     --in/--out이 없으면 stdin/stdout. 로그는 stderr로 간다.
//     --no-gpu: 장치를 찾지 않고 명령만 받는다 (검사용)
// 말은 host_protocol.hpp.
#include <imgui.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string>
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

// Vulkan으로 창 없이 그린다: 장치, 도시, 에디터 화면, 그릴 곳
struct VulkanRenderer final : prism::host::Renderer {
  std::unique_ptr<prism::gpu::Device> device;
  prism::scene::CityRenderer city;
  prism::viewer::ViewerState state;
  prism::viewer::EditorView view;
  prism::scene::RenderTargets targets;
  std::vector<Json> pending;  // 다음 프레임에 넣을 입력 (ImGui 컨텍스트는 begin_frame이 고른다)

  bool init(prism::Kernel& kernel, prism::editor::Editor& ed, std::string* error) {
    device = prism::gpu::create_native_device({}, error);
    if (!device) return false;
    state.backend = device->info().backend == prism::gpu::Backend::Metal ? "metal" : "vulkan";
    if (!city.init(*device, error)) return false;
    state.city = &city;  // 이 뒤로 뷰어 명령이 이 상태를 쓴다
    prism::viewer::register_commands(kernel, state);
    if (!view.init(*device, ed, state.orbit, prism::scene::kCityBase, city, error)) return false;
    state.view = &view;
    viewing = true;
    view.ui().host_mode = true;              // 창 틀은 Electron(HTML)이 그린다
    view.viewport().html_chrome = true;      // 3D 뷰 도구 줄·플레이 막대도 HTML
    return true;
  }

  void input(const Json& e) override { pending.push_back(e); }

  void apply_input() {
    ImGuiIO& io = ImGui::GetIO();
    for (const Json& e : pending) {
      const std::string t = e.str("t");
      if (t == "move") io.AddMousePosEvent(float(e.num("x", 0)), float(e.num("y", 0)));
      else if (t == "button") {
        const int b = int(e.num("b", 0));
        const int ib = b == 0 ? 0 : b == 2 ? 1 : b == 1 ? 2 : -1;  // 브라우저 0 왼 1 가운데 2 오른 → ImGui 0 왼 1 오른 2 가운데
        if (ib >= 0) io.AddMouseButtonEvent(ib, e.flag("down", false));
      } else if (t == "wheel") io.AddMouseWheelEvent(float(-e.num("dx", 0) / 100.0), float(-e.num("dy", 0) / 100.0));
      else if (t == "key") {
        io.AddKeyEvent(ImGuiMod_Ctrl, e.flag("ctrl", false) || e.flag("meta", false));
        io.AddKeyEvent(ImGuiMod_Shift, e.flag("shift", false));
        io.AddKeyEvent(ImGuiMod_Alt, e.flag("alt", false));
        if (const ImGuiKey k = key_of(e.str("code")); k != ImGuiKey_None) io.AddKeyEvent(k, e.flag("down", false));
      } else if (t == "text") io.AddInputCharactersUTF8(e.str("s").c_str());
      else if (t == "focus") io.AddFocusEvent(e.flag("on", true));
    }
    pending.clear();
  }

  bool frame(float width, float height, float ratio, float dt, std::vector<uint8_t>* out, uint32_t* pw, uint32_t* ph,
             std::string* why) override {
    const uint32_t w = uint32_t(width * ratio + 0.5f), h = uint32_t(height * ratio + 0.5f);
    if (!targets.ensure(*device, w, h)) {
      *why = "그릴 곳을 만들지 못함: " + device->last_error();
      return false;
    }
    // 입력은 begin_frame 앞에: begin_frame이 우리 ImGui 컨텍스트를 고르므로, 처음 한 번은 그 뒤에 쌓여도 다음 프레임에 들어간다
    if (ImGui::GetCurrentContext()) apply_input();
    view.begin_frame(width, height, ratio, dt);
    view.draw_scene(targets);
    if (!view.render(targets.color)) {
      *why = "UI 그리기 실패: " + view.error();
      return false;
    }
    state.width = w;
    state.height = h;
    ++state.frames;
    bool ok = false;
    device->read_texture(targets.color, [&](bool good, std::span<const uint8_t> rgba) {
      ok = good && rgba.size() >= size_t(w) * h * 4;
      if (ok) out->assign(rgba.begin(), rgba.begin() + std::ptrdiff_t(size_t(w) * h * 4));
    });
    if (!ok) {
      *why = "그림을 읽지 못함: " + device->last_error();
      return false;
    }
    *pw = w;
    *ph = h;
    return true;
  }

  bool viewing = false;  // view.init까지 됐다
  ~VulkanRenderer() override {
    if (viewing) view.shutdown();
  }
};

std::string take(char* p) {
  std::string s = p ? p : "";
  prism_string_free(p);
  return s;
}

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

int main(int argc, char** argv) {
  std::string in_path, out_path, frames_path;
  bool gpu = true;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--in" && i + 1 < argc) in_path = argv[++i];
    else if (a == "--out" && i + 1 < argc) out_path = argv[++i];
    else if (a == "--frames" && i + 1 < argc) frames_path = argv[++i];
    else if (a == "--no-gpu") gpu = false;
    else {
      std::fprintf(stderr, "쓰는 법: prism_editor_host [--in 요청] [--out 답] [--frames 그림파일] [--no-gpu]\n");
      return 2;
    }
  }
  prism::Kernel kernel;
  std::string error;
  if (!kernel.plugins().add_builtin(&error) || !kernel.plugins().start(&error)) {
    std::fprintf(stderr, "[host] 플러그인을 올리지 못함: %s\n", error.c_str());
    return 1;
  }
  prism::editor::Editor editor(kernel);
  editor.use_data_dir(prism::editor::Editor::default_data_dir());
  // 그리개는 실패해도 main 끝까지 둔다: 뷰어 명령(viewer.*)이 그 상태를 가리킨다
  auto vk = std::make_unique<VulkanRenderer>();
  VulkanRenderer* renderer = nullptr;
  if (gpu) {
    if (vk->init(kernel, editor, &error)) renderer = vk.get();
    else std::fprintf(stderr, "[host] 3D 뷰를 그리지 못해 명령만 받는다: %s\n", error.c_str());
  }
  if (!vk->state.city) {
    // 장치가 없어 뷰어 명령을 못 올렸다: 웹 판과 같은 목록이 되게 상태만으로 올린다
    vk->state.backend = "none";
    prism::viewer::register_commands(kernel, vk->state);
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

  std::FILE* in = in_path.empty() ? stdin : std::fopen(in_path.c_str(), "rb");
  std::ofstream fout;
  if (!out_path.empty()) fout.open(out_path, std::ios::binary);
  std::ostream& out = out_path.empty() ? std::cout : fout;
  if (!in || !out) {
    std::fprintf(stderr, "[host] 요청·답 통로를 열지 못함\n");
    return 1;
  }
  std::fprintf(stderr, "[host] 준비됨 (%s)\n", renderer ? "Vulkan" : "장치 없음");
  std::string line;
  while (!host.done() && read_line(in, line)) {
    if (line.empty()) continue;
    out << host.handle(line) << '\n';
    out.flush();
  }
  return 0;
}
