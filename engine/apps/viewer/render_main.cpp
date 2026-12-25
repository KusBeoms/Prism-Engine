// prism_render <대본.json>: 창 없이 Vulkan으로 에디터를 띄워 대본의 명령을 차례로 돌린다.
//   명령은 에디터·MCP와 같은 것이다(file.open, file.import, render.settings, viewer.camera.set, view.screenshot …).
//   씬을 만들고 사진을 찍는 일을 사람 손 없이 되풀이할 때 쓴다 (예: docs/guide/showcase.md의 실사 장면).
// 대본: {"width":1280,"height":720,"commands":[{"command":"이름","args":{...}}, {"frames":10}, …]}
//   {"frames":N}은 에디터 화면을 N 프레임 그린다 (프로브 굽기·셀 올리기처럼 프레임이 돌아야 끝나는 일).
//   {"measure":N,"label":"이름"}은 N 프레임을 그리며 프레임 시간을 잰다. scene_ms는 3D 뷰, frame_ms는 UI까지 (벽시계, 가운데값·95%).
//     "path":[{"target":[x,y,z],"yaw":0,"pitch":20,"distance":300}, …]이면 재는 동안 카메라를 그 점들로 곧게 옮긴다
//     (프레임 번호로 정하므로 빠르기와 상관없이 늘 같은 자리를 지난다. 셀이 올라오는 비용을 잴 때).
//     gpu_error가 있으면 그 전에 GPU 오류가 난 것이라 시간을 믿을 수 없다.
//     frames_ms는 프레임마다의 시간이다. process_mb는 프로세스 메모리(맥은 GPU 버퍼도 든다).
//   {"mouse":[x,y],"down":true}는 마우스를 그 화면 점에 두고 왼쪽 버튼을 누르거나(true) 뗀다(false).
//     measure에 "drag":[x,y]를 주면 재는 동안 마우스를 거기까지 곧게 옮긴다 (붓을 누르는 동안의 프레임을 잴 때).
//   perf.gpu는 GPU 패스마다의 시간이다. 패스는 한 번에 제출되어 겹쳐 돌 수 있으니, 패스별로 정확히 가르려면
//   PRISM_GPU_SYNC=1로 돌린다 (프레임 시간은 그만큼 늘어난다).
//   "full_view":true면 3D 뷰가 화면 전체를 쓴다 (네이티브 엔진 호스트와 같다).
//   명령 결과는 한 줄에 하나씩 stdout에 JSON으로 찍는다. 명령이 실패하면 바로 멈추고 1로 끝난다.
//   대본의 상대 경로는 실행한 폴더 기준이다.
// 종료 코드: 0 다 함, 1 실패, 2 Vulkan 장치 없음.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

#include <imgui.h>

#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace {

// 프로세스가 쓰는 메모리 (MB). 못 재면 0
double process_mb() {
#if defined(__APPLE__)
  task_vm_info_data_t info{};
  mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
  if (task_info(mach_task_self(), TASK_VM_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS) return 0;
  return double(info.phys_footprint) / (1024.0 * 1024.0);
#elif defined(__linux__)
  std::ifstream in("/proc/self/statm");
  double pages = 0, resident = 0;
  in >> pages >> resident;
  return resident * double(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
#else
  return 0;
#endif
}

}  // namespace

int main(int argc, char** argv) {
  using namespace prism;
  if (argc < 2) {
    std::fprintf(stderr, "쓰는 법: prism_render 대본.json\n");
    return 1;
  }
  std::ifstream in(argv[1], std::ios::binary);
  std::stringstream text;
  text << in.rdbuf();
  if (!in || !editor::Json::valid(text.str())) {
    std::fprintf(stderr, "대본을 읽지 못함 (JSON이 아님): %s\n", argv[1]);
    return 1;
  }
  const editor::Json script = editor::Json::parse(text.str());
  const auto width = uint32_t(script.num("width", 1280)), height = uint32_t(script.num("height", 720));

  std::string error;
  auto device = gpu::create_native_device({.validation = std::getenv("PRISM_VALIDATION") != nullptr}, &error);
  if (!device) {
    std::fprintf(stderr, "Vulkan 장치를 만들지 못함: %s\n", error.c_str());
    return 2;
  }
  scene::CityRenderer city;
  if (!city.init(*device, &error)) {
    std::fprintf(stderr, "도시 준비 실패: %s\n", error.c_str());
    return 1;
  }
  Kernel kernel;
  kernel.log().set_sink([](const LogRecord& r) { std::fprintf(stderr, "[%s] %s\n", r.plugin.c_str(), r.message.c_str()); });
  viewer::ViewerState state;
  state.city = &city;
  viewer::register_commands(kernel, state);
  editor::Editor ed(kernel);
  std::string plugin_error;
  if (!kernel.plugins().add_builtin(&plugin_error) || !kernel.plugins().start(&plugin_error)) {
    std::fprintf(stderr, "플러그인을 올리지 못함: %s\n", plugin_error.c_str());
    return 1;
  }

  viewer::EditorView view;
  if (!view.init(*device, ed, state.orbit, scene::kCityBase, city, &error)) {
    std::fprintf(stderr, "에디터 화면 준비 실패: %s\n", error.c_str());
    return 1;
  }
  view.ui().host_mode = script.flag("full_view", false);
  scene::RenderTargets targets;
  if (!targets.ensure(*device, width, height)) {
    std::fprintf(stderr, "타깃: %s\n", device->last_error().c_str());
    return 1;
  }
  std::array<float, 2> mouse{0, 0};
  auto frames = [&](int n) {
    for (int f = 0; f < n; ++f) {
      view.begin_frame(float(width), float(height), 1.0f, 1.0f / 60.0f);
      view.draw_scene(targets);
      if (!view.render(targets.color)) {
        std::fprintf(stderr, "그리기 실패: %s\n", view.error().c_str());
        return false;
      }
    }
    return true;
  };
  auto measure = [&](int n, const std::string& label, const editor::Json& path, const editor::Json& drag) {
    using Clock = std::chrono::steady_clock;
    const auto since = [](Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); };
    std::vector<double> update_ms, scene_ms, frame_ms;
    const auto lerp3 = [](const editor::Json& a, const editor::Json& b, double t) {
      const auto at = [&](size_t i) { return a[i].as_num() + (b[i].as_num() - a[i].as_num()) * t; };
      return DVec3{at(0), at(1), at(2)};
    };
    const uint64_t uploaded0 = ed.view().cells_uploaded;
    const double upload0 = ed.view().cells_upload_ms;
    const std::array<float, 2> from = mouse;
    for (int f = 0; f < n; ++f) {
      if (drag.size() == 2) {
        const float t = float(f + 1) / float(n);
        mouse = {from[0] + (float(drag[0].as_num()) - from[0]) * t, from[1] + (float(drag[1].as_num()) - from[1]) * t};
        ImGui::GetIO().AddMousePosEvent(mouse[0], mouse[1]);
      }
      if (path.size() >= 2) {
        const double s = double(f) / double(std::max(1, n - 1)) * double(path.size() - 1);
        const size_t i = std::min(path.size() - 2, size_t(s));
        const double t = s - double(i);
        const editor::Json &a = path[i], &b = path[i + 1];
        ui::ViewCamera& cam = state.orbit;
        const auto mix = [&](const char* key, double now) {
          const double x = a.num(key, now);
          return x + (b.num(key, now) - x) * t;
        };
        if (a["target"].size() == 3 && b["target"].size() == 3) cam.target = lerp3(a["target"], b["target"], t);
        cam.yaw = mix("yaw", cam.yaw);
        cam.pitch = mix("pitch", cam.pitch);
        cam.distance = mix("distance", cam.distance);
      }
      const auto t0 = Clock::now();
      view.begin_frame(float(width), float(height), 1.0f, 1.0f / 60.0f);
      update_ms.push_back(since(t0));
      const auto t1 = Clock::now();
      view.draw_scene(targets);
      scene_ms.push_back(since(t1));
      if (!view.render(targets.color)) {
        std::fprintf(stderr, "그리기 실패: %s\n", view.error().c_str());
        return false;
      }
      frame_ms.push_back(since(t0));
    }
    editor::Json all = editor::Json::array();
    for (double ms : frame_ms) all.push(std::round(ms * 100) / 100);
    const auto stats = [](std::vector<double>& v) {
      std::sort(v.begin(), v.end());
      editor::Json j = editor::Json::object();
      j.set("median", v[v.size() / 2]);
      j.set("p95", v[std::min(v.size() - 1, v.size() * 95 / 100)]);
      j.set("max", v.back());
      return j;
    };
    editor::Json line = editor::Json::object();
    line.set("measure", label);
    line.set("frames", double(n));
    line.set("update_ms", stats(update_ms));
    line.set("scene_ms", stats(scene_ms));
    line.set("frame_ms", stats(frame_ms));
    line.set("frames_ms", std::move(all));
    line.set("cells_uploaded", double(ed.view().cells_uploaded - uploaded0));
    line.set("cells_upload_ms", ed.view().cells_upload_ms - upload0);
    line.set("process_mb", process_mb());
    // 그리다 GPU가 끊기면(한 프레임이 너무 길 때) 뒤 프레임은 아무것도 그리지 않아 빠르게 나온다. 그 값을 믿지 않게 남긴다
    if (!device->last_error().empty()) line.set("gpu_error", device->last_error());
    for (const char* name : {"perf.gpu", "render.info", "perf.stats", "perf.memory", "world.origin"}) {
      std::string err;
      line.set(name, ed.run(name, editor::Json::object(), "editor", &err));
    }
    std::printf("%s\n", line.stringify().c_str());
    std::fflush(stdout);
    return true;
  };
  if (!frames(2)) return 1;

  int code = 0;
  bool saved = false;
  view.on_saved = [&](const std::string&) { saved = true; };
  const editor::Json& list = script["commands"];
  for (size_t i = 0; list.is_arr() && i < list.size(); ++i) {
    const editor::Json& step = list[i];
    if (step["frames"].is_num()) {
      if (!frames(int(step.num("frames", 1)))) return 1;
      continue;
    }
    if (step["measure"].is_num()) {
      if (!measure(std::max(1, int(step.num("measure", 60))), step.str("label"), step["path"], step["drag"])) return 1;
      continue;
    }
    if (step["mouse"].size() == 2) {
      mouse = {float(step["mouse"][0].as_num()), float(step["mouse"][1].as_num())};
      ImGui::GetIO().AddMousePosEvent(mouse[0], mouse[1]);
      if (!frames(1)) return 1;
      if (step["down"].is_bool()) ImGui::GetIO().AddMouseButtonEvent(0, step["down"].as_bool());
      const auto t0 = std::chrono::steady_clock::now();
      if (!frames(1)) return 1;
      std::printf("{\"mouse\":true,\"ms\":%.2f}\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
      continue;
    }
    const std::string name = step.str("command");
    if (name.empty()) continue;
    const auto t0 = std::chrono::steady_clock::now();
    std::string err;
    saved = false;
    const editor::Json r = ed.run(name, step["args"].is_obj() ? step["args"] : editor::Json::object(), "editor", &err);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!err.empty()) {
      std::fprintf(stderr, "%s 실패: %s\n", name.c_str(), err.c_str());
      code = 1;
      break;
    }
    editor::Json line = editor::Json::object();
    line.set("command", name);
    line.set("ms", ms);
    line.set("result", r);
    std::printf("%s\n", line.stringify().c_str());
    std::fflush(stdout);
    // 화면 저장은 다음 프레임에 그림을 쓴다
    if (name == "view.screenshot") {
      if (!frames(1)) return 1;
      if (!saved) {
        std::fprintf(stderr, "사진을 저장하지 못함: %s (%s)\n", step["args"].str("path").c_str(), device->last_error().c_str());
        code = 1;
        break;
      }
    }
  }
  view.shutdown();
  return code;
}
