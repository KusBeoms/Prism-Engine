// prism_blend_check [출력 앞이름]: 반투명 재질(섞기)을 창 없이 그려 잰다. 래스터·레이트레이싱·경로 추적마다 본다.
// 1) 불투명도 0은 아무것도 없는 것과, 1은 불투명한 재질과 같고, 0.5는 그 사이인지.
// 2) 겹친 두 판에서 앞에 있는 색이 더 진한지. 판을 바꿔 놓으면 색도 바뀌는지. 불투명한 벽 뒤의 판은 안 보이는지.
// 3) 메시 하나 안에서도 앞뒤에서 볼 때마다 앞의 삼각형 색이 더 진한지.
// 4) 반투명 판의 그림자가 트인 바닥과 불투명한 판의 그림자 사이인지.
// 5) 굴절하는 유리 너머의 판과 유리 앞의 판이 보이는지. 안개 속 먼 판이 안개에 묻히는지. 물 위와 물 밑의 판이 보이는지.
// 6) 예전 그리기(PBR 아님)도 섞는지.
// 종료 코드: 0 통과, 1 실패, 2 장치 없음.
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "image.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/material.hpp"
#include "prism/image/image.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace fs = std::filesystem;
using namespace prism;
using editor::Json;

namespace {

constexpr uint32_t kW = 480, kH = 320;

struct Rgb {
  double r = 0, g = 0, b = 0;
  double luma() const { return (r + g + b) / 3; }
};

double apart(const Rgb& a, const Rgb& b) { return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b)}); }

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IOLBF, 1 << 12);
  std::string error;
  uint32_t validation_errors = 0;
  auto device = gpu::create_native_device({.validation = true, .validation_error_sink = &validation_errors}, &error);
  if (!device) {
    std::fprintf(stderr, "장치를 만들지 못함: %s\n", error.c_str());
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
  const fs::path dir = fs::temp_directory_path() / ("prism_blend_check_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(dir);
  editor::material_store().clear();
  ed.use_data_dir((dir / "data").string());

  int code = 0;
  auto fail = [&](const std::string& what) {
    std::fprintf(stderr, "실패: %s\n", what.c_str());
    code = 1;
  };
  {
    viewer::EditorView view;
    if (!view.init(*device, ed, state.orbit, scene::kCityBase, city, &error)) {
      std::fprintf(stderr, "에디터 화면 준비 실패: %s\n", error.c_str());
      return 1;
    }
    view.ui().host_mode = true;  // 3D 뷰가 화면 전체
    scene::RenderTargets targets;
    if (!targets.ensure(*device, kW, kH)) {
      std::fprintf(stderr, "타깃: %s\n", device->last_error().c_str());
      return 1;
    }
    auto run = [&](const std::string& name, const std::string& args) {
      std::string err;
      const Json r = ed.run(name, Json::parse(args), "editor", &err);
      if (!err.empty()) fail(name + ": " + err);
      return r;
    };
    auto frames = [&](int n) {
      for (int f = 0; f < n; ++f) {
        view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);
        view.draw_scene(targets);
        if (!view.render(targets.color)) {
          std::fprintf(stderr, "그리기 실패: %s\n", view.error().c_str());
          std::exit(1);
        }
      }
    };
    // 도구 막대가 덮지 않게 화면 저장으로 그린다 (n번 겹쳐 그려 광선 표본을 모은다)
    std::vector<uint8_t> px;
    auto shoot = [&](const std::string& name, int n) {
      frames(1);
      const std::string file = argc > 1 && !name.empty() ? std::string(argv[1]) + "." + name + ".png" : (dir / "shot.png").string();
      std::string why;
      image::Image img;
      Json args = Json::parse("{\"width\":" + std::to_string(kW) + ",\"height\":" + std::to_string(kH) + ",\"samples\":" + std::to_string(n) + "}");
      args.set("path", file);
      ed.run("view.screenshot", args, "editor", &why);
      if (!why.empty() || !image::load(file, &img, &why) || img.width != kW || img.height != kH) {
        std::fprintf(stderr, "사진 실패: %s\n", why.c_str());
        std::exit(1);
      }
      px = img.rgba8;
    };
    // 화면 자리(0..1)의 7×7 평균
    auto at = [&](double x, double y) {
      Rgb c;
      const int cx = int(x * kW), cy = int(y * kH);
      for (int j = -3; j <= 3; ++j)
        for (int i = -3; i <= 3; ++i) {
          const uint8_t* p = &px[(size_t(cy + j) * kW + size_t(cx + i)) * 4];
          c.r += p[0] / 49.0;
          c.g += p[1] / 49.0;
          c.b += p[2] / 49.0;
        }
      return c;
    };
    auto material = [&](const std::string& json) { return run("material.create", json).str("id"); };
    auto quoted = [](const std::string& s) { return "\"" + s + "\""; };
    // 세워 둔 판 (얇은 상자)
    auto pane = [&](const std::string& pos, const std::string& size, const std::string& mat) {
      const Json r = run("scene.create", "{\"shape\":\"box\",\"select\":false,\"position\":" + pos + ",\"components\":{\"mesh\":{\"shape\":\"box\",\"size\":" + size +
                                             ",\"materials\":[" + quoted(mat) + "]}}}");
      return std::to_string(int64_t(r["id"].as_num()));
    };
    auto assign = [&](const std::string& id, const std::string& mat) { run("material.assign", "{\"ids\":[" + id + "],\"material\":" + quoted(mat) + "}"); };
    auto camera = [&](const std::string& eye, const std::string& target) {
      run("viewer.camera.set", "{\"eye\":" + eye + ",\"target\":" + target + ",\"fov\":40}");
    };
    // 물체를 옮긴다. 경로 추적은 자리만 바뀌면 쌓던 표본을 버리지 않으므로, 벽 재질을 살짝 바꿔 새로 쌓게 한다
    int nudge = 0;
    std::string wall_mat;
    auto move = [&](const std::string& id, const std::string& pos) {
      run("scene.set", "{\"ids\":[" + id + "],\"component\":\"transform\",\"key\":\"position\",\"value\":" + pos + "}");
      run("material.set", "{\"id\":" + quoted(wall_mat) + ",\"roughness\":" + (++nudge % 2 ? "0.999" : "1") + "}");
    };
    auto drop = [&](const std::string& ids) { run("scene.delete", "{\"ids\":[" + ids + "]}"); };

    // 뒷벽(밝은 회색)과 바닥 앞에 판을 세운다. 노출은 고정, 앞 프레임을 섞지 않는다
    wall_mat = material(R"({"name":"벽","base_color":[0.7,0.7,0.7],"roughness":1})");
    pane("[0,0,-2]", "[12,12,0.1]", wall_mat);
    const std::string floor = pane("[0,-1.55,2]", "[12,0.1,8]", wall_mat);
    run("render.settings", R"({"auto_exposure":false,"exposure_ev":0,"taa":false,"bloom":0,"vignette":0,"fog":false,"ssr":false,"sun_elevation":50,"sun_azimuth":20,"sun_intensity":3,
        "rt_reflections":false,"path_denoise":false})");
    const std::string eye = "[0,0,6]", mid = "[0,0,0]";
    camera(eye, mid);
    const struct {
      const char* name;
      int frames;
      double noise;  // 광선 잡음 때문에 봐주는 차이
    } modes[3] = {{"raster", 3, 4}, {"raytracing", 6, 14}, {"path_tracing", 24, 14}};

    const std::string glassy = material(R"({"name":"판","base_color":[0.8,0.1,0.1],"roughness":1,"opacity":0.5})");
    const std::string solid = material(R"({"name":"꽉 찬 판","base_color":[0.8,0.1,0.1],"roughness":1})");
    const std::string blue = material(R"({"name":"파란 판","base_color":[0.1,0.1,0.8],"roughness":1,"opacity":0.5})");
    const std::string red_pane = pane("[0,0,0]", "[1.6,1.6,0.02]", glassy);
    for (const auto& m : modes) {
      const std::string name = m.name;
      run("render.mode", "{\"mode\":\"" + name + "\"}");
      // 1) 불투명도
      const auto with_opacity = [&](double v) {
        run("material.set", "{\"id\":" + quoted(glassy) + ",\"opacity\":" + std::to_string(v) + "}");
        shoot("", m.frames);
        return at(0.5, 0.5);
      };
      assign(red_pane, solid);
      shoot("", m.frames);
      const Rgb full = at(0.5, 0.5), back = at(0.12, 0.5);
      assign(red_pane, glassy);
      const Rgb none = with_opacity(0), one = with_opacity(1), half = with_opacity(0.5);
      std::printf("%s: 벽 (%.0f,%.0f,%.0f) 불투명도 0 (%.0f,%.0f,%.0f) 0.5 (%.0f,%.0f,%.0f) 1 (%.0f,%.0f,%.0f) 불투명 (%.0f,%.0f,%.0f)\n", m.name, back.r, back.g, back.b, none.r,
                  none.g, none.b, half.r, half.g, half.b, one.r, one.g, one.b, full.r, full.g, full.b);
      if (apart(none, back) > 12 + m.noise) fail(name + ": 불투명도 0인데 보임");
      if (apart(one, full) > 6 + m.noise) fail(name + ": 불투명도 1이 불투명한 재질과 다름");
      if (!(half.g < none.g - 25 && half.g > one.g + 25)) fail(name + ": 불투명도 0.5가 그 사이가 아님");
      // 2) 겹친 차례. 파란 판을 뒤에, 다음에는 앞에
      const std::string blue_pane = pane("[0.5,0,-0.8]", "[1.6,1.6,0.02]", blue);
      run("material.set", "{\"id\":" + quoted(wall_mat) + ",\"roughness\":0.99}");
      shoot("panes." + name, m.frames);
      const Rgb red_front = at(0.55, 0.5);
      move(blue_pane, "[0.5,0,0.8]");
      shoot("", m.frames);
      const Rgb blue_front = at(0.55, 0.5);
      std::printf("%s: 빨강이 앞 (%.0f,%.0f,%.0f), 파랑이 앞 (%.0f,%.0f,%.0f)\n", m.name, red_front.r, red_front.g, red_front.b, blue_front.r, blue_front.g, blue_front.b);
      if (!(red_front.r > red_front.b + 15 && blue_front.b > blue_front.r + 15)) fail(name + ": 겹친 판의 앞뒤가 맞지 않음");
      // 불투명한 벽 뒤로 보내면 안 보인다
      move(blue_pane, "[0.5,0,-3]");
      shoot("", m.frames);
      if (const Rgb hidden = at(0.55, 0.5); apart(hidden, half) > 8 + m.noise) fail(name + ": 벽 뒤의 판이 보임");
      drop(blue_pane);
      // 4) 그림자: 바닥만 내려다본다. 판은 바닥 위에 눕힌다
      const std::string roof = pane("[0,-0.6,2]", "[1.4,0.02,1.4]", solid);
      camera("[2.2,2.5,7]", "[0,-1.5,1.6]");
      const auto shade_of = [&](const std::string& mat, const std::string& png) {
        assign(roof, mat);
        shoot(png, m.frames);
        double low = 1e9;  // 화면에서 가장 어두운 바닥
        for (int j = 0; j < 14; ++j)
          for (int i = 0; i < 24; ++i) low = std::min(low, at(0.1 + 0.033 * i, 0.45 + 0.035 * j).luma());
        return low;
      };
      const std::string white_solid = material(R"({"name":"흰 판","base_color":[0.9,0.9,0.9],"roughness":1})"),
                        white_half = material(R"({"name":"흰 천","base_color":[0.9,0.9,0.9],"roughness":1,"opacity":0.5})"),
                        white_none = material(R"({"name":"없는 천","base_color":[0.9,0.9,0.9],"roughness":1,"opacity":0})");
      run("node.hide", "{\"ids\":[" + red_pane + "],\"hidden\":true}");
      const double dark = shade_of(white_solid, ""), cloth = shade_of(white_half, "shadow." + name), open = shade_of(white_none, "");
      std::printf("%s: 그림자 불투명 %.1f, 반투명 %.1f, 없음 %.1f\n", m.name, dark, cloth, open);
      if (!(cloth > dark + 12 && cloth < open - 12)) fail(name + ": 반투명 그림자가 불투명 그림자와 트인 바닥 사이가 아님");
      drop(roof);
      run("node.hide", "{\"ids\":[" + red_pane + "],\"hidden\":false}");
      camera(eye, mid);
    }
    drop(red_pane);

    // 3) 메시 하나 안의 차례: 빨강(z 0.4)과 파랑(z -0.4) 판이 한 재질·한 범위. 앞뒤에서 본다
    {
      std::vector<uint8_t> two(8 * 8 * 4);
      for (size_t i = 0; i < 64; ++i) {
        two[i * 4] = i % 8 < 4 ? 220 : 20;
        two[i * 4 + 1] = 20;
        two[i * 4 + 2] = i % 8 < 4 ? 20 : 220;
        two[i * 4 + 3] = 128;
      }
      if (!image::write_png((dir / "two.png").string(), two, 8, 8)) return 1;
      std::ofstream(dir / "two.mtl") << "newmtl m\nKd 1 1 1\nmap_Kd two.png\n";
      std::ofstream(dir / "two.obj") << "mtllib two.mtl\nv -0.8 -0.8 0.4\nv 0.8 -0.8 0.4\nv 0.8 0.8 0.4\nv -0.8 0.8 0.4\nv -0.8 -0.8 -0.4\nv 0.8 -0.8 -0.4\nv 0.8 0.8 -0.4\nv -0.8 0.8 -0.4\n"
                                        "vt 0.2 0.5\nvt 0.8 0.5\nusemtl m\nf 1/1 2/1 3/1\nf 1/1 3/1 4/1\nf 5/2 6/2 7/2\nf 5/2 7/2 8/2\n";
      const Json got = run("file.import", "{\"path\":" + quoted((dir / "two.obj").generic_string()) + ",\"unit\":\"m\",\"up\":\"y\"}");
      run("render.mode", R"({"mode":"raster"})");
      const std::string id = std::to_string(int64_t(got["nodes"][0].as_num()));
      std::string slot;
      if (const editor::Node* n = ed.scene().get(editor::NodeId(got["nodes"][0].as_num()))) slot = editor::slot_material(n->components["mesh"], 0);
      run("material.set", "{\"id\":" + quoted(slot) + ",\"alpha_mode\":\"blend\"}");
      shoot("inside", 3);
      const Rgb front = at(0.5, 0.5);
      run("scene.set", "{\"ids\":[" + id + "],\"component\":\"transform\",\"key\":\"rotation\",\"value\":[0,180,0]}");
      shoot("", 3);
      const Rgb behind = at(0.5, 0.5);
      std::printf("한 메시 안: 앞에서 (%.0f,%.0f,%.0f), 뒤에서 (%.0f,%.0f,%.0f)\n", front.r, front.g, front.b, behind.r, behind.g, behind.b);
      if (!(front.r > front.b + 15 && behind.b > behind.r + 15)) fail("한 메시 안의 삼각형 차례가 맞지 않음");
      drop(id);
    }

    // 5) 굴절하는 유리, 안개, 물
    {
      const std::string glass = material(R"({"name":"유리","base_color":[1,1,1],"roughness":0,"transmission":1,"thin":false})");
      const std::string ball = std::to_string(int64_t(run("scene.create", R"({"shape":"sphere","select":false,"position":[0,0,1.5],"components":{"mesh":{"shape":"sphere","size":[1,1,1],"materials":[)" +
                                                                              quoted(glass) + "]}}}")["id"].as_num()));
      shoot("", 3);
      const Rgb empty = at(0.5, 0.5);
      const std::string pane_id = pane("[0,0,-0.5]", "[4,4,0.02]", glassy);
      shoot("glass", 4);
      const Rgb through = at(0.5, 0.5);
      move(pane_id, "[0,0,3]");
      shoot("", 4);
      const Rgb over = at(0.5, 0.5);
      std::printf("유리: 비었을 때 (%.0f,%.0f,%.0f), 뒤의 판 (%.0f,%.0f,%.0f), 앞의 판 (%.0f,%.0f,%.0f)\n", empty.r, empty.g, empty.b, through.r, through.g, through.b, over.r, over.g, over.b);
      if (!(through.g < empty.g - 15)) fail("굴절하는 유리 너머로 반투명 판이 보이지 않음");
      if (!(over.g < empty.g - 15)) fail("유리 앞의 반투명 판이 보이지 않음");
      drop(ball);
      // 안개: 짙은 안개 속에서는 판과 그 옆 벽이 거의 같은 안개 색이다
      move(pane_id, "[0,0,0]");
      run("scene.set", "{\"ids\":[" + pane_id + "],\"component\":\"mesh\",\"key\":\"size\",\"value\":[1.6,1.6,0.02]}");
      shoot("", 3);
      const double clear_gap = apart(at(0.5, 0.5), at(0.12, 0.5));
      run("render.settings", R"({"fog":true,"fog_volumetric":false,"fog_distance_density":600,"fog_height_density":0,"fog_start":0,"fog_max":1})");
      shoot("fog", 3);
      const double fog_gap = apart(at(0.5, 0.5), at(0.12, 0.5));
      run("render.settings", R"({"fog":false})");
      std::printf("안개: 판과 벽의 차이 맑을 때 %.1f, 짙은 안개 %.1f\n", clear_gap, fog_gap);
      if (!(clear_gap > 30 && fog_gap < 0.35 * clear_gap)) fail("반투명 판이 안개에 묻히지 않음");
      // 물: 잔잔한 물에 반쯤 잠긴 판이 위와 아래 다 보인다
      drop(floor);
      const std::string lake = std::to_string(int64_t(
          run("scene.create", R"({"shape":"water","select":false,"components":{"transform":{"position":[0,0,0],"scale":[30,1,30]},"water":{"kind":"lake","clarity":20,"waves":0,"foam":0}}})")["id"].as_num()));
      camera("[0,2.5,6]", "[0,0,0]");
      shoot("water", 4);
      const Rgb above = at(0.5, 0.38), below = at(0.5, 0.58);
      run("node.hide", "{\"ids\":[" + pane_id + "],\"hidden\":true}");
      shoot("", 4);
      const Rgb above0 = at(0.5, 0.38), below0 = at(0.5, 0.58);
      std::printf("물: 위 (%.0f,%.0f,%.0f) ← (%.0f,%.0f,%.0f), 아래 (%.0f,%.0f,%.0f) ← (%.0f,%.0f,%.0f)\n", above.r, above.g, above.b, above0.r, above0.g, above0.b, below.r, below.g,
                  below.b, below0.r, below0.g, below0.b);
      if (apart(above, above0) < 15) fail("수면 위 반투명 판이 보이지 않음");
      if (apart(below, below0) < 8) fail("수면 아래 반투명 판이 보이지 않음");
      drop(lake);
      run("node.hide", "{\"ids\":[" + pane_id + "],\"hidden\":false}");
      camera(eye, mid);
      // 6) 예전 그리기
      run("render.settings", R"({"path":"classic"})");
      shoot("classic", 3);
      const Rgb old_half = at(0.5, 0.5), old_wall = at(0.12, 0.5);
      std::printf("예전 그리기: 벽 (%.0f,%.0f,%.0f), 판 (%.0f,%.0f,%.0f)\n", old_wall.r, old_wall.g, old_wall.b, old_half.r, old_half.g, old_half.b);
      if (!(old_half.g < old_wall.g - 15 && old_half.g > 15)) fail("예전 그리기가 반투명을 섞지 않음");
      run("render.settings", R"({"path":"pbr"})");
    }
  }
  device.reset();
  std::error_code ec;
  fs::remove_all(dir, ec);
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("반투명 통과\n");
  return code;
}
