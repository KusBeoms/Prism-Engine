// 웹 뷰어: 브라우저 캔버스(#canvas)에 창 뷰어와 같은 도시와 에디터 화면(ImGui 패널)을 WebGPU로 그린다.
//   3D 뷰 조작(고르기·기즈모·카메라)은 창 뷰어와 같은 코드(ui::Viewport)가 한다. 조작 표는 docs/guide/editor.md.
//   맥의 Cmd는 Ctrl로 넣는다. 화면 저장은 PNG 내려받기로 끝난다.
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
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "change_stamp.hpp"
#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "image.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace {

constexpr const char* kCanvas = "#canvas";
constexpr int kCheckFrames = 30;
constexpr int kMaxInFlight = 3;  // 제한을 풀었을 때 GPU에 겹쳐 맡기는 프레임. 이만큼 밀리면 하나 끝날 때까지 기다린다

struct App {
  prism::Kernel kernel;
  prism::viewer::ViewerState state;
  // 에디터 코어: TS 에디터와 MCP 다리의 호출이 C++ 실행 취소 기록·MCP 규칙을 지난다.
  prism::editor::Editor editor{kernel};
  std::unique_ptr<prism::gpu::Device> device;
  prism::scene::CityRenderer city;
  prism::scene::RenderTargets targets;
  std::unique_ptr<prism::viewer::EditorView> view;
  double last_ms = 0;
  float dpr = 1.0f;
  uint32_t validation_errors = 0;
  bool check = false;
  bool host = false;      // --host: 바깥 HTML 에디터(editor-app)가 패널을 그린다. 캔버스는 3D 뷰만
  bool game = false;      // --game: 내보낸 게임. 편집 화면·에디터 저장소 없이 플레이만 돈다
  bool edit_panels = false;  // --edit-panels: 예전 ImGui 편집 화면 (기본은 디버그 화면만, 편집은 editor-app 브라우저 판)
  bool checking = false;  // 픽셀 읽기를 기다리는 중
  bool stopped = false;
  bool pump_posted = false;  // 다음 프레임(이어 그리기)을 이미 불러 두었다
  int in_flight = 0;         // 이어 그리기로 냈고 GPU가 아직 못 끝낸 프레임
  bool storage = false;   // /prism(IndexedDB)을 다 읽었다
  double synced_ms = 0;   // 마지막으로 IndexedDB에 쓴 때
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

// 설정·자동 저장·복구 파일은 /prism에 둔다. 브라우저를 닫아도 남도록 IndexedDB(IDBFS)에 이어 붙인다.
// 소리 (343·344): 첫 클릭·키에 AudioContext를 열고(브라우저는 사용자 동작 없이 소리를 막는다),
// ScriptProcessor가 에디터 섞개에서 두 채널을 당겨 간다.
EM_JS(void, install_audio, (), {
  const start = () => {
    if (Module.prismAudio) return;
    const Ctx = window.AudioContext || window.webkitAudioContext;
    if (!Ctx) return;
    const ctx = new Ctx();
    const frames = 2048;
    const node = ctx.createScriptProcessor(frames, 0, 2);
    const ptr = Module._malloc(frames * 2 * 4);
    node.onaudioprocess = (ev) => {
      const n = ev.outputBuffer.length;
      Module._prism_audio_mix(ptr, n, ctx.sampleRate);
      const src = HEAPF32.subarray(ptr >> 2, (ptr >> 2) + n * 2);
      const l = ev.outputBuffer.getChannelData(0), r = ev.outputBuffer.getChannelData(1);
      for (let i = 0; i < n; ++i) { l[i] = src[2 * i]; r[i] = src[2 * i + 1]; }
    };
    node.connect(ctx.destination);
    Module.prismAudio = { ctx, node };
    ctx.resume().then(() => Module._prism_audio_ready(ctx.sampleRate));
  };
  window.addEventListener('pointerdown', start, { once: false, capture: true });
  window.addEventListener('keydown', start, { once: false, capture: true });
});

EM_JS(void, mount_storage, (), {
  try {
    FS.mkdir('/prism');
    FS.mount(IDBFS, {}, '/prism');
  } catch (e) {
    console.warn('저장 폴더를 못 붙임', e);
  }
  FS.syncfs(true, (err) => {
    if (err) console.warn('저장 폴더를 못 읽음(이번에는 메모리에만 저장)', err);
    Module['_prism_storage_ready']();
  });
  const flush = () => FS.syncfs(false, () => {});
  window.addEventListener('pagehide', flush);
  document.addEventListener('visibilitychange', () => { if (document.visibilityState === 'hidden') flush(); });
});

EM_JS(void, sync_storage, (), {
  if (Module.prismSyncing) return;
  Module.prismSyncing = true;
  FS.syncfs(false, (err) => {
    Module.prismSyncing = false;
    if (err) console.warn('IndexedDB에 못 씀', err);
  });
});

void flush_downloads();

// 다음 프레임을 requestAnimationFrame 말고 바로 부른다. setTimeout은 겹치면 4 ms씩 늦춰져 쓰지 않는다
EM_JS(void, post_pump, (), {
  if (!Module.prismPump) {
    const c = new MessageChannel();
    c.port1.onmessage = () => Module['_prism_pump']();
    Module.prismPump = c.port2;
  }
  Module.prismPump.postMessage(0);
});
EM_JS(int, page_hidden, (), { return document.hidden ? 1 : 0; });

enum class Drawn { Yes, Hidden, Stopped };

// 한 프레임을 그려 캔버스에 낸다
Drawn draw_frame() {
  App& a = *g_app;
  // 캔버스의 CSS 크기 × 기기 픽셀 비율만큼 그린다(레티나에서도 또렷하게).
  double css_w = 0, css_h = 0;
  emscripten_get_element_css_size(kCanvas, &css_w, &css_h);
  const double dpr = emscripten_get_device_pixel_ratio();
  const int w = int(std::lround(css_w * dpr)), h = int(std::lround(css_h * dpr));
  if (w <= 0 || h <= 0) return Drawn::Hidden;
  int cur_w = 0, cur_h = 0;
  emscripten_get_canvas_element_size(kCanvas, &cur_w, &cur_h);
  if (cur_w != w || cur_h != h) emscripten_set_canvas_element_size(kCanvas, w, h);

  if (!a.targets.ensure(*a.device, uint32_t(w), uint32_t(h))) {
    a.stopped = true;
    if (a.check) finish("타깃을 만들지 못함: " + a.device->last_error(), 0);
    return Drawn::Stopped;
  }
  const double now = emscripten_get_now();
  const float dt = a.last_ms > 0 ? float((now - a.last_ms) / 1000.0) : 1.0f / 60.0f;
  a.last_ms = now;
  a.editor.record_frame(double(dt) * 1000.0);
  a.dpr = float(dpr);
  a.view->begin_frame(float(css_w), float(css_h), float(dpr), dt);
  a.view->draw_scene(a.targets);
  if (!a.view->render(a.targets.color)) {
    std::fprintf(stderr, "UI 그리기 실패: %s\n", a.view->error().c_str());
    a.stopped = true;
    if (a.check) finish("UI 그리기 실패: " + a.view->error(), 0);
    return Drawn::Stopped;
  }
  if (!a.device->present(a.targets.color, a.targets.width, a.targets.height)) {
    std::fprintf(stderr, "캔버스에 보이기 실패: %s\n", a.device->last_error().c_str());
    a.stopped = true;
    if (a.check) finish("캔버스에 보이기 실패: " + a.device->last_error(), 0);
    return Drawn::Stopped;
  }
  a.editor.record_cpu(emscripten_get_now() - now);
  a.state.width = a.targets.width;
  a.state.height = a.targets.height;
  ++a.state.frames;
  a.kernel.frame();
  flush_downloads();
  if (a.storage && (now - a.synced_ms > 10000.0 || (now - a.synced_ms > 500.0 && a.editor.take_storage_dirty()))) {  // 설정·자동 저장은 10초마다, 게임 저장은 바로 IndexedDB에 남긴다
    a.synced_ms = now;
    sync_storage();
  }
  if (a.check && !a.checking) {
    if (a.state.frames < uint64_t(kCheckFrames)) a.state.orbit.orbit(3.0, 0.0);
    else check_last_frame();
  }
  return Drawn::Yes;
}

// 이어 그리기 (perf.uncap). 화면에는 주사율마다 마지막 그림만 보이지만, 낸 프레임은 GPU가 모두 그린다.
// GPU가 kMaxInFlight개 밀리면 하나 끝날 때까지 내지 않으므로, 프레임 사이 시간이 곧 엔진이 끝까지 그린 빠르기다.
bool free_running() {
  const App& a = *g_app;
  return !a.stopped && a.editor.uncapped() && !page_hidden();
}
void pump_next() {
  App& a = *g_app;
  if (a.pump_posted || a.in_flight >= kMaxInFlight || !free_running()) return;
  a.pump_posted = true;
  post_pump();
}

EM_BOOL frame(double, void*) {
  if (g_app->stopped) return EM_FALSE;
  if (free_running()) {
    pump_next();
    return EM_TRUE;
  }
  return draw_frame() == Drawn::Stopped ? EM_FALSE : EM_TRUE;
}

// MEMFS의 파일을 브라우저 내려받기로 넘긴다 (화면 저장 PNG, 내보낸 모델)
EM_JS(void, download_file, (const char* path_ptr), {
  const path = UTF8ToString(path_ptr);
  const data = FS.readFile(path);
  const blob = new Blob([data], {type : path.endsWith('.png') ? 'image/png' : 'application/octet-stream'});
  const url = URL.createObjectURL(blob);
  const link = document.createElement('a');
  link.href = url;
  link.download = path.split('/').pop();
  document.body.appendChild(link);
  link.click();
  link.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
});

// 끌어 놓은 파일과 "찾기"로 고른 파일은 /upload에 쓴다 (OBJ와 .mtl·그림처럼 여러 개를 같이 놓아도 된다).
// 모델·씬 파일마다 prism_drop_file(경로, x, y)을 부른다.
EM_JS(void, install_file_input, (), {
  const canvas = document.querySelector('#canvas');
  if (!canvas) return;
  const save = async (files) => {
    try { FS.mkdir('/upload'); } catch (e) {}
    const paths = [];
    for (const f of files) {
      const p = '/upload/' + f.name.split('/').join('_');
      FS.writeFile(p, new Uint8Array(await f.arrayBuffer()));
      paths.push(p);
    }
    return paths;
  };
  const main = (p) => ['.gltf', '.glb', '.fbx', '.obj', '.usd', '.usda', '.usdz', '.stl', '.ply', '.dae', '.3ds', '.pscene'].some((x) => p.toLowerCase().endsWith(x));
  Module.prismSaveFiles = save;
  Module.prismMainFile = main;
  canvas.addEventListener('dragover', (e) => { e.preventDefault(); if (e.dataTransfer) e.dataTransfer.dropEffect = 'copy'; });
  canvas.addEventListener('drop', async (e) => {
    e.preventDefault();
    if (!e.dataTransfer) return;
    const box = canvas.getBoundingClientRect(), x = e.clientX - box.left, y = e.clientY - box.top;
    const paths = await save(Array.from(e.dataTransfer.files));
    for (const p of paths.filter(main)) {
      const ptr = stringToNewUTF8(p);
      Module['_prism_drop_file'](ptr, x, y);
      _free(ptr);
    }
  });
});

// 명령의 시작(ms < 0)과 끝을 페이지에 알린다. 바깥 에디터가 Module.prismCommand를 넣었을 때만 잇는다
EM_JS(int, has_command_watch, (), { return Module.prismCommand ? 1 : 0; });
EM_JS(void, command_watch, (const char* name, double ms), { Module.prismCommand(UTF8ToString(name), ms); });

// "찾기": 열기는 <input type=file>로 받아 /upload에 쓰고, 저장은 이름만 물어 /downloads 아래 경로를 준다
// (그 폴더에 파일이 생기면 내려받기로 넘긴다).
EM_JS(void, pick_file_js, (int token, int save, const char* current_ptr), {
  const current = UTF8ToString(current_ptr);
  const answer = (path) => {
    const ptr = stringToNewUTF8(path);
    Module['_prism_file_picked'](token, ptr);
    _free(ptr);
  };
  if (save) {
    const base = current ? current.split('/').pop() : 'model.glb';
    const name = window.prompt('내려받을 파일 이름 (.glb .gltf .fbx .obj .usda .usdz .stl .ply .dae .3ds .pscene)', base);
    if (name) { try { FS.mkdir('/downloads'); } catch (e) {} }
    answer(name ? '/downloads/' + name.split('/').join('_') : "");
    return;
  }
  const input = document.createElement('input');
  input.type = 'file';
  input.multiple = true;
  input.accept = '.gltf,.glb,.bin,.fbx,.obj,.mtl,.usd,.usda,.usdz,.stl,.ply,.dae,.3ds,.pscene,.png,.jpg,.jpeg';
  input.onchange = async () => {
    const paths = await Module.prismSaveFiles(Array.from(input.files || []));
    answer(paths.find(Module.prismMainFile) || paths[0] || "");
  };
  input.click();
});

std::map<int, std::function<void(std::string)>>& pending_picks() {
  static std::map<int, std::function<void(std::string)>> m;
  return m;
}

// /downloads에 생긴 파일을 내려받기로 넘기고 지운다 (웹에서 내보내기·저장의 끝)
void flush_downloads() {
  std::error_code ec;
  if (!std::filesystem::is_directory("/downloads", ec)) return;
  for (auto& e : std::filesystem::directory_iterator("/downloads", ec)) {
    if (!e.is_regular_file(ec)) continue;
    download_file(e.path().c_str());
    std::filesystem::remove(e.path(), ec);
  }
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

// 캔버스가 화면에 붙어 있나: 에디터에서 3D 뷰 창을 닫거나 옮기면 잠깐(또는 다시 열 때까지) 떼어져 있다
EM_JS(int, canvas_attached, (), { return document.querySelector('#canvas') ? 1 : 0; })
EM_JS(double, canvas_left, (), { return document.querySelector('#canvas').getBoundingClientRect().left; })
EM_JS(double, canvas_top, (), { return document.querySelector('#canvas').getBoundingClientRect().top; })

// 마우스 자리: 창이 아니라 캔버스 왼쪽 위가 기준. 에디터에서는 캔버스가 창 가운데에 있고, 끌기는 캔버스 밖에서도 이어진다.
void mouse_pos(const EmscriptenMouseEvent* e) {
  if (!canvas_attached()) return;
  ImGui::GetIO().AddMousePosEvent(float(e->clientX - canvas_left()), float(e->clientY - canvas_top()));
}

// 에디터가 둘러보는 동안 마우스를 캔버스에 잡아 두었는지 (editor-app의 view-pointer.ts)
EM_JS(int, pointer_held, (), { return document.pointerLockElement === document.querySelector('#canvas') ? 1 : 0; })

EM_BOOL on_mouse_move(int, const EmscriptenMouseEvent* e, void*) {
  if (pointer_held()) {
    if (g_app && g_app->view) g_app->view->viewport().look_motion(e->movementX, e->movementY);
    return EM_FALSE;
  }
  mouse_pos(e);
  return EM_FALSE;
}

EM_BOOL on_mouse_button(int type, const EmscriptenMouseEvent* e, void*) {
  ImGuiIO& io = ImGui::GetIO();
  mouse_pos(e);
  mods_of(e->ctrlKey, e->shiftKey, e->altKey, e->metaKey);
  const bool down = type == EMSCRIPTEN_EVENT_MOUSEDOWN;
  if (const int b = imgui_button(e->button); b >= 0) io.AddMouseButtonEvent(b, down);
  return EM_TRUE;
}

// Emscripten 휠 사건에는 wheelDelta가 없어 지금 처리 중인 DOM 사건에서 읽는다 (마우스 눈금을 가릴 때 쓴다)
EM_JS(double, wheel_ticks, (int horizontal), {
  const e = globalThis.event;
  return (e && (horizontal ? e.wheelDeltaX : e.wheelDeltaY)) || 0;
})

EM_BOOL on_wheel(int, const EmscriptenWheelEvent* e, void*) {
  // 100픽셀을 한 눈금으로 친다 (줄·쪽 단위는 하나가 한 눈금). 아래로 굴리면 멀어진다.
  const bool lines = e->deltaMode != DOM_DELTA_PIXEL;
  const double k = lines ? 100.0 : 1.0;
  mods_of(e->mouse.ctrlKey, e->mouse.shiftKey, e->mouse.altKey, e->mouse.metaKey);
  if (g_app && g_app->view)
    g_app->view->viewport().scroll({e->deltaX * k, e->deltaY * k, wheel_ticks(1), wheel_ticks(0), lines,
                                    e->mouse.ctrlKey || e->mouse.metaKey, bool(e->mouse.shiftKey), emscripten_get_now()});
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
  ImGuiIO& io = ImGui::GetIO();
  const bool down = type == EMSCRIPTEN_EVENT_KEYDOWN;
  mods_of(e->ctrlKey, e->shiftKey, e->altKey, e->metaKey);
  if (const ImGuiKey k = key_of(e->code); k != ImGuiKey_None) io.AddKeyEvent(k, down);
  if (down) {
    // 글자: key가 글자 하나(여러 바이트 UTF-8 포함)면 넣는다. Ctrl·Cmd와 함께면 단축키라 넣지 않는다.
    const bool one_char = single_utf8_char(e->key);
    if (one_char && !e->ctrlKey && !e->metaKey) io.AddInputCharactersUTF8(e->key);
  }
  return browser_key(e) ? EM_FALSE : EM_TRUE;
}

}  // namespace

// IndexedDB를 다 읽으면 JS가 부른다: 설정을 읽고 지난 작업 복구를 묻는다.
extern "C" EMSCRIPTEN_KEEPALIVE void prism_storage_ready() {
  if (!g_app) return;
  g_app->editor.set_recovery(!g_app->game);
  g_app->editor.use_data_dir(prism::editor::Editor::default_data_dir());
  g_app->storage = true;
  if (g_app->view) g_app->view->ui().storage_ready();
  std::printf("작업 폴더: %s (IndexedDB)\n", g_app->editor.data_dir().c_str());
}

// 캔버스에 파일을 끌어 놓았다 (x, y: CSS 픽셀)
extern "C" EMSCRIPTEN_KEEPALIVE void prism_drop_file(const char* path, double x, double y) {
  if (g_app && g_app->view && path) g_app->view->drop_file(path, float(x), float(y));
}

// "찾기" 창의 답 (빈 글이면 고르지 않음)
extern "C" EMSCRIPTEN_KEEPALIVE void prism_file_picked(int token, const char* path) {
  auto& m = pending_picks();
  auto it = m.find(token);
  if (it == m.end()) return;
  auto done = std::move(it->second);
  m.erase(it);
  done(path ? path : "");
}

// 소리: Web Audio가 블록마다 부른다 (두 채널 늘어놓은 float)
extern "C" EMSCRIPTEN_KEEPALIVE void prism_audio_mix(float* out, int frames, int rate) {
  if (!g_app || !out || frames <= 0) return;
  g_app->editor.audio().mix(out, frames, rate);
}
extern "C" EMSCRIPTEN_KEEPALIVE void prism_audio_ready(int rate) {
  if (g_app) g_app->editor.audio().set_device(true, rate);
}

// 변경 토픽(editor-app): 페이지가 프레임마다 한 번 부른다. 바뀐 것이 없으면 빈 문자열이라 JSON을 만들지 않는다 (change_stamp.hpp).
extern "C" EMSCRIPTEN_KEEPALIVE const char* prism_changes() {
  static prism::viewer::ChangeStamp stamp;
  if (!g_app) return "";
  return stamp.next(g_app->editor).c_str();
}

// 이어 그리기의 한 프레임 (post_pump가 부른다). 3D 뷰가 숨었으면 잇지 않는다: 다음 requestAnimationFrame이 다시 시작한다
extern "C" EMSCRIPTEN_KEEPALIVE void prism_pump() {
  App& a = *g_app;
  a.pump_posted = false;
  if (!free_running() || draw_frame() != Drawn::Yes) return;
  ++a.in_flight;
  a.device->when_done([](void*) {
    --g_app->in_flight;
    pump_next();
  }, nullptr);
  pump_next();
}

extern "C" EMSCRIPTEN_KEEPALIVE const char* prism_check_result() { return g_app ? g_app->result.c_str() : ""; }

int main(int argc, char** argv) {
  using namespace prism;
  g_app = new App;  // 페이지가 살아 있는 동안 남는다
  for (int i = 1; i < argc; ++i)
    if (std::strcmp(argv[i], "--check") == 0) g_app->check = true;
    else if (std::strcmp(argv[i], "--host") == 0) g_app->host = true;
    else if (std::strcmp(argv[i], "--game") == 0) g_app->host = g_app->game = true;
    else if (std::strcmp(argv[i], "--edit-panels") == 0) g_app->edit_panels = true;
  g_app->state.backend = "webgpu";
  g_app->state.city = &g_app->city;
  viewer::register_commands(g_app->kernel, g_app->state);
  if (has_command_watch()) g_app->kernel.commands().set_watch(command_watch);
  if (!g_app->game) mount_storage();  // 게임은 에디터의 설정·자동 저장·복구를 쓰지 않는다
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
        if (!a.view->init(*a.device, a.editor, a.state.orbit, scene::kCityBase, a.city, &error)) {
          finish("에디터 화면 준비 실패: " + error, 0);
          return;
        }
        a.state.view = a.view.get();
        if (a.check) a.editor.call("city.new", R"({"from":"sample"})");  // 검사는 도시가 그려지는지 본다
        a.editor.can_uncap = !a.check;
        a.view->ui().host_mode = a.host;
        a.view->ui().game_mode = a.view->viewport().game_mode = a.game;
        a.view->ui().debug_only = !a.host && !a.check && !a.edit_panels;
        a.view->viewport().html_chrome = a.host;  // 3D 뷰 도구 줄·플레이 막대도 HTML이 그린다
        // 바깥 에디터는 저장한 파일을 자기 Platform으로 쓴다(내려받기 대신)
        if (!a.host) a.view->on_saved = [](const std::string& path) { download_file(path.c_str()); };
        prism::ui::set_file_dialog([](bool save, const std::string& current, std::function<void(std::string)> done) {
          static int next = 1;
          const int token = next++;
          pending_picks()[token] = std::move(done);
          pick_file_js(token, save ? 1 : 0, current.c_str());
        });
        if (!a.game) install_file_input();
        install_audio();
        std::printf("UI 글꼴: %s\n", a.view->font().empty() ? "(기본 글꼴, 한글 없음)" : a.view->font().c_str());
        emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, on_mouse_move);
        emscripten_set_mousedown_callback(kCanvas, nullptr, EM_TRUE, on_mouse_button);
        emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr, EM_TRUE, on_mouse_button);
        emscripten_set_wheel_callback(kCanvas, nullptr, EM_TRUE, on_wheel);
        // 바깥 에디터 안에서는 캔버스에 포커스가 있을 때만 키를 받는다(HTML 입력 칸의 글자를 가로채지 않게)
        const char* key_target = a.host ? kCanvas : EMSCRIPTEN_EVENT_TARGET_WINDOW;
        emscripten_set_keydown_callback(key_target, nullptr, EM_TRUE, on_key);
        emscripten_set_keyup_callback(key_target, nullptr, EM_TRUE, on_key);
        emscripten_request_animation_frame_loop(frame, nullptr);
      });
  return 0;  // 런타임은 살아 있고 콜백이 이어서 돈다
}
