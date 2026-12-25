// prism_batch_check [출력 앞머리]: 자동 묶기(node_batches.cpp)를 켠 그림과 끈 그림이 같은지 본다. 창 없이 그린다.
// 되풀이되는 상자(인스턴스 묶음), 색·재질이 섞인 조각(합친 묶음), 여러 슬롯 메시를 한 장면에 두고
// 1) 켬 = 끔, 그리기 수가 준다 2) 묶인 노드를 옮기기·지우기·숨기기·색 바꾸기, 조상 옮기기, 재질을 유리로: 고친 뒤에도 켬 = 끔
// 3) 되돌리면 처음 그림 4) 조용해지면 다시 묶는다 5) 멀리서 본 LOD도 그림이 거의 같다.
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
#include "viewer_commands.hpp"

namespace fs = std::filesystem;

namespace {
constexpr uint32_t kW = 1280, kH = 800;
}

int main(int argc, char** argv) {
  using namespace prism;
  using editor::Json;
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
  const fs::path dir = fs::temp_directory_path() /
                       ("prism_batch_check_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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
    auto run = [&](const char* name, const Json& args) {
      std::string err;
      Json r = ed.run(name, args, "editor", &err);
      if (!err.empty()) fail(std::string(name) + ": " + err);
      return r;
    };
    auto runs = [&](const char* name, const std::string& args) { return run(name, Json::parse(args)); };

    runs("scene.new", R"({"name":"묶기"})");
    runs("city.new", R"({"from":"empty"})");  // 예시 도시의 건물이 앞을 가리지 않게
    std::string tex = (dir / "checker.png").string();
    std::vector<uint8_t> px(32 * 32 * 4, 255);
    for (size_t i = 0; i < 32 * 32; ++i)
      if (((i % 32) / 8 + i / 256) % 2) px[i * 4] = px[i * 4 + 1] = 40;
    image::write_png(tex, px, 32, 32);
    Json ma = Json::parse(R"({"name":"무늬","base_color":[1,1,1],"roughness":0.8})");
    ma.set("base_map", tex);
    // 가림 R·거칠기 G·금속도 B 그림: 묶어도 화소마다 읽어야 한다
    const std::string orm = (dir / "orm.png").string();
    for (size_t i = 0; i < 32 * 32; ++i) {
      const bool a = (i % 32) < 16, b = i / 32 < 16;
      px[i * 4] = a ? 255 : 60, px[i * 4 + 1] = b ? 40 : 255, px[i * 4 + 2] = a == b ? 255 : 0;
    }
    image::write_png(orm, px, 32, 32);
    for (const char* k : {"ao_map", "roughness_map", "metallic_map"}) ma.set(k, orm);
    ma.set("metallic", 1.0);
    const std::string mat = run("material.create", ma)["id"].as_str();

    // 씬에 바로 만든다 (명령 하나씩이면 느리다)
    editor::Scene& sc = ed.scene();
    auto add = [&](const char* shape, editor::NodeId parent, DVec3 p, double turn, double size, const Json& extra) {
      Json args = Json::object();
      args.set("shape", shape);
      args.set("select", false);
      Json pos = Json::array();
      for (double v : {p.x, p.y, p.z}) pos.push(v);
      args.set("position", pos);
      if (parent) args.set("parent", double(parent));
      const editor::NodeId id = editor::NodeId(run("scene.create", args)["id"].as_num());
      if (!sc.has(id)) return id;
      Json tr = sc.get(id)->components["transform"];
      Json rot = Json::array(), scl = Json::array();
      for (double v : {turn * 0.3, turn, 0.0}) rot.push(v);
      for (double v : {size, size * 1.3, size * 0.8}) scl.push(v);
      tr.set("rotation", rot);
      tr.set("scale", scl);
      sc.set_component(id, "transform", tr);
      if (extra.is_obj()) {
        Json m = sc.get(id)->components["mesh"];
        for (auto& [k, v] : extra.obj()) m.set(k, v);
        sc.set_component(id, "mesh", m);
      }
      return id;
    };
    const editor::NodeId ground = add("box", 0, {0, -0.6, 0}, 0, 1, Json::parse(R"({"size":[60,1,60],"color":[0.6,0.6,0.6]})"));
    const editor::NodeId group = editor::NodeId(runs("scene.create", R"({"shape":"empty","name":"묶음","position":[0,0,0]})")["id"].as_num());
    const Json orange = Json::parse(R"({"color":[0.9,0.4,0.1]})");
    std::vector<editor::NodeId> boxes, balls, texd;
    for (int i = 0; i < 520; ++i)  // 같은 상자 → 인스턴스
      boxes.push_back(add("box", i % 2 ? group : 0, {double(i % 26) - 13, 0.4 + 0.2 * (i % 3), double(i / 26) - 10}, i * 7.0, 0.5, orange));
    for (int i = 0; i < 24; ++i) {  // 색이 모두 다르다 → 합친 묶음
      Json c = Json::object();
      Json col = Json::array();
      for (double v : {(i % 5) / 5.0, (i % 7) / 7.0, 0.7}) col.push(v);
      c.set("color", col);
      balls.push_back(add(i % 2 ? "sphere" : "cone", 0, {double(i) - 12, 2, 11}, i * 11.0, 0.8, c));
    }
    Json tm = Json::object();
    Json slots = Json::array();
    slots.push(mat);
    tm.set("materials", slots);
    for (int i = 0; i < 14; ++i)  // 같은 재질, 다른 모양 → 한 묶음으로 이어진다
      texd.push_back(add(i % 2 ? "cylinder" : "stairs", 0, {double(i) * 1.6 - 11, 2, -12}, i * 5.0, 1, tm));
    for (int i = 0; i < 12; ++i)  // 같은 재질·같은 모양 → 그림 있는 인스턴스
      add("cylinder", 0, {double(i) * 1.8 - 11, 3.4, -12}, i * 9.0, 0.9, tm);
    runs("selection.set", "{\"ids\":[]}");
    runs("render.settings", R"({"auto_exposure":false,"taa":false,"shadow_distance":80})");
    runs("viewer.camera.set", R"({"eye":[16,14,22],"target":[0,0,0],"fov":50})");

    scene::RenderTargets targets;
    if (!targets.ensure(*device, kW, kH)) {
      std::fprintf(stderr, "타깃: %s\n", device->last_error().c_str());
      return 1;
    }
    auto frames = [&](int n) {
      for (int f = 0; f < n; ++f) {
        view.begin_frame(float(kW), float(kH), 1.0f, 0.0f);
        view.draw_scene(targets);
        if (!view.render(targets.color)) {
          fail("그리기: " + view.error());
          return;
        }
      }
    };
    using Image = std::vector<uint8_t>;
    auto shot = [&](const std::string& name) {
      frames(3);
      Image out;
      device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
        if (ok) out.assign(rgba.begin(), rgba.end());
      });
      if (out.empty()) fail("그림을 읽지 못함: " + name);
      if (argc > 1 && !out.empty()) image::write_png(std::string(argv[1]) + "." + name + ".png", out, kW, kH);
      return out;
    };
    // 3D 뷰 안에서 다른 화소의 비율 (%)
    auto differ = [&](const Image& a, const Image& b, int tolerance) {
      if (a.size() != b.size() || a.empty()) return 100.0;
      const auto r = view.ui().view();
      size_t n = 0, all = 0;
      for (int y = int(r.y + r.h * 0.12f); y < int(r.y + r.h * 0.95f); ++y)
        for (int x = int(r.x + r.w * 0.05f); x < int(r.x + r.w * 0.85f); ++x, ++all)
          for (size_t c = 0; c < 3; ++c)
            if (std::abs(int(a[(size_t(y) * kW + size_t(x)) * 4 + c]) - int(b[(size_t(y) * kW + size_t(x)) * 4 + c])) > tolerance) {
              ++n;
              break;
            }
      return all ? 100.0 * double(n) / double(all) : 100.0;
    };
    auto batch = [&](bool on) { runs("render.settings", on ? R"({"auto_batch":true})" : R"({"auto_batch":false})"); };
    auto same = [&](const std::string& name, const Image& a, const Image& b, double limit) {
      const double d = differ(a, b, 6);
      std::printf("%s: 다른 화소 %.3f%%, 묶인 노드 %zu, 묶음 그리기 %zu\n", name.c_str(), d, view.nodes().batched_nodes(), view.nodes().batch_draws());
      if (d > limit) fail(name + ": 켬과 끔의 그림이 다름");
    };

    batch(false);
    frames(12);  // 금속 면은 앞 프레임을 비춘다: 처음 몇 프레임은 묶기와 상관없이 그림이 달라진다
    const Image off0 = shot("off");
    const uint64_t draws_off = device->stats().draws;
    if (!view.frame_info().pbr) {
      std::printf("PBR이 아니라 건너뜀\n");
      return 2;
    }
    batch(true);
    const Image on0 = shot("on");
    const uint64_t draws_on = device->stats().draws;
    std::printf("그리기 수: 끔 %llu → 켬 %llu\n", (unsigned long long)draws_off, (unsigned long long)draws_on);
    same("처음", on0, off0, 0.05);
    if (view.nodes().batched_nodes() < 540) fail("묶인 노드가 적음");
    if (draws_on * 4 > draws_off) fail("그리기 수가 줄지 않음");

    auto ids = [](std::initializer_list<editor::NodeId> v) {
      std::string s = "[";
      for (editor::NodeId i : v) s += (s.size() > 1 ? "," : "") + std::to_string(i);
      return s + "]";
    };
    // 켠 채로 고친 그림(그 노드만 빠진다) = 끈 그림. 되돌리면 처음 그림.
    auto edit = [&](const std::string& name, const char* command, const std::string& args, size_t left_out) {
      batch(true);
      const Image base = shot(name + "_base");
      const size_t before = view.nodes().batched_nodes();
      runs(command, args);
      const Image on = shot(name + "_on");
      const size_t after = view.nodes().batched_nodes();
      if (left_out && before - after != left_out)
        fail(name + ": 묶음에서 " + std::to_string(before - after) + "개가 빠짐 (바란 것 " + std::to_string(left_out) + ")");
      if (differ(base, on, 6) < 0.02) fail(name + ": 고쳐도 그림이 그대로임");
      runs("edit.undo", "{}");
      frames(12);  // 반사가 다시 쌓일 때까지
      same(name + " 되돌림", shot(name + "_undo"), base, 0.05);
      runs("edit.redo", "{}");
      batch(false);
      same(name, on, shot(name + "_off"), 0.05);
      runs("edit.undo", "{}");  // render.settings
      runs("edit.undo", "{}");
    };
    const editor::NodeId box = boxes[300], ball = balls[13];
    edit("옮기기_인스턴스", "scene.set", "{\"ids\":" + ids({box}) + R"(,"component":"transform","key":"position","value":[2,4,8]})", 1);
    edit("옮기기_합침", "scene.set", "{\"ids\":" + ids({ball}) + R"(,"component":"transform","key":"position","value":[2,5,8]})", 1);
    edit("지우기", "scene.delete", "{\"ids\":" + ids({boxes[400], boxes[401], balls[14], texd[5]}) + "}", 4);
    edit("숨기기", "node.hide", "{\"ids\":" + ids({boxes[402], balls[15], texd[4]}) + "}", 3);
    edit("색", "scene.set", "{\"ids\":" + ids({boxes[410], balls[16]}) + R"(,"component":"mesh","key":"color","value":[0.1,0.9,0.2]})", 2);
    edit("조상", "scene.set", "{\"ids\":" + ids({group}) + R"(,"component":"transform","key":"position","value":[0,2,0]})", 260);
    edit("유리", "material.set", "{\"id\":\"" + mat + R"(","transmission":0.9})", 0);

    // 그룹에 자식을 더해도 다른 자식은 묶인 채로 있다
    batch(true);
    frames(2);
    const size_t before = view.nodes().batched_nodes();
    add("box", group, {0, 6, 0}, 0, 1, orange);
    frames(2);
    if (view.nodes().batched_nodes() != before) fail("자식을 더했더니 형제가 묶음에서 빠짐: " + std::to_string(before) + " → " + std::to_string(view.nodes().batched_nodes()));
    // 많이 고치고 조용해지면 다시 묶는다
    runs("scene.set", "{\"ids\":" + ids({group}) + R"(,"component":"transform","key":"position","value":[0,1,0]})");
    frames(2);
    const size_t moved = view.nodes().batched_nodes();
    frames(70);
    std::printf("다시 묶기: %zu → 옮긴 뒤 %zu → 조용해진 뒤 %zu\n", before, moved, view.nodes().batched_nodes());
    if (moved >= before || view.nodes().batched_nodes() <= before) fail("조용해져도 다시 묶지 않음");

    // 눈 깊이(fs_*snow)·속이 찬 유리·얇은 유리·ORM이 한 장면에 있어도 켬 = 끔. 광선으로 그릴 때도
    const std::string thick = runs("material.create", R"({"name":"유리","base_color":[0.8,0.95,1],"roughness":0.02,"transmission":0.95,"ior":1.5})")["id"].as_str();
    const std::string thin = runs("material.create", R"({"name":"창","base_color":[1,0.7,0.6],"roughness":0.02,"transmission":0.9,"thin":true})")["id"].as_str();
    add("sphere", 0, {6, 3, 12}, 0, 3, Json::parse("{\"materials\":[\"" + thick + "\"]}"));
    add("box", 0, {0, 3, 13}, 0, 2, Json::parse("{\"materials\":[\"" + thin + "\"]}"));
    runs("selection.set", "{\"ids\":[]}");
    batch(true);
    const Image dry = shot("mix_dry");
    runs("render.settings", R"({"snow_cover":0.7,"snow_depth":0.3})");
    // 광선 그림은 프레임마다 잡음이 달라서(같은 설정끼리도 0.9%) 여러 장을 평균 낸다
    auto mean = [&](const std::string& name) {
      frames(12);
      constexpr int kShots = 32;
      std::vector<uint32_t> sum(size_t(kW) * kH * 4, 0);
      Image out;
      for (int k = 0; k < kShots; ++k) {
        out = shot(name);
        if (out.size() != sum.size()) return Image{};
        for (size_t i = 0; i < sum.size(); ++i) sum[i] += out[i];
      }
      for (size_t i = 0; i < sum.size(); ++i) out[i] = uint8_t((sum[i] + kShots / 2) / kShots);
      return out;
    };
    for (const char* mode : {"raster", "raytracing"}) {
      runs("render.settings", std::string("{\"rt_gi\":false,\"mode\":\"") + mode + "\"}");
      batch(true);
      const Image on = mean(std::string("mix_on_") + mode);
      if (view.nodes().batched_nodes() < 540) fail("눈+유리+ORM: 묶인 노드가 적음");
      batch(false);
      const Image off = mean(std::string("mix_off_") + mode);
      std::printf("눈+유리+ORM %s 대조(끔-끔): 다른 화소 %.3f%%\n", mode, differ(off, mean(std::string("mix_off_") + mode), 6));
      same(std::string("눈+유리+ORM ") + mode, on, off, 0.2);
      if (differ(on, dry, 6) < 5) fail("눈 깊이가 보이지 않음");
    }
    runs("render.settings", R"({"snow_cover":0,"mode":"raster"})");
    batch(true);

    // 멀리서: 줄인 모양을 써도 거의 같다
    runs("viewer.camera.set", R"({"eye":[320,180,440],"target":[0,0,0],"fov":12})");
    frames(12);
    const Image far_on = shot("far_on");
    size_t lods = 0;
    for (size_t i = 1; i < 5; ++i) lods += view.nodes().lod_draws()[i];
    batch(false);
    const Image far_off = shot("far_off");
    std::printf("멀리: 줄인 노드 %zu\n", lods);
    if (!lods) fail("멀리서도 줄인 모양을 쓰지 않음");
    same("멀리", far_on, far_off, 1.0);
    // 그룹 밖을 고립해 보면 묶지 않는다
    batch(true);
    runs("selection.set", "{\"ids\":" + ids({ground}) + "}");
    runs("view.isolate", R"({"on":true})");
    frames(2);
    if (view.nodes().batched_nodes() != 0) fail("고립 보기에서 묶음");
  }
  device.reset();
  std::error_code ec;
  fs::remove_all(dir, ec);
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("자동 묶기 통과\n");
  return code;
}
