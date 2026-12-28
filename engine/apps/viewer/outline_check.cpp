// prism_outline_check [출력 앞머리]: 선택 테두리(shaders/outline.wgsl, node_outline.cpp)를 창 없이 그려 본다.
// 고른 그림과 안 고른 그림의 차이가 테두리다 (UI를 덮기 전 그림을 읽는다).
//  1) 모양 바깥만: 상자 안쪽에는 선이 없고 카메라를 돌리면 따라온다  2) 맞닿은 두 부품은 사이에도 선, 하나만 고르면 그 둘레만
//  3) 앞에 있는 것에 가린 곳에는 선이 없다. 유리·반투명 뒤는 보인다  4) 오려 낸 재질은 남은 모양을 따른다
//  5) 뼈대 메시는 굽은 자세를 따른다. 레이트레이싱·경로 추적·classic 경로도 래스터와 같은 자리  6) 묶어 그린 부품 = 노드마다 그린 부품, 가까이서도 멀리서도
//  7) 부품을 다 골라도 그리기 수가 몇 개뿐이고, 멈춰 있으면 가면을 다시 그리지 않는다  8) 화면 저장에는 테두리가 없다
// 종료 코드: 0 통과, 1 실패, 2 장치 없음.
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

namespace {
constexpr uint32_t kW = 960, kH = 600;
using Image = std::vector<uint8_t>;

struct Lines {  // 달라진 화소들
  std::vector<uint8_t> on;
  size_t count = 0;
  int x0 = int(kW), y0 = int(kH), x1 = -1, y1 = -1;
  size_t in(int ax, int ay, int bx, int by) const {
    size_t n = 0;
    for (int y = std::max(0, ay); y < std::min(int(kH), by); ++y)
      for (int x = std::max(0, ax); x < std::min(int(kW), bx); ++x) n += on[size_t(y) * kW + size_t(x)];
    return n;
  }
};
Lines lines_of(const Image& a, const Image& b, int tolerance = 24) {
  Lines l;
  l.on.assign(size_t(kW) * kH, 0);
  if (a.size() != b.size()) return l;
  for (int y = 0; y < int(kH); ++y)
    for (int x = 0; x < int(kW); ++x) {
      const size_t i = (size_t(y) * kW + size_t(x)) * 4;
      int d = 0;
      for (size_t c = 0; c < 3; ++c) d = std::max(d, std::abs(int(a[i + c]) - int(b[i + c])));
      if (d <= tolerance) continue;
      l.on[size_t(y) * kW + size_t(x)] = 1;
      ++l.count;
      l.x0 = std::min(l.x0, x), l.x1 = std::max(l.x1, x), l.y0 = std::min(l.y0, y), l.y1 = std::max(l.y1, y);
    }
  return l;
}
// a의 선 가운데 b의 선에서 한 화소 안에 없는 비율 (%)
double apart(const Lines& a, const Lines& b) {
  size_t off = 0;
  for (int y = 0; y < int(kH); ++y)
    for (int x = 0; x < int(kW); ++x)
      if (a.on[size_t(y) * kW + size_t(x)] && !b.in(x - 1, y - 1, x + 2, y + 2)) ++off;
  return a.count ? 100.0 * double(off) / double(a.count) : 100.0;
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
  const fs::path dir = fs::temp_directory_path() /
                       ("prism_outline_check_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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
    auto select = [&](std::initializer_list<NodeId> ids) {
      std::string s;
      for (NodeId i : ids) s += (s.empty() ? "" : ",") + std::to_string(i);
      run("selection.set", "{\"ids\":[" + s + "]}");
    };
    scene::RenderTargets targets;
    if (!targets.ensure(*device, kW, kH)) {
      std::fprintf(stderr, "타깃: %s\n", device->last_error().c_str());
      return 1;
    }
    // n 프레임을 그리고 UI를 덮기 전 그림을 읽는다
    auto shot = [&](const std::string& name, int n = 2) {
      Image out;
      for (int f = 0; f < n; ++f) {
        view.begin_frame(float(kW), float(kH), 1.0f, 0.0f);
        view.draw_scene(targets);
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
    // 고른 것의 테두리 = 고른 그림 - 안 고른 그림
    auto outline = [&](const std::string& name, std::initializer_list<NodeId> ids, int n = 2) {
      select({});
      const Image off = shot(name + "_off", n);
      select(ids);
      const Lines l = lines_of(shot(name, n), off);
      std::printf("%s: 선 %zu화소 (%d,%d)-(%d,%d), 그리기 %d\n", name.c_str(), l.count, l.x0, l.y0, l.x1, l.y1, view.frame().outline().draws());
      return l;
    };
    auto project = [&](DVec3 p) {
      float x = 0, y = 0;
      view.viewport().camera().project(p, view.viewport().view(), &x, &y);
      return std::array<int, 2>{int(x), int(y)};
    };

    run("scene.new", R"({"name":"테두리"})");
    run("city.new", R"({"from":"empty"})");
    run("render.settings", R"({"auto_exposure":false,"taa":false,"fog":false,"clouds":false,"bloom":0,"ssr":false,"rt_gi":false,"path_denoise":false})");
    const NodeId box = create(R"({"shape":"box","position":[0,50,0],"components":{"mesh":{"color":[0.2,0.3,0.6],"size":[2,2,2]}}})");

    // 1) 상자 하나: 화면에 보이는 모양의 둘레만
    run("viewer.camera.set", R"({"eye":[5,54,7],"target":[0,50,0],"fov":40})");
    const Lines one = outline("box", {box});
    int bx0 = int(kW), bx1 = 0, by0 = int(kH), by1 = 0;
    for (int i = 0; i < 8; ++i) {
      const auto q = project({i & 1 ? 1.0 : -1.0, 50 + (i & 2 ? 1.0 : -1.0), i & 4 ? 1.0 : -1.0});
      bx0 = std::min(bx0, q[0]), bx1 = std::max(bx1, q[0]), by0 = std::min(by0, q[1]), by1 = std::max(by1, q[1]);
    }
    if (one.count < 500) fail("테두리가 보이지 않음");
    if (std::abs(one.x0 - bx0) > 4 || std::abs(one.x1 - bx1) > 4 || std::abs(one.y0 - by0) > 4 || std::abs(one.y1 - by1) > 4)
      fail("테두리가 상자의 둘레에 있지 않음");
    // 앞을 보는 꼭짓점과 거기서 나가는 모서리 셋: 안쪽이라 선이 없어야 한다
    const DVec3 front{1, 51, 1};
    for (const DVec3& to : {DVec3{-1, 51, 1}, DVec3{1, 49, 1}, DVec3{1, 51, -1}})
      for (double t : {0.0, 0.25, 0.5, 0.75}) {
        const auto q = project(front + (to - front) * t);
        if (one.in(q[0] - 3, q[1] - 3, q[0] + 4, q[1] + 4)) fail("상자 안쪽 모서리에 선이 있음");
      }
    run("viewer.camera.set", R"({"eye":[-6,51,3],"target":[0,50,0],"fov":40})");
    const Lines turned = outline("box_turned", {box});
    if (turned.count < 500 || apart(turned, one) < 20) fail("카메라를 돌려도 테두리가 그대로임");

    // 2) 맞닿은 두 상자
    run("viewer.camera.set", R"({"eye":[1,50,12],"target":[1,50,0],"fov":40})");
    const NodeId pal = create(R"({"shape":"box","position":[2,50,0],"components":{"mesh":{"color":[0.2,0.3,0.6],"size":[2,2,2]}}})");
    const auto seam = project({1, 50, 1});
    const auto seam_at = [&](const Lines& l) { return l.in(seam[0] - 3, seam[1] - 20, seam[0] + 4, seam[1] + 20); };
    const Lines both = outline("pair", {box, pal}), alone = outline("pair_one", {box});
    if (seam_at(both) < 30) fail("맞닿은 두 부품 사이에 선이 없음");
    if (seam_at(alone) < 30 || alone.x1 > seam[0] + 4) fail("하나만 골랐는데 옆 부품까지 두름");

    // 3) 앞에 있는 벽: 왼쪽 반만 가린다
    const NodeId wall = create(R"({"shape":"box","position":[-2,50,3],"components":{"mesh":{"color":[0.7,0.6,0.5],"size":[4,6,0.2]}}})");
    const Lines half = outline("half_hidden", {box});
    const auto edge = project({0, 50, 3.1});
    if (half.count < 200) fail("보이는 쪽 테두리가 없음");
    if (half.in(0, 0, edge[0] - 5, int(kH))) fail("벽에 가린 곳에 선이 있음");
    run("scene.set", "{\"ids\":[" + std::to_string(wall) + R"(],"component":"transform","key":"position","value":[0,50,3]})");
    if (outline("hidden", {box}).count) fail("다 가려진 부품에 테두리가 보임");
    // 벽을 반투명으로: 뒤가 비쳐 보이니 테두리도 보인다. 반투명한 것 자신을 골라도 보인다
    const std::string haze = run("material.create", R"({"name":"비침","base_color":[0.6,0.8,1],"alpha_mode":"blend","opacity":0.3})")["id"].as_str();
    run("scene.set", "{\"ids\":[" + std::to_string(wall) + "],\"component\":\"mesh\",\"key\":\"materials\",\"value\":[\"" + haze + "\"]}");
    if (outline("behind_haze", {box}).count < 400) fail("반투명 뒤에 있는 부품의 테두리가 없음");
    if (outline("haze", {wall}).count < 400) fail("반투명한 부품의 테두리가 없음");
    run("scene.delete", "{\"ids\":[" + std::to_string(wall) + "," + std::to_string(pal) + "]}");

    // 4) 오려 낸 재질: 가운데 네모만 남은 판. 테두리는 판이 아니라 남은 네모를 두른다
    {
      std::vector<uint8_t> px(64 * 64 * 4, 255);
      for (size_t i = 0; i < 64 * 64; ++i) px[i * 4 + 3] = (i % 64) >= 16 && (i % 64) < 48 && i / 64 >= 16 && i / 64 < 48 ? 255 : 0;
      const std::string tex = (dir / "hole.png").string();
      image::write_png(tex, px, 64, 64);
      Json m = Json::parse(R"({"name":"잎","base_color":[0.3,0.7,0.3],"alpha_cutoff":0.5})");
      m.set("base_map", tex);
      std::string err;
      const std::string leaf = ed.run("material.create", m, "editor", &err)["id"].as_str();
      if (!err.empty()) fail("material.create: " + err);
      const NodeId card = create("{\"shape\":\"plane\",\"components\":{\"transform\":{\"position\":[0,50,6],\"rotation\":[90,0,0],\"scale\":[2,1,2]},\"mesh\":{\"materials\":[\"" + leaf + "\"]}}}");
      run("viewer.camera.set", R"({"eye":[0,50,12],"target":[0,50,6],"fov":40})");
      const Lines cut = outline("cutout", {card});
      const auto a = project({-1, 51, 6}), b = project({1, 49, 6});
      const int w = cut.x1 - cut.x0, full = b[0] - a[0];
      std::printf("오려 냄: 판 %d화소, 테두리 %d화소\n", full, w);
      if (cut.count < 100 || w > full * 7 / 10) fail("오려 낸 곳까지 테두리를 두름");
      run("scene.delete", "{\"ids\":[" + std::to_string(card) + "]}");
    }

    // 5) 그리기 방식마다 같은 자리 (바닥에 반쯤 묻고 기둥에 가려 둔다)
    const NodeId ball = create(R"({"shape":"sphere","position":[1.5,50,1],"components":{"mesh":{"color":[0.6,0.3,0.2],"size":[2,2,2]}}})");
    create(R"({"shape":"box","position":[0.6,50,3],"components":{"mesh":{"size":[0.4,5,0.4]}}})");
    create(R"({"shape":"box","position":[0,49,0],"components":{"mesh":{"size":[12,0.5,12]}}})");
    run("viewer.camera.set", R"({"eye":[3,53,11],"target":[0.5,50,0],"fov":40})");
    const Lines raster = outline("mode_raster", {box, ball});
    if (raster.count < 500) fail("래스터 테두리가 없음");
    auto same_as_raster = [&](const std::string& name, double limit) {
      // 광선 잡음은 빼고 테두리 색에 가까운 화소만 보려고 같은 프레임 수로 비교한다
      const Lines l = outline("mode_" + name, {box, ball}, 6);
      const double miss = apart(raster, l);
      std::printf("%s: 래스터 선 가운데 어긋난 것 %.2f%%\n", name.c_str(), miss);
      if (miss > limit) fail(name + "의 테두리가 래스터와 다른 자리에 있음");
    };
    run("render.mode", R"({"mode":"raytracing"})");
    same_as_raster("raytracing", 3);
    run("render.mode", R"({"mode":"path_tracing"})");
    same_as_raster("path_tracing", 3);
    run("render.mode", R"({"mode":"raster"})");
    run("render.settings", R"({"path":"classic"})");
    same_as_raster("classic", 3);
    run("render.settings", R"({"path":"pbr"})");
    for (const char* m : {"unlit", "wireframe", "normals", "lod"}) {
      run("settings.set", std::string("{\"view_mode\":\"") + m + "\"}");
      same_as_raster(m, 3);
    }
    run("settings.set", R"({"view_mode":"lit"})");

    // 뼈대 메시: 굽은 자세를 따른다 (삼각형 하나, 꼭대기만 둘째 뼈를 따른다)
    {
      std::string bin;
      auto put = [&](const void* p, size_t n) { bin.append(static_cast<const char*>(p), n); };
      const float pos[9] = {0, 0, 0, 1, 0, 0, 0, 2, 0};
      const uint16_t joints[12] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0};
      const float weights[12] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
      const float ibm[32] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1};
      put(pos, sizeof pos), put(joints, sizeof joints), put(weights, sizeof weights), put(ibm, sizeof ibm);
      const std::string file = (dir / "doll.gltf").generic_string();
      std::ofstream(file, std::ios::binary) << R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
        "nodes":[{"name":"인형","children":[1,2]},{"name":"몸통","mesh":0,"skin":0},{"name":"j0","children":[3]},{"name":"j1","translation":[0,1,0]}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":1,"WEIGHTS_0":2}}]}],"skins":[{"joints":[2,3],"inverseBindMatrices":3}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,2,0]},{"bufferView":1,"componentType":5123,"count":3,"type":"VEC4"},
        {"bufferView":2,"componentType":5126,"count":3,"type":"VEC4"},{"bufferView":3,"componentType":5126,"count":2,"type":"MAT4"}],
        "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":24},{"buffer":0,"byteOffset":60,"byteLength":48},{"buffer":0,"byteOffset":108,"byteLength":128}],
        "buffers":[{"byteLength":236,"uri":"data:application/octet-stream;base64,)" << editor::base64_encode(bin) << "\"}]}";
      const Json doll = run("file.import", "{\"path\":\"" + file + "\",\"position\":[0,60,0]}");
      const NodeId body = NodeId(doll["nodes"][1].as_num()), bone = NodeId(doll["nodes"][3].as_num());
      run("viewer.camera.set", R"({"eye":[0,61,8],"target":[0,61,0],"fov":40})");
      const Lines rest = outline("skin_rest", {body});
      run("scene.set", "{\"ids\":[" + std::to_string(bone) + R"(],"component":"transform","key":"rotation","value":[0,0,90]})");
      const Lines bent = outline("skin_bent", {body});
      const auto top = project({0, 62, 0}), side = project({-1, 61, 0});
      if (std::abs(rest.y0 - top[1]) > 6 || rest.x0 < side[0] + 20) fail("뼈대 메시의 테두리가 처음 자세와 다름");
      if (std::abs(bent.x0 - side[0]) > 6 || bent.y0 < top[1] + 20) fail("굽은 뼈대 메시를 테두리가 따라가지 않음");
      run("scene.delete", "{\"ids\":[" + std::to_string(NodeId(doll["id"].as_num())) + "]}");
    }

    // 6·7) 부품이 많은 씬: 되풀이되는 상자(인스턴스 묶음)와 색이 다른 조각(합친 묶음)
    const NodeId group = create(R"({"shape":"empty","name":"건물","position":[0,80,0]})");
    editor::Scene& sc = ed.scene();
    size_t parts = 0;
    for (int f = 0; f < 6; ++f)
      for (int i = 0; i < 20; ++i)
        for (int j = 0; j < 12; ++j, ++parts) {
          const bool odd = (i + j) % 3 == 0;
          Json c = Json::parse(odd ? R"({"mesh":{"shape":"cylinder","size":[0.6,1.6,0.6]}})" : R"({"mesh":{"shape":"box","size":[1.4,0.4,1.4],"color":[0.5,0.55,0.6]}})");
          if (odd) {
            Json m = c["mesh"], col = Json::array();
            for (double v : {0.3 + 0.05 * double(parts % 9), 0.4, 0.5}) col.push(v);
            m.set("color", col);
            c.set("mesh", m);
          }
          Json tr = Json::object(), pos = Json::array();
          for (double v : {i * 1.6 - 16, f * 2.0, j * 1.6 - 9}) pos.push(v);
          tr.set("position", pos);
          c.set("transform", tr);
          sc.create("부품", group, std::move(c));
        }
    // 색마다 다섯뿐인 공: 되풀이가 적어 합친 묶음이 되고, 멀리서는 줄인 모양으로 그린다
    for (int i = 0; i < 30; ++i, ++parts) {
      Json c = Json::parse(R"({"mesh":{"shape":"sphere","size":[0.8,0.8,0.8]}})");
      Json m = c["mesh"], col = Json::array();
      for (double v : {0.2 + 0.1 * (i / 5), 0.5, 0.3}) col.push(v);
      m.set("color", col);
      c.set("mesh", m);
      Json tr = Json::object(), pos = Json::array();
      for (double v : {(i % 10) * 3.2 - 15, 11.2, (i / 10) * 7.0 - 8}) pos.push(v);
      tr.set("position", pos);
      c.set("transform", tr);
      sc.create("공", group, std::move(c));
    }
    auto batch = [&](bool on) { run("render.settings", on ? R"({"auto_batch":true})" : R"({"auto_batch":false})"); };
    for (const char* cam : {R"({"eye":[20,98,30],"target":[0,85,0],"fov":45})", R"({"eye":[90,140,150],"target":[0,85,0],"fov":14})",
                            R"({"eye":[400,480,700],"target":[0,85,0],"fov":10})"}) {
      static const char* kNames[] = {"near", "mid", "far"};
      static int at = 0;
      const std::string name = kNames[at++];
      run("viewer.camera.set", cam);
      batch(false);
      const Lines each = outline("parts_" + name + "_each", {group}, 3);
      batch(true);
      shot("warm", 6);
      const Lines packed = outline("parts_" + name, {group}, 3);
      const int draws = view.frame().outline().draws();
      std::printf("%s: 부품 %zu, 묶인 노드 %zu, 어긋난 것 %.2f%% / %.2f%%, 화면의 %.1f%%\n", name.c_str(), parts, view.nodes().batched_nodes(), apart(each, packed),
                  apart(packed, each), 100.0 * double(packed.count) / double(kW * kH));
      size_t lods = 0;
      for (size_t i = 1; i < 5; ++i) lods += view.nodes().lod_draws()[i];
      if (name == "far" && !lods) fail("멀리서도 줄인 모양을 쓰지 않음 (줄인 묶음의 번호를 보지 못했다)");
      if (apart(each, packed) > 3 || apart(packed, each) > 3) fail("묶어 그린 부품의 테두리가 다름: " + name);
      if (packed.count < 1000) fail("부품들의 테두리가 없음: " + name);
      if (view.nodes().batched_nodes() < parts || draws > int(parts / 20)) fail("부품마다 하나씩 그림: " + std::to_string(draws));
    }
    const uint64_t masks = view.frame().outline().masks();
    shot("still", 5);
    if (view.frame().outline().masks() != masks) fail("멈춰 있는데 가면을 다시 그림");
    run("viewer.camera.set", R"({"eye":[21,98,30],"target":[0,85,0],"fov":45})");
    shot("moved", 1);
    if (view.frame().outline().masks() != masks + 1) fail("카메라를 옮겨도 가면이 그대로임");
    // 부품 하나를 옮기면 (묶음에서 빠진다) 그 자리를 따라간다
    const NodeId piece = sc.get(group)->children[parts - 1];
    run("viewer.camera.set", R"({"eye":[20,98,30],"target":[8,90,4],"fov":45})");
    const Lines before = outline("piece", {piece});
    run("scene.set", "{\"ids\":[" + std::to_string(piece) + R"(],"component":"transform","key":"position","value":[10,14,8]})");
    const Lines after = outline("piece_moved", {piece});
    if (before.count < 20 || after.count < 20 || apart(after, before) < 50) fail("옮긴 부품을 테두리가 따라가지 않음");

    // 8) 화면 저장에는 테두리가 없다
    {
      select({group});
      shot("window", 2);
      const std::string a = (dir / "a.png").string(), b = (dir / "b.png").string();
      run("view.screenshot", "{\"width\":960,\"height\":600,\"path\":\"" + a + "\"}");
      select({});
      run("view.screenshot", "{\"width\":960,\"height\":600,\"path\":\"" + b + "\"}");
      image::Image ia, ib;
      if (!image::load(a, &ia, &error) || !image::load(b, &ib, &error)) fail("저장한 그림을 읽지 못함: " + error);
      else if (lines_of(ia.rgba8, ib.rgba8).count > 20) fail("저장한 그림에 테두리가 들어감");
    }
  }
  device.reset();
  std::error_code ec;
  fs::remove_all(dir, ec);
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("선택 테두리 통과\n");
  return code;
}
