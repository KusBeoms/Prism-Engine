// prism_editor_check [출력.png]: 창 없이 Vulkan으로 도시와 에디터 화면(ImGui 패널)을 겹쳐 그린다.
// 뷰어 창과 같은 EditorView를 쓴다. 노드 몇 개를 만들고 AI 요청 하나를 넣어 패널이 모두 그려지는지,
// 검증 오류가 없는지, 패널 자리와 3D 뷰 자리가 기대한 모습인지 본다.
// 종료 코드: 0 통과, 1 실패, 2 장치 없음.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "image.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace {

constexpr uint32_t kW = 1280, kH = 800;

// 사각형 안에서 조건에 맞는 픽셀 비율(%)
template <class F>
int percent(std::span<const uint8_t> rgba, int x0, int y0, int x1, int y1, F pred) {
  int hit = 0, total = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const size_t i = (size_t(y) * kW + size_t(x)) * 4;
      hit += pred(rgba[i], rgba[i + 1], rgba[i + 2]) ? 1 : 0;
      ++total;
    }
  return total ? hit * 100 / total : 0;
}

// 화면 나누기: 네 카메라가 서로 멀리 떨어진 색 상자를 본다. 칸마다 제 상자가 보여야 한다 (컬링도 화면마다)
bool split_check(prism::editor::Editor& ed, prism::viewer::EditorView& view, prism::gpu::Device& device, prism::scene::RenderTargets& targets, const char* png) {
  using namespace prism;
  ed.run("mcp.set", editor::Json::parse(R"({"approval":false})"));
  ed.run("render.settings", editor::Json::parse(R"({"clouds":false,"fog":false,"rain":0,"rainbow":0,"aurora":0,"lens_flare":0,"lens_dirt":0,"chromatic_aberration":0})"));
  const char* colors[4] = {"[1,0,0]", "[0,1,0]", "[0,0,1]", "[1,1,0]"};
  for (int i = 0; i < 4; ++i)
    ed.run("scene.create", editor::Json::parse("{\"shape\":\"box\",\"position\":[" + std::to_string(i * 400) + ",500,0],\"components\":{\"mesh\":{\"size\":[6,6,1],\"color\":" +
                                               colors[i] + "}}}"));
  editor::Json file = editor::Json::object();
  file.set("path", "split.js");
  file.set("text", "export default class extends Script { start() { camera.split(4); for (let i = 1; i <= 4; ++i) camera.view(i).position = [(i - 1) * 400, 500, 5]; } }");
  std::string error;
  ed.run("script.file.set", file, "editor", &error);
  if (error.empty()) ed.run("scene.create", editor::Json::parse(R"({"shape":"empty","components":{"script":{"file":"split.js"}}})"), "editor", &error);
  if (error.empty()) ed.run("play.start", editor::Json::parse(R"({"mode":"game"})"), "editor", &error);
  if (!error.empty()) {
    std::fprintf(stderr, "나눈 화면 준비: %s\n", error.c_str());
    return false;
  }
  for (int i = 0; i < 6; ++i) {
    view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);
    view.draw_scene(targets);
    if (i < 5 && !view.render(targets.color)) return false;  // 마지막은 UI를 덮기 전에 본다
  }
  const auto r = view.ui().view();
  bool good = false;
  device.read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
    if (!ok) return;
    if (png) image::write_png(std::string(png) + ".split.png", rgba, kW, kH);
    good = true;
    for (int i = 0; i < 4; ++i) {
      const int cx = int(r.x + r.w * (i % 2 ? 0.75f : 0.25f)), cy = int(r.y + r.h * (i / 2 ? 0.75f : 0.25f));
      const int hit = percent(rgba, cx - 20, cy - 10, cx + 20, cy + 10, [&](uint8_t a, uint8_t b, uint8_t c) {
        const int m = std::max({a, b, c}) * 2 / 3;
        return (a > m) == (i == 0 || i == 3) && (b > m) == (i == 1 || i == 3) && (c > m) == (i == 2);
      });
      std::printf("나눈 화면 %d: 제 상자 %d%%\n", i + 1, hit);
      good = good && hit > 90;
    }
  });
  view.render(targets.color);
  // 걸리는 시간 (보기만): 30장을 그리고 GPU가 끝날 때까지
  const auto time = [&] {
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 30; ++i) {
      view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);
      view.draw_scene(targets);
      view.render(targets.color);
    }
    device.read_texture(targets.color, [](bool, std::span<const uint8_t>) {});
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 30;
  };
  const double four = time();
  ed.run("play.stop", editor::Json::parse(R"({"keep":"none"})"));
  std::printf("한 장: 네 화면 %.1f ms, 한 화면 %.1f ms (%.0f×%.0f)\n", four, time(), double(r.w), double(r.h));
  view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);  // 다시 한 화면
  view.draw_scene(targets);
  view.render(targets.color);
  if (!good) std::fprintf(stderr, "나눈 화면이 틀림\n");
  return good;
}

// 천과 밧줄: 재생하면 바뀐 모습으로 그려진다. 빨간 천이 공 위로 떨어지고, 파란 밧줄이 두 상자 사이에 처진다
bool soft_check(prism::editor::Editor& ed, prism::viewer::EditorView& view, prism::gpu::Device& device, prism::scene::RenderTargets& targets, const char* png) {
  using namespace prism;
  auto run = [&](const char* name, const char* args) { ed.run(name, editor::Json::parse(args)); };
  run("wind.set", R"({"speed":0,"gust":0})");
  run("scene.create", R"({"shape":"cloth","components":{"transform":{"position":[2000,102.2,-1],"rotation":[-90,0,0]},"material":{"color":[1,0,0]},"mesh":{"color":[1,0,0]},"cloth":{"pins":"none","columns":24,"rows":24}}})");
  run("scene.create", R"({"shape":"sphere","components":{"transform":{"position":[2000,100,0],"scale":[1.2,1.2,1.2]},"body":{"type":"static"},"collider":{"shape":"sphere"}}})");
  run("scene.create", R"({"name":"Far end","shape":"empty","position":[2001.5,101.5,0]})");
  run("scene.create", R"({"shape":"rope","position":[1998.5,101.5,0],"components":{"mesh":{"color":[0,0,1]},"rope":{"length":5,"radius":0.08,"to":"Far end"}}})");
  editor::Json file = editor::Json::object();
  file.set("path", "soft.js");
  file.set("text", "export default class extends Script { start() { camera.position = [2000, 100.6, 6]; } }");
  ed.run("script.file.set", file);
  run("scene.create", R"({"shape":"empty","components":{"script":{"file":"soft.js"}}})");
  run("play.start", R"({"mode":"game"})");
  bool good = true;
  auto shot = [&](const char* name, auto&& look) {
    view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);
    view.draw_scene(targets);
    device.read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
      if (ok && png) image::write_png(std::string(png) + name, rgba, kW, kH);
      good = good && ok && look(rgba);
    });
    view.render(targets.color);
  };
  const auto count = [&](std::span<const uint8_t> rgba, int channel, int* low, int* high) {
    int n = 0;
    *low = 0, *high = int(kH);
    for (int y = 0; y < int(kH); ++y)
      for (int x = 0; x < int(kW); ++x) {
        const uint8_t* q = &rgba[size_t(y * int(kW) + x) * 4];
        const int a = q[channel], b = std::max(q[(channel + 1) % 3], q[(channel + 2) % 3]);
        if (a < 60 || b * 2 > a) continue;
        ++n, *low = std::max(*low, y), *high = std::min(*high, y);
      }
    return n;
  };
  for (int i = 0; i < 4; ++i) shot(".soft0.png", [](std::span<const uint8_t>) { return true; });  // 카메라가 온 뒤부터 풀린다
  for (int i = 0; i < 150; ++i) ed.play_tick(1.0 / 60);
  shot(".soft.png", [&](std::span<const uint8_t> rgba) {
    int low = 0, high = 0, blow = 0, bhigh = 0;
    const int red = count(rgba, 0, &low, &high), blue = count(rgba, 2, &blow, &bhigh);
    std::printf("천 %d점 (세로 %d~%d), 밧줄 %d점 (세로 %d~%d)\n", red, high, low, blue, bhigh, blow);
    return red > 2000 && low - high > 60 && blue > 300 && blow - bhigh > 80;
  });
  run("play.stop", R"({"keep":"none"})");
  shot(".soft1.png", [](std::span<const uint8_t>) { return true; });
  if (!good) std::fprintf(stderr, "천·밧줄 그림이 틀림\n");
  return good;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace prism;
  std::string error;
  uint32_t validation_errors = 0;
  auto device = gpu::create_native_device({.validation = true, .validation_error_sink = &validation_errors}, &error);
  if (!device) {
    std::fprintf(stderr, "Vulkan 장치를 만들지 못함: %s\n", error.c_str());
    return std::getenv("PRISM_REQUIRE_GPU") ? 1 : 2;
  }
  scene::CityRenderer city;
  if (!city.init(*device, &error)) {
    std::fprintf(stderr, "도시 준비 실패: %s\n", error.c_str());
    return 1;
  }
  Kernel kernel;
  kernel.log().set_sink([](const LogRecord&) {});
  viewer::ViewerState state;
  state.city = &city;
  viewer::register_commands(kernel, state);
  editor::Editor ed(kernel);
  std::string plugin_error;
  kernel.plugins().add_builtin(&plugin_error);
  kernel.plugins().start(&plugin_error);

  int code = 1;
  {
    viewer::EditorView view;
    if (!view.init(*device, ed, state.orbit, scene::kCityBase, city, &error)) {
      std::fprintf(stderr, "에디터 화면 준비 실패: %s\n", error.c_str());
      return 1;
    }
    std::printf("UI 글꼴: %s\n", view.font().empty() ? "(기본 글꼴)" : view.font().c_str());
    // 도시 없는 빈 씬: 땅도 건물도 없이 하늘만. 래스터와 레이트레이싱 모두 검증 오류 없이 돌아야 한다
    {
      scene::RenderTargets empty;
      if (!empty.ensure(*device, kW, kH)) return 1;
      auto frames = [&](int n) {
        for (int i = 0; i < n; ++i) {
          view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);
          view.draw_scene(empty);
          view.render(empty.color);
        }
        return ed.view().extra_triangles;
      };
      auto tris = [&](const char* mode) {
        ed.run("render.mode", editor::Json::parse(std::string("{\"mode\":\"") + mode + "\"}"));
        return frames(3);
      };
      uint64_t left = 0;
      for (const char* mode : {"raytracing", "path_tracing", "raster"}) left += tris(mode);
      ed.run("city.new", editor::Json::parse(R"({"from":"sample"})"));
      const uint64_t city_tris = frames(3);
      ed.run("scene.delete", editor::Json::object());  // 고른 것이 없으면 그대로
      ed.run("city.select", editor::Json::object());
      ed.run("scene.delete", editor::Json::object());
      const uint64_t after = frames(3);
      std::printf("도시 삼각형: 빈 씬 %llu, 예시 도시 %llu, 지운 뒤 %llu\n", static_cast<unsigned long long>(left),
                  static_cast<unsigned long long>(city_tris), static_cast<unsigned long long>(after));
      if (left != 0 || city_tris == 0 || after != 0) {
        std::fprintf(stderr, "빈 씬에 도시가 보이거나, 지운 도시가 남음\n");
        return 1;
      }
    }
    ed.run("city.new", editor::Json::parse(R"({"from":"sample"})"));
    // 노드 몇 개, 경고 하나, 확인을 기다리는 AI 요청 하나
    ed.run("scene.create", editor::Json::parse(R"({"name":"상자","shape":"box"})"));
    ed.run("scene.create", editor::Json::parse(R"({"name":"광원","shape":"light"})"));
    ed.run("scene.create", editor::Json::parse(R"({"name":"카메라","shape":"camera"})"));
    // 입자 방출기 둘 (알파 섞기 연기, 더하기 불꽃): 계산 셰이더·그리기가 검증 오류 없이 돌아야 한다
    ed.run("scene.create", editor::Json::parse(R"({"name":"연기","shape":"particle_emitter","position":[2,0,-3]})"));
    const editor::Json sparks = ed.run("scene.create", editor::Json::parse(R"({"name":"불꽃","shape":"particle_emitter","position":[-2,0,-3]})"));
    ed.run("particles.preset", editor::Json::parse("{\"name\":\"sparks\",\"ids\":[" + std::to_string(int(sparks["id"].as_num())) + "]}"));
    ed.run("particles.burst", editor::Json::parse("{\"count\":200,\"ids\":[" + std::to_string(int(sparks["id"].as_num())) + "]}"));
    // 볼륨 구름 (자연현상 3단계)과 볼륨 안개 (4단계): 잡음 부피 만들기·진행·합치기, 그림자 지도를 읽는 안개 걷기가
    // 검증 오류 없이 돌아야 한다
    ed.run("render.settings", editor::Json::parse(R"({"clouds":true,"cloud_cover":0.5,"fog":true,"fog_height_density":2,"rain":0.5,"surface_wetness":0.8,"puddles":0.4,"snow_cover":0.3,"vegetation_wind":true,"rainbow":0.5,"aurora":0.5})"));
    // 반사 (자연현상 4R): 위를 보는 큰 판 거울 하나 (카메라가 내려다보니 평면 반사가 그려진다) + 화면 반사
    ed.run("scene.create", editor::Json::parse(R"({"name":"거울 바닥","shape":"plane","components":{"transform":{"position":[0,0.2,0],"scale":[60,1,60]},"mesh":{"shape":"plane","mirror":true}}})"));
    // 눈 덮임·바람 (6단계): 바람에 흔들리는 원뿔 하나 (정점 셰이더가 frame.wind로 민다)
    ed.run("scene.create", editor::Json::parse(R"({"name":"나무","shape":"cone","components":{"transform":{"position":[4,0,-4]},"mesh":{"shape":"cone","wind_sway":0.8}}})"));
    // 물 (7단계): 바다 하나와 호수 하나. 수면 그리기(장면 복사·굴절·화면 반사)가 검증 오류 없이 돌아야 한다
    ed.run("scene.create", editor::Json::parse(R"({"name":"바다","shape":"water","components":{"transform":{"position":[0,-1,0]},"water":{"kind":"ocean"}}})"));
    ed.run("scene.create", editor::Json::parse(R"({"name":"호수","shape":"water","position":[-6,0.1,-6]})"));
    ed.run("water.river", editor::Json::parse(R"({"points":[[-20,0.2,8],[-5,0.2,10],[8,0.1,6],[20,0,12]],"width":4})"));
    // 불·폭발·자국·렌즈 (9단계): 폭발 하나(입자·빛·그을음·열 아지랑이), 타는 불 영역, 자국 종류 셋, 렌즈 값.
    // 자국 패스(장면 복사·상자 그리기)·열 아지랑이·렌즈가 들어간 합치기가 검증 오류 없이 돌아야 한다
    {
      const editor::Json fire = ed.run("scene.create", editor::Json::parse(R"({"name":"풀밭","shape":"fire","position":[6,0,4]})"));
      ed.run("fire.ignite", editor::Json::parse("{\"ids\":[" + std::to_string(int(fire["id"].as_num())) + "]}"));
      ed.run("fx.explode", editor::Json::parse(R"({"position":[-4,0,2],"size":3})"));
      ed.run("render.settings", editor::Json::parse(R"({"heat_haze":0.5,"chromatic_aberration":0.3,"lens_flare":1,"lens_dirt":0.5})"));
    }
    ed.run("mcp.set", editor::Json::parse(R"({"approval":true})"));
    ed.call("scene.create", R"({"name":"AI 나무"})", "mcp");
    ed.notify("warn", "시험 경고", "editor_check");
    // 상자를 골라 기즈모·치수·셀 경계가 그려지게 하고, 화면 저장을 한 번 해 본다
    ed.run("selection.set", editor::Json::parse("{\"ids\":[1]}"));
    ed.run("settings.set", editor::Json::parse(R"({"show_cells":true})"));
    std::string shot_error;
    bool saved = false;
    view.on_saved = [&](const std::string&) { saved = true; };

    scene::RenderTargets targets;
    if (!targets.ensure(*device, kW, kH)) {
      std::fprintf(stderr, "타깃: %s\n", device->last_error().c_str());
      return 1;
    }
    for (int frame = 0; frame < 4; ++frame) {
      if (frame == 2) view.ui().open_palette("되돌");
      if (frame == 1) {
        // 자국 셋: 카메라 눈 아래 땅에 (그리개는 300 m 안의 자국만 그린다)
        const DVec3 e = ed.view_eye;
        const char* kinds[3] = {"paint", "leaves", "crack"};
        for (int i = 0; i < 3; ++i) {
          editor::Json d = editor::Json::object();
          const double pos[3] = {e.x + i * 6.0, 0.0, e.z};
          d.set("position", editor::Json::numbers(pos, pos + 3));
          d.set("kind", kinds[i]);
          d.set("size", 20);
          ed.run("fx.decal", d);
        }
      }
      view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);
      ed.run("weather.strike", editor::Json::object());
      if (frame == 1) {
        editor::Json a = editor::Json::parse(R"({"width":320,"height":200,"path":"editor_shot.png"})");
        if (argc > 1) a.set("path", std::string(argv[1]) + ".shot.png");
        ed.run("view.screenshot", a, "editor", &shot_error);
      }
      view.draw_scene(targets);
      if (!view.render(targets.color)) {
        std::fprintf(stderr, "UI 그리기 실패: %s\n", view.error().c_str());
        return 1;
      }
    }
    const auto r = view.ui().view();
    std::printf("3D 뷰: (%.0f, %.0f) %.0fx%.0f\n", r.x, r.y, r.w, r.h);
    device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
      if (!ok) {
        std::fprintf(stderr, "픽셀 읽기 실패\n");
        return;
      }
      if (argc > 1 && !image::write_png(argv[1], rgba, kW, kH)) std::fprintf(stderr, "PNG 쓰기 실패\n");
      auto dark = [](uint8_t cr, uint8_t cg, uint8_t cb) { return cr < 60 && cg < 60 && cb < 70; };
      // 왼쪽 아웃라이너와 오른쪽 인스펙터 아래쪽은 어두운 패널이다
      const int left = percent(rgba, 10, 500, 240, 560, dark);
      const int right = percent(rgba, int(kW) - 320, 600, int(kW) - 10, 640, dark);
      // 3D 뷰 가운데는 도시나 하늘이 보인다 (패널 색이 아니다)
      const int center = percent(rgba, int(r.x + r.w * 0.3f), int(r.y + r.h * 0.6f), int(r.x + r.w * 0.7f),
                                 int(r.y + r.h * 0.9f), dark);
      // 위쪽 메뉴 막대
      const int menu = percent(rgba, 300, 2, 600, 14, dark);
      std::printf("어두운 비율: 왼쪽 %d%%, 오른쪽 %d%%, 메뉴 %d%%, 뷰 가운데 %d%%\n", left, right, menu, center);
      if (left < 70 || right < 70 || menu < 60) {
        std::fprintf(stderr, "패널이 안 보임\n");
        return;
      }
      if (center > 40) {
        std::fprintf(stderr, "3D 뷰가 패널에 덮임\n");
        return;
      }
      code = 0;
    });
    if (!saved) {
      std::fprintf(stderr, "화면 저장이 안 됨: %s\n", shot_error.c_str());
      code = 1;
    }
    if (ed.view().precip_drops == 0) {
      std::fprintf(stderr, "빗줄기가 그려지지 않음\n");
      code = 1;
    }
    if (!ed.view().rain_cover || ed.view().rain_splashes == 0) {
      std::fprintf(stderr, "비 가림 지도나 튀는 물방울이 그려지지 않음\n");
      code = 1;
    }
    if (ed.view().bolt_segments == 0) {
      std::fprintf(stderr, "번개 줄기가 그려지지 않음\n");
      code = 1;
    }
    if (!ed.view().cloud_shadow) {
      std::fprintf(stderr, "구름 그림자 지도가 만들어지지 않음\n");
      code = 1;
    }
    if (!ed.view().fog_volumetric) {
      std::fprintf(stderr, "볼륨 안개가 그려지지 않음\n");
      code = 1;
    }
    if (!ed.view().clouds_volumetric) {
      std::fprintf(stderr, "볼륨 구름이 그려지지 않음\n");
      code = 1;
    }
    std::printf("반사: 화면 반사 %s, 평면 반사 거울 %lld (%ux%u)\n", ed.view().reflect_ssr ? "켬" : "끔",
                static_cast<long long>(ed.view().planar_mirror), ed.view().planar_width, ed.view().planar_height);
    if (!ed.view().reflect_ssr || ed.view().planar_mirror < 0) {
      std::fprintf(stderr, "반사가 그려지지 않음\n");
      code = 1;
    }
    // 방출기 둘 + 폭발 셋 + 불 영역 (불꽃·연기)
    if (ed.view().particle_emitters < 5 || ed.view().particle_capacity == 0) {
      std::fprintf(stderr, "입자 방출기가 그려지지 않음 (방출기 %d, 칸 %llu)\n", ed.view().particle_emitters,
                   static_cast<unsigned long long>(ed.view().particle_capacity));
      code = 1;
    }
    std::printf("불·폭발: 자국 %d, 열 아지랑이 %s\n", ed.view().fx_decals, ed.view().heat_haze ? "그림" : "안 그림");
    if (ed.view().fx_decals < 3 || !ed.view().heat_haze) {
      std::fprintf(stderr, "자국·열 아지랑이가 그려지지 않음\n");
      code = 1;
    }
    if (ed.pending().size() != 1) {
      std::fprintf(stderr, "AI 요청이 확인을 기다리지 않음\n");
      code = 1;
    }
    if (!soft_check(ed, view, *device, targets, argc > 1 ? argv[1] : nullptr)) code = 1;
    if (!split_check(ed, view, *device, targets, argc > 1 ? argv[1] : nullptr)) code = 1;
  }
  device.reset();
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("에디터 화면 통과\n");
  return code;
}
