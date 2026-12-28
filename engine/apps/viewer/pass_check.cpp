// prism_pass_check [출력 앞머리]: 패스를 합치고 셰이더를 나눈 것이 그림을 바꾸지 않는지 창 없이 그려 본다.
//  1) 광선 코드를 뺀 셰이더(material_raster·pbr_raster) = 원래 셰이더: 불투명·오려 냄·반투명·굴절 유리·거울·묶어 그린 부품
//  2) discard가 없는 fs_opaque = fs_main  3) 하늘·도시·노드가 한 패스  4) 화면 반사용 장면을 맞바꾼 것 = 복사한 것
//  5) 밤하늘은 하늘 뒤, 장면 앞에 그려진다
// 종료 코드: 0 통과, 1 실패, 2 장치 없음.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "city_renderer.hpp"
#include "editor_view.hpp"
#include "image.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/material.hpp"
#include "prism/kernel/kernel.hpp"
#include "prism/shaders/prism_shaders.hpp"
#include "viewer_commands.hpp"

namespace fs = std::filesystem;

namespace {
constexpr uint32_t kW = 640, kH = 400;
using Image = std::vector<uint8_t>;

struct Diff {
  size_t count = 0;  // 한 칸이라도 다른 화소
  int most = 0;      // 가장 크게 다른 값 (0..255)
};
Diff diff(const Image& a, const Image& b) {
  Diff d;
  if (a.size() != b.size() || a.empty()) return {size_t(kW) * kH, 255};
  for (size_t i = 0; i < a.size(); i += 4) {
    int m = 0;
    for (size_t c = 0; c < 3; ++c) m = std::max(m, std::abs(int(a[i + c]) - int(b[i + c])));
    d.count += m > 0;
    d.most = std::max(d.most, m);
  }
  return d;
}
}  // namespace

int main(int argc, char** argv) {
  using namespace prism;
  using editor::Json;
  using editor::NodeId;
  std::setvbuf(stdout, nullptr, _IOLBF, 1 << 12);
  std::string error;
  uint32_t validation_errors = 0;
  auto device = gpu::create_native_device({.validation = true, .validation_error_sink = &validation_errors}, &error);
  if (!device) {
    std::fprintf(stderr, "GPU 장치를 만들지 못함: %s\n", error.c_str());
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
  const fs::path dir =
      fs::temp_directory_path() / ("prism_pass_check_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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
    view.ui().host_mode = true;  // 3D 뷰가 그림 전체
    auto run = [&](const char* name, const std::string& args) {
      std::string err;
      Json r = ed.run(name, Json::parse(args), "editor", &err);
      if (!err.empty()) fail(std::string(name) + ": " + err);
      return r;
    };
    auto create = [&](const std::string& args) { return NodeId(run("scene.create", args)["id"].as_num()); };
    scene::RenderTargets targets;
    if (!targets.ensure(*device, kW, kH)) {
      std::fprintf(stderr, "타깃: %s\n", device->last_error().c_str());
      return 1;
    }
    uint64_t passes = 0;  // 마지막 프레임의 3D 뷰 패스 수
    auto shot = [&](const std::string& name, int n = 3) {
      Image out;
      run("selection.set", R"({"ids":[]})");  // 막 만든 것의 테두리는 빼고 본다
      for (int f = 0; f < n; ++f) {
        view.begin_frame(float(kW), float(kH), 1.0f, 0.0f);
        view.draw_scene(targets);
        passes = device->stats().passes;  // draw_scene이 처음에 0으로 되돌린다
        if (f == n - 1)
          device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
            if (ok) out.assign(rgba.begin(), rgba.end());
          });
        if (!view.render(targets.color)) fail("그리기: " + view.error());
      }
      if (out.empty()) fail("그림을 읽지 못함: " + name);
      if (argc > 1 && !out.empty()) image::write_png(std::string(argv[1]) + "." + name + ".png", out, kW, kH);
      return out;
    };
    auto same = [&](const std::string& what, const Image& a, const Image& b) {
      const Diff d = diff(a, b);
      std::printf("%s: 다른 화소 %zu, 가장 큰 차이 %d\n", what.c_str(), d.count, d.most);
      // 같은 식을 다르게 묶어 컴파일해도 생기는 반올림 차이까지만
      if (d.most > 2) fail(what + ": 그림이 다르다");
    };

    run("scene.new", R"({"name":"패스"})");
    run("render.settings", R"({"auto_exposure":false,"taa":false,"clouds":false,"bloom":0,"ssr":false,"fog":false})");
    const Image flat_png(size_t(8) * 8 * 4, 255);
    const std::string white = (dir / "white.png").generic_string();
    image::write_png(white, flat_png, 8, 8);
    Image hole(size_t(64) * 64 * 4, 255);
    for (size_t i = 0; i < 64 * 64; ++i) hole[i * 4 + 3] = ((i % 64) / 8 + (i / 64) / 8) % 2 ? 255 : 0;
    const std::string holes = (dir / "hole.png").generic_string();
    image::write_png(holes, hole, 64, 64);
    auto material = [&](const std::string& args) { return run("material.create", args)["id"].as_str(); };
    const std::string leaf = material(R"({"name":"철망","base_color":[0.3,0.7,0.3],"alpha_cutoff":0.5,"base_map":")" + holes + "\"}");
    const std::string haze = material(R"({"name":"비침","base_color":[0.9,0.4,0.2],"alpha_mode":"blend","opacity":0.4})");
    const std::string glass = material(R"({"name":"유리","base_color":[0.9,0.95,1],"roughness":0.05,"transmission":1,"ior":1.5})");
    auto box = [&](const char* at, const char* size, const std::string& mat, const char* shape = "box") {
      return create(std::string(R"({"shape":")") + shape + R"(","position":)" + at + R"(,"components":{"mesh":{"size":)" + size +
                    (mat.empty() ? std::string(R"(,"color":[0.6,0.3,0.2])") : ",\"materials\":[\"" + mat + "\"]") + "}}}");
    };
    box("[0,49,0]", "[16,0.5,16]", "");
    box("[-3,50.5,0]", "[2,2,2]", "");
    box("[-0.5,50.5,1]", "[1.6,2.4,0.1]", leaf);
    box("[2,50.4,1]", "[1.8,1.8,1.8]", glass, "sphere");
    for (int i = 0; i < 24; ++i)  // 되풀이되는 부품: 인스턴스로 묶인다
      box(("[" + std::to_string(-6 + (i % 12)) + ",49.6," + std::to_string(-3 - i / 12) + "]").c_str(), "[0.6,0.6,0.6]", "");
    run("viewer.camera.set", R"({"eye":[4,53,9],"target":[0,50,0],"fov":45})");

    // 1) 광선 코드를 뺀 판과 원래 셰이더. 다시 불러온 셰이더는 손대지 않은 판으로 그린다
    auto split_and_whole = [&](const std::string& name) {
      const Image split = shot(name, 4);
      if (!view.nodes().set_shader(*device, "material", shaders::material, &error) || !city.set_shader(*device, "pbr", shaders::pbr, &error))
        fail("셰이더 바꾸기: " + error);
      const Image whole = shot(name + "_whole", 4);
      if (!view.nodes().set_shader(*device, "material", shaders::material_raster, &error) ||
          !city.set_shader(*device, "pbr", shaders::pbr_raster, &error))
        fail("셰이더 되돌리기: " + error);
      same("나눈 셰이더, " + name, split, whole);
      return split;
    };
    split_and_whole("glass");  // 굴절하는 유리는 반투명이 없을 때 따로 그린다
    box("[0.5,50.6,3]", "[2.4,1.6,0.1]", haze);
    split_and_whole("blend");
    create(R"({"name":"거울","shape":"plane","components":{"transform":{"position":[0,49.3,4],"scale":[6,1,6]},"mesh":{"shape":"plane","mirror":true}}})");
    split_and_whole("mirror");
    if (view.frame_info().planar_mirror < 0) fail("거울을 그리지 않았다");

    // 2) 오려 내기 문턱만 있고 그림은 다 불투명한 재질(fs_main) = 문턱이 없는 재질(fs_opaque)
    run("scene.new", R"({"name":"문턱"})");
    const std::string solid = material(R"({"name":"덮음","base_color":[0.5,0.6,0.7],"base_map":")" + white + "\"}");
    box("[0,49,0]", "[16,0.5,16]", solid);
    box("[0,50.5,0]", "[2,2,2]", solid);
    box("[1.5,50.5,1]", "[1.5,1.5,1.5]", solid, "sphere");
    run("viewer.camera.set", R"({"eye":[4,53,9],"target":[0,50,0],"fov":45})");
    const Image opaque = shot("opaque", 4);
    run("material.set", "{\"id\":\"" + solid + R"(","alpha_cutoff":0.01})");
    same("discard 없는 셰이더", opaque, shot("cutoff", 4));
    run("material.set", "{\"id\":\"" + solid + R"(","alpha_cutoff":0})");

    // 3) 도시 → 노드 → 안개까지: 노드가 있어도 장면은 한 패스다
    shot("one_pass", 4);
    const uint64_t with_nodes = passes;
    run("render.settings", R"({"path":"classic"})");
    shot("classic", 2);
    run("render.settings", R"({"path":"pbr","ssr":true})");
    // 4) 화면 반사: 이 장면 위에 더 그릴 것이 없으면 복사하지 않는다. 보이지 않는 반투명을 두면 복사하는 길로 간다
    const Image swapped = shot("ssr", 8);
    std::printf("패스 수: %llu, 화면 반사를 켜면 %llu\n", static_cast<unsigned long long>(with_nodes), static_cast<unsigned long long>(passes));
    if (!view.frame_info().ssr) fail("화면 반사가 켜지지 않았다");
    if (passes != with_nodes) fail("화면 반사용으로 장면을 복사했다");
    const std::string ghost = material(R"({"name":"안 보임","alpha_mode":"blend","opacity":0.001})");
    const NodeId unseen = box("[-2,50.5,2]", "[1,1,0.1]", ghost);
    const Image copied = shot("ssr_copy", 8);
    if (passes <= with_nodes + 1) fail("반투명이 있는데 화면 반사용 장면을 복사하지 않았다");
    same("맞바꾼 화면 반사", swapped, copied);
    run("scene.delete", "{\"ids\":[" + std::to_string(unseen) + "]}");
    run("render.settings", R"({"ssr":false})");

    // 5) 밤: 하늘과 밤하늘을 따로 먼저 그린다. 장면은 그 앞에 있고 하늘에는 별빛이 더해진다
    run("viewer.camera.set", R"({"eye":[4,51,9],"target":[0,52,0],"fov":60})");
    run("render.settings", R"({"sun_elevation":-25,"stars":false})");
    const Image dark = shot("night_off", 3);
    const uint64_t plain = passes;
    run("render.settings", R"({"stars":true,"star_brightness":4,"light_pollution":0})");
    const Image night = shot("night", 3);
    if (passes != plain + 2) fail("밤하늘을 그리지 않았거나 패스가 더 늘었다: " + std::to_string(plain) + " → " + std::to_string(passes));
    size_t sky = 0, ground = 0;
    for (size_t y = 0; y < kH; ++y)
      for (size_t x = 0; x < kW; ++x) {
        const size_t i = (y * kW + x) * 4;
        const bool moved = std::abs(int(dark[i]) - int(night[i])) + std::abs(int(dark[i + 1]) - int(night[i + 1])) + std::abs(int(dark[i + 2]) - int(night[i + 2])) > 40;
        if (y < kH / 4) sky += moved;
        else if (y > kH * 9 / 10) ground += moved;
      }
    std::printf("밤하늘: 하늘에서 바뀐 화소 %zu, 바닥에서 %zu\n", sky, ground);
    if (sky < 100 || ground) fail("밤하늘이 장면 뒤에 있지 않다");
  }
  device.reset();
  std::error_code ec;
  fs::remove_all(dir, ec);
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("패스 합치기 통과\n");
  return code;
}
