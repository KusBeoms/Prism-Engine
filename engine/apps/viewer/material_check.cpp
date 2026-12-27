// prism_material_check [출력.png]: 창 없이 Vulkan으로 그림 재질을 입힌 상자를 그린다 (C2 기능 7·8·199–202).
// 1) 빨강·파랑 바둑판 PNG를 바탕색 그림으로 쓰는 재질을 만들어 상자에 입히고, 화면 가운데에 두 색이 다 보이는지.
// 2) 그림 캐시가 장치에 맞는 형식(BC가 되면 BC1, 법선은 BC5)과 밉을 올렸는지, RGBA8로 올려도 같은 모습인지.
// 3) 그림 파일을 고치면(초록으로) 다시 읽어 바로 바뀌는지 (기능 202).
// 4) 재질 패널의 미리보기(기능 201)가 그 재질을 구에 그리는지.
// 6) 광원(C3a): 빨간 점광원이 바닥을 빨갛게 하고 끄면 돌아오는지, render.info 광원 수.
// 5) 데칼(204): 알파가 둥근 초록 그림 재질을 상자 윗면과 그 옆 땅에 붙이면 그 자리가 초록이 되는지.
// 종료 코드: 0 통과, 1 실패, 2 장치 없음.
#include <algorithm>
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
#include "prism/editor/mesh.hpp"
#include "prism/gfx/sky.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

namespace fs = std::filesystem;

namespace {

constexpr uint32_t kW = 1600, kH = 1000;

// size×size 바둑판 (칸 cell 픽셀): 두 색 a·b
std::vector<uint8_t> checker(uint32_t size, uint32_t cell, const uint8_t a[3], const uint8_t b[3]) {
  std::vector<uint8_t> px(size_t(size) * size * 4);
  for (uint32_t y = 0; y < size; ++y)
    for (uint32_t x = 0; x < size; ++x) {
      const uint8_t* c = ((x / cell) + (y / cell)) % 2 ? b : a;
      uint8_t* p = &px[(size_t(y) * size + x) * 4];
      p[0] = c[0];
      p[1] = c[1];
      p[2] = c[2];
      p[3] = 255;
    }
  return px;
}

// 관절 하나(j1)를 모두 따르는 네모 판 (한 변 0.5, 위·아래 면). 뼈대가 움직여야만 움직인다
std::string skinned_board() {
  std::string bin;
  auto put = [&](const void* p, size_t n) { bin.append(static_cast<const char*>(p), n); };
  const float h = 0.25f, pos[12] = {-h, 0, -h, h, 0, -h, h, 0, h, -h, 0, h};
  const uint16_t joints[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
  const float weights[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};
  const float ibm[32] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const uint16_t index[12] = {0, 2, 1, 0, 3, 2, 0, 1, 2, 0, 2, 3};
  put(pos, sizeof pos);          // 0..48
  put(joints, sizeof joints);    // 48..80
  put(weights, sizeof weights);  // 80..144
  put(ibm, sizeof ibm);          // 144..272
  put(index, sizeof index);      // 272..296
  return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
    "nodes":[{"name":"휘는 판","children":[1,2]},{"name":"판","mesh":0,"skin":0},{"name":"j0","children":[3]},{"name":"j1"}],
    "meshes":[{"primitives":[{"attributes":{"POSITION":0,"JOINTS_0":1,"WEIGHTS_0":2},"indices":4}]}],
    "skins":[{"joints":[2,3],"inverseBindMatrices":3}],
    "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","min":[-0.25,0,-0.25],"max":[0.25,0,0.25]},
                 {"bufferView":1,"componentType":5123,"count":4,"type":"VEC4"},
                 {"bufferView":2,"componentType":5126,"count":4,"type":"VEC4"},
                 {"bufferView":3,"componentType":5126,"count":2,"type":"MAT4"},
                 {"bufferView":4,"componentType":5123,"count":12,"type":"SCALAR"}],
    "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":32},
                   {"buffer":0,"byteOffset":80,"byteLength":64},{"buffer":0,"byteOffset":144,"byteLength":128},
                   {"buffer":0,"byteOffset":272,"byteLength":24}],
    "buffers":[{"byteLength":296,"uri":"data:application/octet-stream;base64,)" +
         prism::editor::base64_encode(bin) + "\"}]}";
}

// 뼈대 없는 같은 판. 표정 '옆으로'가 네 정점을 x로 0.7 옮긴다
std::string morph_board() {
  std::string bin;
  auto put = [&](const void* p, size_t n) { bin.append(static_cast<const char*>(p), n); };
  const float h = 0.25f, m = 0.7f, pos[12] = {-h, 0, -h, h, 0, -h, h, 0, h, -h, 0, h}, move[12] = {m, 0, 0, m, 0, 0, m, 0, 0, m, 0, 0};
  const uint16_t index[12] = {0, 2, 1, 0, 3, 2, 0, 1, 2, 0, 2, 3};
  put(pos, sizeof pos);      // 0..48
  put(move, sizeof move);    // 48..96
  put(index, sizeof index);  // 96..120
  return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"얼굴 판","children":[1]},{"name":"판","mesh":0}],
    "meshes":[{"extras":{"targetNames":["옆으로"]},"primitives":[{"attributes":{"POSITION":0},"targets":[{"POSITION":1}],"indices":2}]}],
    "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","min":[-0.25,0,-0.25],"max":[0.25,0,0.25]},
                 {"bufferView":1,"componentType":5126,"count":4,"type":"VEC3"},{"bufferView":2,"componentType":5123,"count":12,"type":"SCALAR"}],
    "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":48},{"buffer":0,"byteOffset":48,"byteLength":48},{"buffer":0,"byteOffset":96,"byteLength":24}],
    "buffers":[{"byteLength":120,"uri":"data:application/octet-stream;base64,)" +
         prism::editor::base64_encode(bin) + "\"}]}";
}

struct Counts {
  int red = 0, blue = 0, green = 0;
};

// 3D 뷰 가운데 사각형의 색 비율(%)
Counts count(std::span<const uint8_t> rgba, int x0, int y0, int x1, int y1) {
  int r = 0, b = 0, g = 0, total = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const size_t i = (size_t(y) * kW + size_t(x)) * 4;
      const int cr = rgba[i], cg = rgba[i + 1], cb = rgba[i + 2];
      r += cr > cg + 40 && cr > cb + 40 ? 1 : 0;
      b += cb > cr + 40 && cb > cg + 20 ? 1 : 0;
      g += cg > cr + 40 && cg > cb + 40 ? 1 : 0;
      ++total;
    }
  if (!total) return {};
  return {r * 100 / total, b * 100 / total, g * 100 / total};
}

}  // namespace

int main(int argc, char** argv) {
  using namespace prism;
  std::setvbuf(stdout, nullptr, _IOLBF, 1 << 12);  // 드라이버가 죽어도 어디까지 했는지 남는다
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

  const fs::path dir = fs::temp_directory_path() /
                       ("prism_material_check_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(dir);
  editor::material_store().clear();
  ed.use_data_dir((dir / "data").string());
  const uint8_t red[3] = {230, 20, 20}, blue[3] = {20, 40, 230}, green[3] = {20, 220, 30};
  const std::string tex = (dir / "checker.png").string();
  if (!image::write_png(tex, checker(64, 16, red, blue), 64, 64)) {
    std::fprintf(stderr, "그림 쓰기 실패\n");
    return 1;
  }
  std::printf("BC1 받음: %s, BC5 받음: %s\n", device->supports(gpu::Format::BC1) ? "예" : "아니오",
              device->supports(gpu::Format::BC5) ? "예" : "아니오");

  int code = 0;
  auto fail = [&](const char* what) {
    std::fprintf(stderr, "%s\n", what);
    code = 1;
  };
  {
    viewer::EditorView view;
    if (!view.init(*device, ed, state.orbit, scene::kCityBase, city, &error)) {
      std::fprintf(stderr, "에디터 화면 준비 실패: %s\n", error.c_str());
      return 1;
    }
    std::string err;
    ed.run("city.new", editor::Json::parse(R"({"from":"sample"})"), "editor", &err);
    ed.run("scene.create", editor::Json::parse(R"({"name":"상자","shape":"box"})"), "editor", &err);
    editor::Json ma = editor::Json::parse(R"({"name":"바둑판","base_color":[1,1,1],"roughness":1,"metallic":0})");
    ma.set("base_map", tex);
    const editor::Json made = ed.run("material.create", ma, "editor", &err);
    const std::string mat = made["id"].is_str() ? made["id"].as_str() : std::string();
    if (mat.empty()) {
      std::fprintf(stderr, "재질 만들기 실패: %s\n", err.c_str());
      return 1;
    }
    editor::Json as = editor::Json::parse(R"({"ids":[1]})");
    as.set("material", mat);
    ed.run("material.assign", as, "editor", &err);
    if (!err.empty()) {
      std::fprintf(stderr, "재질 입히기 실패: %s\n", err.c_str());
      return 1;
    }
    ed.run("selection.set", editor::Json::parse("{\"ids\":[1]}"));
    ed.run("view.frame", editor::Json::parse("{}"));
    ed.run("selection.set", editor::Json::parse("{\"ids\":[]}"));  // 고름 테두리 없이

    scene::RenderTargets targets;
    if (!targets.ensure(*device, kW, kH)) {
      std::fprintf(stderr, "타깃: %s\n", device->last_error().c_str());
      return 1;
    }
    auto frames = [&](int n) {
      for (int f = 0; f < n; ++f) {
        view.begin_frame(float(kW), float(kH), 1.0f, 1.0f / 60.0f);
        view.draw_scene(targets);
        if (!view.render(targets.color)) {
          std::fprintf(stderr, "그리기 실패: %s\n", view.error().c_str());
          return false;
        }
      }
      return true;
    };
    auto read = [&](const char* label, const std::string& png) {
      Counts c;
      const auto r = view.ui().view();
      device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
        if (!ok) return;
        if (!png.empty()) image::write_png(png, rgba, kW, kH);
        c = count(rgba, int(r.x + r.w * 0.4f), int(r.y + r.h * 0.4f), int(r.x + r.w * 0.6f), int(r.y + r.h * 0.6f));
      });
      std::printf("%s: 빨강 %d%%, 파랑 %d%%, 초록 %d%%\n", label, c.red, c.blue, c.green);
      return c;
    };
    if (!frames(6)) return 1;
    const bool pbr = view.frame_info().pbr;
    std::printf("그리기 경로: %s\n", pbr ? "PBR" : "예전 모습");
    const viewer::TextureCache::Entry* e = view.nodes().textures().entry(tex, viewer::TextureUse::Color);
    if (pbr) {
      if (!e || !e->texture.id) {
        fail("바탕색 그림을 올리지 않음");
      } else {
        std::printf("올린 그림: %ux%u 밉 %u, 형식 %d\n", e->width, e->height, e->mips, int(e->format));
        if (e->mips != 7) fail("밉 수가 틀림 (64×64면 7)");
        if (device->supports(gpu::Format::BC1) && e->format != gpu::Format::BC1) fail("BC1로 올리지 않음");
      }
      const Counts c = read("BC/기본", argc > 1 ? argv[1] : "");
      if (c.red < 15 || c.blue < 15) fail("상자에 바둑판 두 색이 안 보임");
      // RGBA8로 다시 올려도 같은 모습
      view.nodes().textures().clear(*device);
      view.nodes().textures().force_rgba8 = true;
      if (!frames(3)) return 1;
      const Counts d = read("RGBA8", "");
      if (d.red < 15 || d.blue < 15) fail("RGBA8 그림으로는 두 색이 안 보임");
      view.nodes().textures().force_rgba8 = false;
      // 그림 파일을 고치면 다시 읽는다 (바뀐 시각이 확실히 달라지게 1초 뒤로)
      if (!image::write_png(tex, checker(64, 16, green, green), 64, 64)) return 1;
      fs::last_write_time(tex, fs::last_write_time(tex) + std::chrono::seconds(2));
      if (!frames(40)) return 1;  // 0.5초마다 본다 (프레임 1/60초)
      const Counts g = read("고친 뒤", "");
      if (g.green < 50) fail("그림 파일을 고쳐도 다시 읽지 않음");
      // 법선 그림: 줄무늬 경사 → BC5로 올리고 검증 오류 없이 그린다. 빛이 면마다 달라져 밝기가 고르지 않다.
      const std::string nrm = (dir / "normal.png").string();
      std::vector<uint8_t> np(64 * 64 * 4);
      for (uint32_t y = 0; y < 64; ++y)
        for (uint32_t x = 0; x < 64; ++x) {
          uint8_t* q = &np[(size_t(y) * 64 + x) * 4];
          q[0] = (x / 8) % 2 ? 200 : 56;  // x 기울기 ±
          q[1] = 128;
          q[2] = 230;
          q[3] = 255;
        }
      if (!image::write_png(nrm, np, 64, 64)) return 1;
      editor::Json set = editor::Json::parse("{}");
      set.set("id", mat);
      set.set("normal_map", nrm);
      ed.run("material.set", set, "editor", &err);
      if (!frames(3)) return 1;
      const viewer::TextureCache::Entry* n = view.nodes().textures().entry(nrm, viewer::TextureUse::Normal);
      if (!n || !n->texture.id) {
        fail("법선 그림을 올리지 않음");
      } else {
        std::printf("법선 그림: 밉 %u, 형식 %d\n", n->mips, int(n->format));
        if (device->supports(gpu::Format::BC5) && n->format != gpu::Format::BC5) fail("법선을 BC5로 올리지 않음");
      }
      read("법선 그림", argc > 1 ? std::string(argv[1]) + ".normal.png" : "");
      // 재질 패널 미리보기: 바둑판을 다시 빨강·파랑으로 그리고 패널을 연다
      if (!image::write_png(tex, checker(64, 16, red, blue), 64, 64)) return 1;
      fs::last_write_time(tex, fs::last_write_time(tex) + std::chrono::seconds(4));
      view.ui().show_panel("material", true);
      view.ui().focus_panel("material");
      view.ui().select_material(mat);
      if (!frames(40)) return 1;
      const gpu::TextureHandle preview = view.preview_texture();
      if (!preview.id) {
        fail("재질 미리보기를 그리지 않음");
      } else {
        int r = 0, b = 0;
        device->read_texture(preview, [&](bool ok, std::span<const uint8_t> rgba) {
          if (!ok) return;
          if (argc > 1) image::write_png(std::string(argv[1]) + ".preview.png", rgba, 256, 256);
          for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
            r += rgba[i] > rgba[i + 1] + 40 && rgba[i] > rgba[i + 2] + 40 ? 1 : 0;
            b += rgba[i + 2] > rgba[i] + 40 && rgba[i + 2] > rgba[i + 1] + 20 ? 1 : 0;
          }
        });
        std::printf("미리보기: 빨강 %d, 파랑 %d 픽셀\n", r, b);
        if (r < 2000 || b < 2000) fail("미리보기에 재질 그림이 안 보임");
      }
      // 데칼: 가운데만 불투명한 둥근 초록 그림 (바깥은 알파 0)
      view.ui().show_panel("material", false);
      const std::string spot = (dir / "spot.png").string();
      std::vector<uint8_t> sp(64 * 64 * 4);
      for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
          uint8_t* q = &sp[(size_t(y) * 64 + size_t(x)) * 4];
          const bool in = (x - 31.5) * (x - 31.5) + (y - 31.5) * (y - 31.5) < 28.0 * 28.0;
          q[0] = green[0];
          q[1] = green[1];
          q[2] = green[2];
          q[3] = in ? 255 : 0;
        }
      if (!image::write_png(spot, sp, 64, 64)) return 1;
      editor::Json dm = editor::Json::parse(R"({"name":"얼룩","base_color":[1,1,1],"roughness":1})");
      dm.set("base_map", spot);
      const editor::Json stain_made = ed.run("material.create", dm, "editor", &err);
      const std::string stain = stain_made["id"].is_str() ? stain_made["id"].as_str() : std::string();
      // 상자 윗면 (기본 상자: 윗면 y=0.5)
      editor::Json top = editor::Json::parse(R"({"position":[0,0.5,0],"normal":[0,1,0],"size":[0.9,0.9],"select":false})");
      top.set("material", stain);
      const editor::Json d1 = ed.run("decal.place", top, "editor", &err);
      if (!err.empty() || !d1["id"].is_num()) {
        std::fprintf(stderr, "데칼 놓기 실패: %s\n", err.c_str());
        return 1;
      }
      // 바닥 판 (y=0, 옆으로 넓게): 화면에서 판 가운데에 끌어 놓아 데칼을 붙인다 (UI 길).
      // 예시 도시의 지형 높이는 이 자리에서 판보다 높으니 땅 높이는 끈다 (y=0 평면).
      ed.ground_height = nullptr;
      const editor::Json floor = ed.run(
          "scene.create",
          editor::Json::parse(R"({"name":"바닥","shape":"plane","position":[1.6,0,0],"select":false,
                                  "components":{"mesh":{"size":[3,1,3],"color":[0.5,0.5,0.5]}}})"),
          "editor", &err);
      const editor::NodeId floor_id = editor::NodeId(floor["id"].is_num() ? floor["id"].as_num() : 0);
      ed.run("selection.set", editor::Json::parse("{\"ids\":[1," + std::to_string(floor_id) + "]}"));
      ed.run("view.frame", editor::Json::parse("{}"));
      ed.run("selection.set", editor::Json::parse("{\"ids\":[]}"));
      if (!frames(30)) return 1;
      float fx = 0, fy = 0;
      if (!view.ui().project || !view.ui().project(floor_id, &fx, &fy) || !view.ui().drop_decal(stain, fx, fy))
        fail("바닥에 데칼을 놓지 못함");
      ed.run("selection.set", editor::Json::parse("{\"ids\":[]}"));  // 기즈모 없이
      if (!frames(4)) return 1;
      std::printf("데칼: %zu개, 삼각형 %zu개\n", view.nodes().decal_count(), view.nodes().decal_triangles());
      if (view.nodes().decal_count() != 2) fail("데칼 두 개를 그리지 않음");
      // 데칼 자리 둘레 13×13 픽셀의 초록
      auto green_at = [&](editor::NodeId id, const char* label) {
        float sx = 0, sy = 0;
        if (!view.ui().project(id, &sx, &sy)) return -1;
        int gn = 0;
        device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
          if (!ok) return;
          for (int y = int(sy) - 6; y <= int(sy) + 6; ++y)
            for (int x = int(sx) - 6; x <= int(sx) + 6; ++x) {
              if (x < 0 || y < 0 || x >= int(kW) || y >= int(kH)) continue;
              const size_t i = (size_t(y) * kW + size_t(x)) * 4;
              const bool gr = rgba[i + 1] > rgba[i] + 40 && rgba[i + 1] > rgba[i + 2] + 40;
              gn += gr ? 1 : 0;
            }
        });
        std::printf("%s: 초록 %d/169 픽셀\n", label, gn);
        return gn;
      };
      read("데칼", argc > 1 ? std::string(argv[1]) + ".decal.png" : "");
      if (green_at(editor::NodeId(d1["id"].as_num()), "윗면 데칼") < 120) fail("상자 윗면 데칼이 안 보임");
      editor::NodeId floor_decal = 0;
      for (auto& [nid, node] : ed.scene().nodes())
        if (node.components["decal"].is_obj() && nid != editor::NodeId(d1["id"].as_num())) floor_decal = nid;
      if (green_at(floor_decal, "바닥 데칼") < 120) fail("바닥 데칼이 안 보임");
      // 알파 0인 둘레는 밑을 가리지 않는다: 윗면 데칼 상자의 모서리 쪽은 바둑판 그대로
      {
        float cx = 0, cy = 0;
        ui::Viewport& vp = view.viewport();
        if (!vp.camera().project(DVec3{0.40, 0.5, 0.40}, vp.view(), &cx, &cy)) {
          fail("모서리 자리를 화면에 비추지 못함");
        } else {
          int gc = 0, rb = 0;
          device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
            if (!ok) return;
            for (int y = int(cy) - 2; y <= int(cy) + 2; ++y)
              for (int x = int(cx) - 2; x <= int(cx) + 2; ++x) {
                const size_t i = (size_t(y) * kW + size_t(x)) * 4;
                gc += rgba[i + 1] > rgba[i] + 40 && rgba[i + 1] > rgba[i + 2] + 40 ? 1 : 0;
                rb += (rgba[i] > rgba[i + 1] + 40 || rgba[i + 2] > rgba[i + 1] + 40) ? 1 : 0;
              }
          });
          std::printf("윗면 데칼 모서리(알파 0): 초록 %d, 빨강·파랑 %d / 25\n", gc, rb);
          if (gc > 0 || rb < 20) fail("알파 0인 데칼 둘레가 밑을 가림");
        }
      }
      // 광원 (C3a): 바닥 옆에 빨간 점광원을 두면 그 둘레 바닥이 빨개지고, 끄면 돌아온다. render.info에 광원 수
      {
        ui::Viewport& vp = view.viewport();
        auto red_at = [&](DVec3 p) {
          float sx = 0, sy = 0;
          double sum = 0;
          int count = 0;
          if (!vp.camera().project(p, vp.view(), &sx, &sy)) return -1.0;
          device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
            if (!ok) return;
            for (int y = int(sy) - 3; y <= int(sy) + 3; ++y)
              for (int x = int(sx) - 3; x <= int(sx) + 3; ++x) {
                if (x < 0 || y < 0 || x >= int(kW) || y >= int(kH)) continue;
                const size_t i = (size_t(y) * kW + size_t(x)) * 4;
                sum += double(rgba[i]) - double(rgba[i + 1]);
                ++count;
              }
          });
          return count ? sum / count : -1.0;
        };
        const DVec3 spot_pt{2.6, 0.0, -0.6};  // 광원 표시(빛 색 팔면체)에 가리지 않는 바닥 자리
        // 예시 도시 지형이 이 자리보다 높아 해를 가리니, 상자·바닥·등만 보이게 따로 떼어 본다 (도시 숨김)
        const editor::Json lit = ed.run(
            "scene.create",
            editor::Json::parse(R"({"name":"빨간 등","shape":"light","position":[2.6,0.35,0.3],"select":false,
                                    "components":{"light":{"type":"point","color":[1,0,0],"intensity":200000,
                                                           "range":4,"enabled":false}}})"),
            "editor", &err);
        const editor::NodeId lit_id = editor::NodeId(lit["id"].is_num() ? lit["id"].as_num() : 0);
        auto light_enabled = [&](bool on) {
          editor::Json change = editor::Json::parse(R"({"component":"light","key":"enabled"})");
          change.set("value", on);
          editor::Json ids = editor::Json::array();
          ids.push(lit["id"]);
          change.set("ids", ids);
          ed.run("scene.set", change, "editor", &err);
        };
        auto isolate = [&](const std::vector<editor::NodeId>& keep) {
          ed.run("view.isolate", editor::Json::parse(R"({"on":false})"), "editor", &err);
          std::string list;
          for (editor::NodeId id : keep) list += (list.empty() ? "" : ",") + std::to_string(id);
          ed.run("selection.set", editor::Json::parse("{\"ids\":[" + list + "]}"));
          ed.run("view.isolate", editor::Json::parse(R"({"on":true})"), "editor", &err);
          ed.run("selection.set", editor::Json::parse("{\"ids\":[]}"));
        };
        isolate({1, floor_id, lit_id});
        if (vp.city_visible()) fail("떼어 보기에서 도시가 숨지 않음");
        if (!frames(3)) return 1;
        const double before = red_at(spot_pt);
        light_enabled(true);
        if (!frames(3)) return 1;
        const double after = red_at(spot_pt);
        read("광원 켬", argc > 1 ? std::string(argv[1]) + ".lit.png" : "");
        const editor::Json info = ed.run("render.info", editor::Json::object(), "editor", &err);
        std::printf("광원: 바닥 빨강-초록 %.1f → %.1f, 셰이딩 광원 %d/%d\n", before, after, int(info.num("lights", -1)),
                    int(info.num("lights_total", -1)));
        if (!(after > before + 12)) fail("점광원이 바닥을 밝히지 않음");
        if (int(info.num("lights", 0)) != 1) fail("render.info의 광원 수가 틀림");
        light_enabled(false);
        if (!frames(3)) return 1;
        const double offv = red_at(spot_pt);
        const editor::Json info2 = ed.run("render.info", editor::Json::object(), "editor", &err);
        std::printf("광원 끔: %.1f, 셰이딩 광원 %d/%d\n", offv, int(info2.num("lights", -1)), int(info2.num("lights_total", -1)));
        if (std::abs(offv - before) > 6) fail("광원을 꺼도 빛이 남음");
        read("광원", argc > 1 ? std::string(argv[1]) + ".light.png" : "");
        // 해 그림자 (C3a-2): 바닥 위에 띄운 판이 해 반대쪽 바닥 자리를 어둡게 하고, 해 그림자를 끄면 돌아온다
        const gfx::V3 sun = gfx::sun_direction(53, 59);
        ed.run("render.settings", editor::Json::parse(R"({"sun_elevation":53,"sun_azimuth":59,"sun_shadows":true})"),
               "editor", &err);
        const DVec3 shade_pt{2.2, 0.0, 0.7};
        const double lift = 0.8;
        editor::Json board = editor::Json::parse(R"({"name":"가림판","shape":"plane","select":false,
                                                    "components":{"mesh":{"size":[0.5,1,0.5],"color":[0.5,0.5,0.5]}}})");
        editor::Json bp = editor::Json::array();
        bp.push(shade_pt.x + sun[0] * lift / sun[1]);
        bp.push(lift);
        bp.push(shade_pt.z + sun[2] * lift / sun[1]);
        board.set("position", bp);
        const editor::Json made_board = ed.run("scene.create", board, "editor", &err);
        const editor::NodeId board_id = editor::NodeId(made_board["id"].is_num() ? made_board["id"].as_num() : 0);
        isolate({1, floor_id, lit_id, board_id});
        auto luma_at = [&](DVec3 p) {
          float sx = 0, sy = 0;
          double sum = 0;
          int count = 0;
          if (!vp.camera().project(p, vp.view(), &sx, &sy)) return -1.0;
          device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
            if (!ok) return;
            for (int y = int(sy) - 2; y <= int(sy) + 2; ++y)
              for (int x = int(sx) - 2; x <= int(sx) + 2; ++x) {
                if (x < 0 || y < 0 || x >= int(kW) || y >= int(kH)) continue;
                const size_t i = (size_t(y) * kW + size_t(x)) * 4;
                sum += (double(rgba[i]) + double(rgba[i + 1]) + double(rgba[i + 2])) / 3;
                ++count;
              }
          });
          return count ? sum / count : -1.0;
        };
        if (!frames(4)) return 1;
        const double shaded = luma_at(shade_pt), open = luma_at(spot_pt);
        const editor::Json si = ed.run("render.info", editor::Json::object(), "editor", &err);
        read("해 그림자", argc > 1 ? std::string(argv[1]) + ".shadow.png" : "");
        ed.run("render.settings", editor::Json::parse(R"({"sun_shadows":false})"), "editor", &err);
        if (!frames(4)) return 1;
        const double unshaded = luma_at(shade_pt);
        const editor::Json si2 = ed.run("render.info", editor::Json::object(), "editor", &err);
        std::printf("해 그림자: 가린 자리 %.1f (끄면 %.1f), 트인 자리 %.1f, 단계 %d, 그린 수 %d, 끄면 단계 %d\n", shaded,
                    unshaded, open, int(si.num("shadow_cascades", -1)), int(si.num("shadow_draws", -1)),
                    int(si2.num("shadow_cascades", -1)));
        if (int(si.num("shadow_cascades", 0)) < 1) fail("해 그림자 단계가 없음");
        if (!(shaded < unshaded - 25)) fail("판 그림자가 바닥에 지지 않음");
        if (!(open > shaded + 25)) fail("그림자 밖 바닥까지 어두움");
        if (int(si2.num("shadow_cascades", -1)) != 0) fail("해 그림자를 꺼도 그림자 패스가 돎");
        ed.run("render.settings", editor::Json::parse(R"({"sun_shadows":true})"), "editor", &err);
        // 점·스포트·면광 그림자: 해 쪽 빛줄기 위에 등을 달면 같은 판이 같은 자리를 가린다. 그림자를 끄면 돌아온다
        {
          const editor::Json old = ed.run("render.settings", editor::Json::object(), "editor", &err)["settings"];
          ed.run("render.settings", editor::Json::parse(R"({"sun_intensity":0,"env_intensity":0.1,"auto_exposure":false,
                                                            "rt_ao":false,"rt_reflections":false})"), "editor", &err);
          editor::Json lamp = editor::Json::parse(R"({"name":"그림자 등","shape":"light","select":false,
              "components":{"light":{"type":"point","unit":"cd","intensity":20000,"range":8,"width":0.2,"height":0.2,"cone_deg":80}}})");
          const double at[3] = {shade_pt.x + sun[0] * 1.6 / sun[1], 1.6, shade_pt.z + sun[2] * 1.6 / sun[1]};
          lamp.set("position", editor::Json::numbers(std::begin(at), std::end(at)));
          const editor::Json lamp_made = ed.run("scene.create", lamp, "editor", &err);
          if (!err.empty()) fail(("그림자 등: " + err).c_str());
          const editor::NodeId lamp_id = editor::NodeId(lamp_made["id"].is_num() ? lamp_made["id"].as_num() : 0);
          auto set_light = [&](const char* key, editor::Json value) {
            editor::Json change = editor::Json::parse(R"({"component":"light"})");
            editor::Json ids = editor::Json::array();
            ids.push(double(lamp_id));
            change.set("ids", ids);
            change.set("key", key);
            change.set("value", std::move(value));
            ed.run("scene.set", change, "editor", &err);
            if (!err.empty()) fail(("등 값 바꾸기: " + err).c_str());
          };
          editor::Json aim = editor::Json::parse("{\"ids\":[" + std::to_string(lamp_id) + "]}");
          const double to[3] = {shade_pt.x, shade_pt.y, shade_pt.z};
          aim.set("target", editor::Json::numbers(std::begin(to), std::end(to)));
          ed.run("light.aim", aim, "editor", &err);
          if (!err.empty()) fail(("등 돌리기: " + err).c_str());
          isolate({1, floor_id, lit_id, board_id, lamp_id});
          for (const char* mode : {"raster", "raytracing"}) {
            ed.run("render.settings", editor::Json::parse(std::string("{\"mode\":\"") + mode + "\"}"), "editor", &err);
            for (const char* type : {"point", "spot", "rect", "disk"}) {
              set_light("type", editor::Json(type));
              set_light("cast_shadow", editor::Json(false));
              if (!frames(4)) return 1;
              const double off = luma_at(shade_pt), off_open = luma_at(spot_pt);
              const int off_n = int(ed.run("render.info", editor::Json::object(), "editor", &err).num("local_shadows", -1));
              set_light("cast_shadow", editor::Json(true));
              if (!frames(4)) return 1;
              const double on = luma_at(shade_pt), on_open = luma_at(spot_pt);
              const editor::Json li = ed.run("render.info", editor::Json::object(), "editor", &err);
              read("광원 그림자", argc > 1 ? std::string(argv[1]) + ".local." + mode + "." + type + ".png" : "");
              std::printf("광원 그림자 %s %s: 가린 자리 %.1f → %.1f, 트인 자리 %.1f → %.1f, 광원 %d, 그린 수 %d\n", mode, type,
                          off, on, off_open, on_open, int(li.num("local_shadows", -1)), int(li.num("local_shadow_draws", -1)));
              if (!(on < off - 25)) fail("광원 그림자가 바닥에 지지 않음");
              if (std::abs(on_open - off_open) > 4) fail("광원 그림자가 트인 바닥까지 바꿈");
              if (off_n != 0 || int(li.num("local_shadows", -1)) != 1) fail("render.info의 그림자 지는 광원 수가 틀림");
            }
          }
          // 안개 속 빛: 짙은 안개에서 판 아래 그늘 속 공기만 어두워진다 (그늘과 눈 사이 안개의 밝기)
          {
            const editor::Json before_fog = ed.run("render.settings", editor::Json::object(), "editor", &err)["settings"];
            set_light("type", editor::Json("spot"));
            isolate({1, lamp_id, board_id});  // 바닥은 숨긴다: 바닥 그늘이 톤매핑을 거쳐 안개 밝기 재기에 섞인다
            for (const char* mode : {"raster", "raytracing"}) {
              ed.run("render.settings", editor::Json::parse(std::string("{\"mode\":\"") + mode +
                     R"(","fog":true,"fog_volumetric":true,"fog_lights":true,"fog_distance_density":120,"fog_height_density":0,
                         "fog_noise":0,"fog_start":0,"fog_steps":48,"fog_vol_distance":30})"), "editor", &err);
              if (!err.empty()) fail(("안개 설정: " + err).c_str());
              const DVec3 air{shade_pt.x + sun[0] * 0.4 / sun[1], 0.4, shade_pt.z + sun[2] * 0.4 / sun[1]};  // 판과 바닥 사이
              // 광원이 안개에 남긴 빛만: 안개 속 광원 빛을 켠 밝기 - 끈 밝기
              auto glow = [&](bool cast) {
                set_light("cast_shadow", editor::Json(cast));
                double v[2] = {0, 0};
                for (int on = 0; on < 2; ++on) {
                  ed.run("render.settings", editor::Json::parse(on ? R"({"fog_lights":true})" : R"({"fog_lights":false})"), "editor", &err);
                  if (!frames(4)) return -1.0;
                  v[on] = luma_at(air);
                }
                return v[1] - v[0];
              };
              const double lit_air = glow(false), dark_air = glow(true);
              read("안개 속 그림자", argc > 1 ? std::string(argv[1]) + ".foglight." + mode + ".png" : "");
              std::printf("안개 속 그림자 %s: 판 아래 공기에 남은 빛 %.1f → %.1f\n", mode, lit_air, dark_air);
              if (!(lit_air > 4 && dark_air < lit_air * 0.85)) fail("안개 속 광원 빛이 가려지지 않음");
            }
            ed.run("render.settings", before_fog, "editor", &err);
            isolate({1, floor_id, lit_id, board_id, lamp_id});
          }
          // 정한 수를 0으로 내리면 그림자가 없다
          ed.run("render.settings", editor::Json::parse(R"({"mode":"raster","local_shadows":0})"), "editor", &err);
          if (!frames(3)) return 1;
          if (int(ed.run("render.info", editor::Json::object(), "editor", &err).num("local_shadows", -1)) != 0)
            fail("local_shadows 0인데 광원 그림자를 그림");
          ed.run("scene.delete", editor::Json::parse("{\"ids\":[" + std::to_string(lamp_id) + "]}"), "editor", &err);
          ed.run("render.settings", old, "editor", &err);
          if (!err.empty()) fail(("설정 되돌리기: " + err).c_str());
          isolate({1, floor_id, lit_id, board_id});
          if (!frames(4)) return 1;
        }
        // 하드웨어 광선 질의와 소프트웨어 BVH가 같은 그림을 내는가 (장치가 받을 때만). 지금 장면을 두 번 그려
        // 8×8 칸 평균 밝기로 견준다. 물결처럼 시간이 가며 흐르는 것 때문에 하드웨어의 앞뒤로 소프트웨어를 그려 그 가운데와 견준다
        const bool rq = device->ray_query();
        if (!rq && std::getenv("PRISM_REQUIRE_RAY_QUERY")) fail("장치가 하드웨어 광선 질의를 받지 않음");
        if (!rq) std::printf("하드웨어 광선: 장치가 받지 않아 견주기를 건너뜀 (소프트웨어로 그림)\n");
        auto same_rays = [&](const char* label, const char* mode) {
          if (!rq) return true;
          std::vector<double> cells[3];  // 소프트웨어, 하드웨어, 다시 소프트웨어
          for (int k = 0; k < 3; ++k) {
            const bool hw = k == 1;
            ed.run("render.settings", editor::Json::parse(std::string("{\"mode\":\"") + mode + "\",\"rt_hardware\":" +
                   (hw ? "true}" : "false}")), "editor", &err);
            if (!frames(6)) return false;
            const editor::Json rt_info = ed.run("render.info", editor::Json::object(), "editor", &err);
            if (rt_info["rt"].flag("hardware", !hw) != hw) fail("rt_hardware 설정과 쓰는 광선이 다름");
            device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
              if (!ok) return;
              const auto v = view.ui().view();  // 3D 뷰 안쪽만 (명령 기록 칸의 글자는 설정마다 다르다)
              for (size_t y = size_t(v.y) + 8; y + 8 <= std::min(size_t(kH), size_t(v.y + v.h)); y += 8)
                for (size_t x = size_t(v.x) + 8; x + 8 <= std::min(size_t(kW), size_t(v.x + v.w)); x += 8) {
                  double sum = 0;
                  for (size_t j = 0; j < 8; ++j)
                    for (size_t i = 0; i < 8; ++i) {
                      const uint8_t* p = &rgba[((y + j) * kW + x + i) * 4];
                      sum += p[0] + p[1] + p[2];
                    }
                  cells[k].push_back(sum / 192.0);
                }
            });
          }
          if (cells[0].empty() || cells[0].size() != cells[1].size() || cells[0].size() != cells[2].size()) {
            fail("하드웨어 광선 견주기: 그림을 읽지 못함");
            return false;
          }
          double mean = 0, same = 0;
          int off = 0;
          for (size_t i = 0; i < cells[0].size(); ++i) {
            const double gap = std::abs(cells[1][i] - (cells[0][i] + cells[2][i]) / 2);
            mean += gap;
            same += std::abs(cells[0][i] - cells[2][i]);
            off += gap > 12;
          }
          mean /= double(cells[0].size());
          same /= double(cells[0].size());
          std::printf("하드웨어 광선 %s %s: 소프트웨어와 칸 밝기 차 평균 %.3f, 크게 다른 칸 %d/%d (소프트웨어 앞뒤 %.3f)\n", label, mode, mean,
                      off, int(cells[0].size()), same);
          if (mean > 0.25 + 0.25 * same || off > int(cells[0].size() / 400)) fail("하드웨어 광선과 소프트웨어 광선의 그림이 다름");
          return true;
        };
        // 레이트레이싱 (C6): 그림자 지도 세기를 0으로 내려도 광선 그림자로 판 그림자가 진다
        ed.run("render.settings",
               editor::Json::parse(R"({"mode":"raytracing","rt_ao":false,"rt_reflections":false,"rt_sun_angle":0,
                                       "shadow_strength":0})"),
               "editor", &err);
        if (!frames(4)) return 1;
        const double rt_shaded = luma_at(shade_pt), rt_open = luma_at(spot_pt);
        const editor::Json rti = ed.run("render.info", editor::Json::object(), "editor", &err);
        read("레이트레이싱 그림자", argc > 1 ? std::string(argv[1]) + ".rt.png" : "");
        // 가림(AO)과 반사를 켜도 검증 오류 없이 그린다
        ed.run("render.settings", editor::Json::parse(R"({"rt_ao":true,"rt_reflections":true,"rt_sun_angle":0.5})"),
               "editor", &err);
        if (!frames(2)) return 1;
        const double rt_ao_open = luma_at(spot_pt);
        // 경로 추적 레퍼런스: 표본이 쌓이고 판 그림자가 진다
        ed.run("render.settings", editor::Json::parse(R"({"mode":"path_tracing","path_bounces":2})"), "editor", &err);
        if (!frames(4)) return 1;
        const double pt_shaded = luma_at(shade_pt), pt_open = luma_at(spot_pt);
        const editor::Json pti = ed.run("render.info", editor::Json::object(), "editor", &err);
        read("경로 추적", argc > 1 ? std::string(argv[1]) + ".path.png" : "");
        // 빛 골라 쏘기: 빨간 점광원을 켜면 경로 추적 바닥도 붉어진다. 거르기를 끄면 잡티가 더 거칠다
        auto rough_at = [&](DVec3 p) {  // 이웃 화소 밝기 차의 평균
          float sx = 0, sy = 0;
          double sum = 0;
          int count = 0;
          if (!vp.camera().project(p, vp.view(), &sx, &sy)) return -1.0;
          device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
            if (!ok) return;
            for (int y = int(sy) - 6; y <= int(sy) + 6; ++y)
              for (int x = int(sx) - 6; x <= int(sx) + 6; ++x) {
                if (x < 0 || y < 0 || x + 1 >= int(kW) || y >= int(kH)) continue;
                const size_t i = (size_t(y) * kW + size_t(x)) * 4;
                sum += std::abs(double(rgba[i + 1]) - double(rgba[i + 5]));
                ++count;
              }
          });
          return count ? sum / count : -1.0;
        };
        const double pt_red0 = red_at(spot_pt);
        light_enabled(true);
        if (!frames(4)) return 1;
        const double pt_red1 = red_at(spot_pt), smooth = rough_at(spot_pt);
        read("경로 추적 광원", argc > 1 ? std::string(argv[1]) + ".pathlight.png" : "");
        ed.run("render.settings", editor::Json::parse(R"({"path_denoise":false})"), "editor", &err);
        light_enabled(false);  // 켜고 끄며 처음부터 다시 쌓는다 (같은 표본 수로 견준다)
        if (!frames(1)) return 1;
        light_enabled(true);
        if (!frames(4)) return 1;
        const double noisy = rough_at(spot_pt);
        ed.run("render.settings", editor::Json::parse(R"({"path_denoise":true})"), "editor", &err);
        light_enabled(false);
        std::printf("경로 추적 광원: 빨강-초록 %.1f → %.1f, 이웃 차 거름 %.2f, 안 거름 %.2f\n", pt_red0, pt_red1, smooth, noisy);
        if (!(pt_red1 > pt_red0 + 12)) fail("경로 추적에서 점광원이 바닥을 밝히지 않음");
        if (!(smooth < noisy)) fail("경로 추적 잡티 거르기가 잡티를 줄이지 않음");
        ed.run("render.settings", editor::Json::parse(R"({"mode":"raster","shadow_strength":1})"),
               "editor", &err);
        std::printf("레이트레이싱: 가린 자리 %.1f, 트인 자리 %.1f (가림 켜면 %.1f), 삼각형 %d, 인스턴스 %d, %.2f ms · "
                    "경로 추적 가린 자리 %.1f, 트인 자리 %.1f, 표본 %d\n",
                    rt_shaded, rt_open, rt_ao_open, int(rti["rt"].num("triangles", -1)), int(rti["rt"].num("instances", -1)),
                    rti["rt"].num("build_ms", -1), pt_shaded, pt_open, int(pti["rt"].num("path_samples", -1)));
        if (!rti["rt"].flag("active", false)) fail("render.info가 레이트레이싱을 모름");
        if (!rti["rt"].flag("pixel_gi", false) || rti["rt"].num("gi_width", 0) < 1) fail("픽셀 GI를 그리지 않음");
        if (int(rti["rt"].num("instances", 0)) < 2) fail("BVH에 바닥과 판이 없음");
        if (!(rt_shaded < unshaded - 25)) fail("광선 그림자가 판 그림자를 만들지 않음");
        if (!(rt_open > rt_shaded + 25)) fail("광선 그림자가 트인 바닥까지 어둡게 함");
        if (!(rt_ao_open > 0)) fail("가림·반사를 켜고 그리지 못함");
        if (!pti["rt"].flag("path_trace", false) || int(pti["rt"].num("path_samples", 0)) < 3)
          fail("경로 추적이 표본을 쌓지 않음");
        if (!(pt_open > pt_shaded + 25)) fail("경로 추적에서 판 그림자가 지지 않음");
        // 오래 쌓기: 표본이 많아져도 그늘 밝기가 그대로다 (16비트 평균이 작은 변화를 버리면 어두워진다).
        // 소프트웨어 Vulkan에서는 128장이 몇 분 걸려 건너뛴다
        if (device->info().adapter.find("llvmpipe") != std::string::npos) {
          std::printf("오래 쌓기: 소프트웨어 장치라 건너뜀\n");
        } else {
          ed.run("render.settings", editor::Json::parse(R"({"mode":"path_tracing","path_denoise":false,"auto_exposure":false})"), "editor", &err);
          if (!frames(16)) return 1;
          const double few = luma_at(shade_pt);
          if (!frames(112)) return 1;
          const double many = luma_at(shade_pt);
          ed.run("render.settings", editor::Json::parse(R"({"mode":"raster","path_denoise":true,"auto_exposure":true})"), "editor", &err);
          std::printf("오래 쌓기: 그늘 자리 표본 16개 %.2f, 128개 %.2f\n", few, many);
          if (!(many > few - 0.6)) fail("경로 추적을 오래 쌓으면 어두워짐");  // 고치기 전 -0.91
        }
        // 유리: 가림판에 유리 재질을 입히면 해가 지나가 바닥 그늘이 걷힌다 (래스터 그림자 지도, 광선, 경로 추적)
        {
          editor::Json gm = ed.run("material.create", editor::Json::parse(
              R"({"name":"유리판","base_color":[1,1,1],"roughness":0.03,"transmission":1,"ior":1.5,"thin":true})"), "editor", &err);
          auto assign = [&](const std::string& mat_id) {
            editor::Json args = editor::Json::object();
            editor::Json ids = editor::Json::array();
            ids.push(double(board_id));
            args.set("ids", ids);
            args.set("material", mat_id);
            ed.run("material.assign", args, "editor", &err);
            if (!err.empty()) fail(("유리판 재질 입히기: " + err).c_str());
          };
          assign(gm.str("id"));
          double through[3] = {0, 0, 0};
          const char* modes[3] = {"raster", "raytracing", "path_tracing"};
          for (int k = 0; k < 3; ++k) {
            ed.run("render.settings", editor::Json::parse(std::string("{\"mode\":\"") + modes[k] + "\"}"), "editor", &err);
            if (!frames(4)) return 1;
            through[k] = luma_at(shade_pt);
            read("유리판", argc > 1 ? std::string(argv[1]) + ".glass." + modes[k] + ".png" : "");
          }
          ed.run("render.settings", editor::Json::parse(R"({"mode":"raster"})"), "editor", &err);
          assign("");
          if (!frames(2)) return 1;
          std::printf("유리판: 그늘 자리 래스터 %.1f, 레이트레이싱 %.1f, 경로 추적 %.1f\n", through[0], through[1], through[2]);
          if (!(through[0] > shaded + 25)) fail("유리 그림자가 래스터에서 걷히지 않음");
          if (!(through[1] > rt_shaded + 25)) fail("유리 그림자가 레이트레이싱에서 걷히지 않음");
          if (!(through[2] > pt_shaded + 25)) fail("유리 그림자가 경로 추적에서 걷히지 않음");
          // 색유리: 빨간 유리판 그늘이 빨갛게 물든다
          const editor::Json rm = ed.run("material.create", editor::Json::parse(
              R"({"name":"빨간 유리","base_color":[1,0.1,0.1],"roughness":0.03,"transmission":1,"ior":1.5,"thin":true})"), "editor", &err);
          assign(rm.str("id"));
          for (int k = 0; k < 3; ++k) {
            ed.run("render.settings", editor::Json::parse(std::string("{\"mode\":\"") + modes[k] + "\"}"), "editor", &err);
            if (!frames(4)) return 1;
            const double tinted = red_at(shade_pt), plain = red_at(spot_pt);
            read("색유리", argc > 1 ? std::string(argv[1]) + ".tint." + modes[k] + ".png" : "");
            std::printf("색유리 %s: 그늘 빨강-초록 %.1f, 트인 자리 %.1f\n", modes[k], tinted, plain);
            if (!(tinted > plain + 40)) fail("색유리를 지난 빛이 물들지 않음");
            if (k && !same_rays("색유리", modes[k])) return 1;
          }
          // 속이 찬 유리: 공 너머가 꺾여 보인다 (얇은 유리면 그대로 비친다). 공 뒤 바닥에 어두운 판 그늘이 있다
          const editor::Json solid = ed.run("material.create", editor::Json::parse(
              R"({"name":"유리 덩어리","base_color":[1,1,1],"roughness":0,"transmission":1,"ior":1.5,"thin":false})"), "editor", &err);
          assign("");
          const DVec3 eye = vp.camera().eye();
          const DVec3 center = shade_pt + (eye - shade_pt) * 0.25;
          editor::Json ball = editor::Json::parse(R"({"name":"유리공","shape":"sphere","select":false,"components":{"mesh":{"size":[0.6,0.6,0.6]}}})");
          const double mp[3] = {center.x, center.y, center.z};
          ball.set("position", editor::Json::numbers(std::begin(mp), std::end(mp)));
          const editor::NodeId ball_id = editor::NodeId(ed.run("scene.create", ball, "editor", &err)["id"].as_num());
          isolate({1, floor_id, lit_id, board_id, ball_id});
          auto pixels = [&] {
            std::vector<uint8_t> px;
            device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
              if (ok) px.assign(rgba.begin(), rgba.end());
            });
            return px;
          };
          for (int k = 0; k < 3; ++k) {
            ed.run("render.settings", editor::Json::parse(std::string("{\"mode\":\"") + modes[k] + "\"}"), "editor", &err);
            std::vector<uint8_t> shot[2];
            for (int t = 0; t < 2; ++t) {
              editor::Json args = editor::Json::parse("{\"ids\":[" + std::to_string(ball_id) + "]}");
              args.set("material", t ? solid.str("id") : gm.str("id"));
              ed.run("material.assign", args, "editor", &err);
              if (!frames(k == 2 ? 12 : 6)) return 1;
              shot[t] = pixels();
            }
            read("유리공", argc > 1 ? std::string(argv[1]) + ".ball." + modes[k] + ".png" : "");
            size_t moved = 0;
            for (size_t i = 0; i + 3 < std::min(shot[0].size(), shot[1].size()); i += 4)
              moved += std::abs(int(shot[0][i + 1]) - int(shot[1][i + 1])) > 20;
            std::printf("유리공 %s: 얇은 유리와 다른 화소 %d\n", modes[k], int(moved));
            if (moved < 300) fail("속이 찬 유리가 뒤를 꺾지 않음");
            if (k && !same_rays("유리공", modes[k])) return 1;
          }
          ed.run("scene.delete", editor::Json::parse("{\"ids\":[" + std::to_string(ball_id) + "]}"), "editor", &err);
          isolate({1, floor_id, lit_id, board_id});
          // 오려 내기: 가운데가 뚫린 그림을 입히면 가운데로만 해가 지나간다 (그림자 지도, 이 셰이더의 광선, 경로 추적)
          const std::string hole = (dir / "hole.png").string();
          std::vector<uint8_t> hp(64 * 64 * 4, 255);
          for (uint32_t y = 0; y < 64; ++y)
            for (uint32_t x = 0; x < 64; ++x)
              if (x >= 16 && x < 48 && y >= 16 && y < 48) hp[(size_t(y) * 64 + x) * 4 + 3] = 0;
          if (!image::write_png(hole, hp, 64, 64)) return 1;
          editor::Json ca = editor::Json::parse(R"({"name":"뚫린 판","base_color":[1,1,1],"roughness":1,"alpha_cutoff":0.5})");
          ca.set("base_map", hole);
          const editor::Json cm = ed.run("material.create", ca, "editor", &err);
          if (!err.empty()) fail(("뚫린 판 재질: " + err).c_str());
          assign(cm.str("id"));
          const DVec3 rim_pt{shade_pt.x + 0.19, 0, shade_pt.z + 0.19};
          for (int k = 0; k < 3; ++k) {
            ed.run("render.settings", editor::Json::parse(std::string("{\"mode\":\"") + modes[k] + "\"}"), "editor", &err);
            if (!frames(4)) return 1;
            const double mid = luma_at(shade_pt), rim = luma_at(rim_pt);
            read("뚫린 판", argc > 1 ? std::string(argv[1]) + ".cutout." + modes[k] + ".png" : "");
            std::printf("뚫린 판 %s: 가운데 %.1f, 테두리 그늘 %.1f\n", modes[k], mid, rim);
            if (!(mid > rim + 25)) fail("오려 낸 재질의 그림자가 뚫리지 않음");
            if (k && !same_rays("뚫린 판", modes[k])) return 1;
          }
          ed.run("render.settings", editor::Json::parse(R"({"mode":"raster"})"), "editor", &err);
          assign("");
          if (!frames(2)) return 1;
        }
        // 거칠기·금속도·가림(AO) 그림: 바닥에 반반 그림을 입히면 한 재질 안에서 화소마다 달라진다. 바닥만 보며 가로줄의 밝기 폭을 잰다
        {
          const editor::Json old = ed.run("render.settings", editor::Json::object(), "editor", &err)["settings"];
          ed.run("render.settings", editor::Json::parse(R"({"auto_exposure":false,"rt_ao":false})"), "editor", &err);
          isolate({floor_id});
          const std::string half = (dir / "half.png").string();
          std::vector<uint8_t> px(64 * 64 * 4, 255);
          for (size_t i = 0; i < 64 * 64; ++i)
            if (i % 64 < 32) px[i * 4] = px[i * 4 + 1] = px[i * 4 + 2] = 40;
          if (!image::write_png(half, px, 64, 64)) return 1;
          auto spread = [&](const char* values, const std::string& key, const std::string& mode, const std::string& shot) {
            editor::Json args = editor::Json::parse(values);
            args.set("name", "반반 " + key);
            if (!key.empty()) args.set(key, half);
            const std::string made_id = ed.run("material.create", args, "editor", &err).str("id");
            if (!err.empty()) fail(("반반 재질: " + err).c_str());
            editor::Json put = editor::Json::parse("{\"ids\":[" + std::to_string(floor_id) + "]}");
            put.set("material", made_id);
            ed.run("material.assign", put, "editor", &err);
            ed.run("render.settings", editor::Json::parse("{\"mode\":\"" + mode + "\"}"), "editor", &err);
            if (!frames(mode == "raster" ? 4 : 16)) return -1.0;
            read("반반", argc > 1 && !shot.empty() ? std::string(argv[1]) + "." + shot + "." + mode + ".png" : "");
            double lo = 1e9, hi = -1e9;
            for (int k = 0; k < 25; ++k) {
              const double v = luma_at({0.4 + 0.1 * k, 0, 0});
              lo = std::min(lo, v);
              hi = std::max(hi, v);
            }
            return hi - lo;
          };
          const char* metal = R"({"base_color":[0.8,0.8,0.8],"roughness":1,"metallic":1})";
          // 거칠기가 1이면 금속과 비금속의 밝기가 비슷해 장치 차이에 묻힌다. 금속도는 둘레가 비치는 매끈한 금속으로 잰다
          const char* shiny = R"({"base_color":[0.8,0.8,0.8],"roughness":0.4,"metallic":1})";
          const char* chalk = R"({"base_color":[0.8,0.8,0.8],"roughness":1,"metallic":0})";
          for (const std::string mode : {"raster", "raytracing", "path_tracing"}) {
            const double plain_metal = spread(metal, "", mode, ""), rough = spread(metal, "roughness_map", mode, "rough"),
                         plain_shiny = spread(shiny, "", mode, ""), metallic = spread(shiny, "metallic_map", mode, "metal");
            // 가림: 둘레 빛만 있을 때는 듣고, 해만 있을 때는 그림이 없는 것과 같아야 한다
            auto light = [&](double sun_k, double env_k) {
              editor::Json set_light = editor::Json::object();
              set_light.set("sun_intensity", old.num("sun_intensity", 1) * sun_k);
              set_light.set("env_intensity", old.num("env_intensity", 1) * env_k);
              ed.run("render.settings", set_light, "editor", &err);
              if (!err.empty()) fail(("빛 설정: " + err).c_str());
            };
            light(0, 1);
            const double plain = spread(chalk, "", mode, ""), ao = spread(chalk, "ao_map", mode, "ao");
            light(1, 0);
            const double plain_sun = spread(chalk, "", mode, ""), ao_sun = spread(chalk, "ao_map", mode, "");
            light(1, 1);
            std::printf("반반 그림 %s: 금속 %.1f → 거칠기 %.1f, 매끈한 금속 %.1f → 금속도 %.1f · 석회 둘레 빛 %.1f → 가림 %.1f, 해 %.1f → 가림 %.1f\n",
                        mode.c_str(), plain_metal, rough, plain_shiny, metallic, plain, ao, plain_sun, ao_sun);
            if (!(rough > plain_metal + 8)) fail("거칠기 그림이 화소마다 듣지 않음");
            if (!(metallic > plain_shiny + 25)) fail("금속도 그림이 화소마다 듣지 않음");
            if (mode == "path_tracing") {
              if (std::abs(ao - plain) > 6) fail("경로 추적이 가림 그림을 씀 (광선이 직접 구해야 함)");
            } else {
              if (!(ao > plain + 8)) fail("가림 그림이 둘레 빛을 줄이지 않음");
            }
            if (std::abs(ao_sun - plain_sun) > 6) fail("가림 그림이 햇빛까지 줄임");
          }
          const auto* oe = view.nodes().textures().entry(viewer::orm_files("", half, ""), viewer::TextureUse::Orm);
          if (!oe || !oe->texture.id || oe->mips != 7 || (device->supports(gpu::Format::BC1) && oe->format != gpu::Format::BC1))
            fail("거칠기 그림을 밉과 BC1로 올리지 않음");
          // 굴절하는 유리에 그림을 입혀도 검증 오류 없이 그린다 (17번 자리를 뒤 장면과 나눠 쓴다)
          spread(R"({"transmission":1,"thin":false,"roughness":0.5})", "roughness_map", "raster", "glassrough");
          ed.run("material.assign", editor::Json::parse("{\"ids\":[" + std::to_string(floor_id) + "],\"material\":\"\"}"), "editor", &err);
          ed.run("render.settings", old, "editor", &err);
          isolate({1, floor_id, lit_id, board_id});
          if (!frames(2)) return 1;
        }
        // 뼈대 메시와 표정: 관절이나 표정만 바꿔도 그림자가 새 자리로 간다 (그림자 지도, 광선, 경로 추적)
        for (const bool face : {false, true}) {
          const std::string what = face ? "표정" : "뼈대";
          const std::string file = (dir / "board.gltf").string();
          std::ofstream(file, std::ios::binary) << (face ? morph_board() : skinned_board());
          editor::Json args = editor::Json::object();
          args.set("path", file);
          args.set("position", board["position"]);
          const editor::Json doll = ed.run("file.import", args, "editor", &err);
          if (!err.empty() || doll["nodes"].size() < (face ? 2u : 4u)) fail((what + " 메시 가져오기: " + err).c_str());
          auto nid = [&](size_t i) { return editor::NodeId(doll["nodes"][i].as_num()); };
          if (face) isolate({1, floor_id, lit_id, nid(0), nid(1)});
          else isolate({1, floor_id, lit_id, nid(0), nid(1), nid(2), nid(3)});
          const DVec3 moved_pt{shade_pt.x + 0.7, 0, shade_pt.z};
          const char* modes[3] = {"raster", "raytracing", "path_tracing"};
          for (const char* mode : modes) {
            ed.run("render.settings", editor::Json::parse(std::string("{\"mode\":\"") + mode + "\"}"), "editor", &err);
            double here[2] = {0, 0}, there[2] = {0, 0};
            for (int k = 0; k < 2; ++k) {
              if (face) ed.run("morph.set", editor::Json::parse("{\"id\":" + std::to_string(nid(1)) + ",\"weights\":{\"옆으로\":" + (k ? "1" : "0") + "}}"), "editor", &err);
              else ed.run("anim.pose.set", editor::Json::parse("{\"items\":[{\"node\":" + std::to_string(nid(3)) + ",\"position\":[" +
                     (k ? "0.7" : "0") + ",0,0]}],\"key\":false}"), "editor", &err);
              if (!err.empty()) fail((what + " 옮기기: " + err).c_str());
              if (!frames(6)) return 1;
              here[k] = luma_at(shade_pt);
              there[k] = luma_at(moved_pt);
            }
            read((what + " 그림자").c_str(), argc > 1 ? std::string(argv[1]) + (face ? ".morph." : ".skin.") + mode + ".png" : "");
            std::printf("%s 그림자 %s: 처음 자리 %.1f → %.1f, 옮긴 자리 %.1f → %.1f\n", what.c_str(), mode, here[0], here[1], there[0], there[1]);
            if (!(here[1] > here[0] + 25 && there[1] < there[0] - 25)) fail((what + " 메시의 그림자가 자세를 따라가지 않음").c_str());
            if (mode != modes[0] && !same_rays(what.c_str(), mode)) return 1;
          }
          ed.run("render.settings", editor::Json::parse(R"({"mode":"raster"})"), "editor", &err);
          ed.run("scene.delete", editor::Json::parse("{\"ids\":[" + std::to_string(nid(0)) + "]}"), "editor", &err);
          isolate({1, floor_id, lit_id, board_id});
          if (!frames(3)) return 1;
        }
        // 수면 그림자: 바닥 위에 흐린 밝은 물을 얇게 깔면 판 그림자가 물 위에도 진다. 경로 추적에도 물이 보인다
        {
          const editor::Json lake = ed.run("scene.create", editor::Json::parse(
              R"({"name":"물판","shape":"water","select":false,"components":{"transform":{"position":[0,0.05,0],"scale":[40,1,40]},
                  "water":{"kind":"lake","color":[0.1,0.5,0.9],"clarity":0.2,"waves":0,"foam":0}}})"), "editor", &err);
          if (!frames(4)) return 1;
          const double w_shaded = luma_at(shade_pt), w_open = luma_at(spot_pt);
          read("물 그림자", argc > 1 ? std::string(argv[1]) + ".water.png" : "");
          ed.run("render.settings", editor::Json::parse(R"({"mode":"path_tracing"})"), "editor", &err);
          if (!frames(12)) return 1;
          const double wp_shaded = luma_at(shade_pt), wp_open = luma_at(spot_pt);
          read("물 경로 추적", argc > 1 ? std::string(argv[1]) + ".waterpath.png" : "");
          const editor::Json wi = ed.run("render.info", editor::Json::object(), "editor", &err);
          if (!same_rays("물", "path_tracing")) return 1;
          ed.run("render.settings", editor::Json::parse(R"({"mode":"raster"})"), "editor", &err);
          ed.run("scene.delete", editor::Json::parse("{\"ids\":[" + std::to_string(int(lake["id"].as_num())) + "]}"), "editor", &err);
          if (!frames(3)) return 1;
          std::printf("물: 래스터 가린 자리 %.1f, 트인 자리 %.1f · 경로 추적 %.1f, %.1f\n", w_shaded, w_open, wp_shaded, wp_open);
          if (!(w_open > w_shaded + 8)) fail("판 그림자가 수면에 지지 않음");
          if (!(wp_open > wp_shaded + 8)) fail("경로 추적 수면에 판 그림자가 지지 않음");
          if (!(std::abs(wp_open - pt_open) > 5)) fail("경로 추적에 물이 보이지 않음");
          if (int(wi["rt"].num("instances", 0)) <= int(pti["rt"].num("instances", 0))) fail("BVH에 물이 없음");
        }
        // 해와 달 (184): 해를 지평선 아래로 내리면 바닥이 달빛으로 어두워지고 하늘도 밤빛이 된다 (노출 고정)
        ed.run("render.settings", editor::Json::parse(R"({"auto_exposure":false})"), "editor", &err);
        if (!frames(3)) return 1;
        // 하늘: 3D 뷰 왼쪽 가장자리 (판과 도구줄이 닿지 않는 자리)
        auto sky_luma = [&] {
          const auto rect = view.ui().view();
          const int sx = int(rect.x + rect.w * 0.06f), sy = int(rect.y + rect.h * 0.4f);
          double sum = 0;
          device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
            if (!ok) return;
            const size_t i = (size_t(sy) * kW + size_t(sx)) * 4;
            sum = (double(rgba[i]) + double(rgba[i + 1]) + double(rgba[i + 2])) / 3;
          });
          return sum;
        };
        const double day_floor = luma_at(spot_pt), day_sky = sky_luma();
        ed.run("render.settings", editor::Json::parse(R"({"sun_elevation":-30})"), "editor", &err);
        if (!frames(4)) return 1;
        const double night_floor = luma_at(spot_pt), night_sky = sky_luma();
        const editor::Json ni = ed.run("render.info", editor::Json::object(), "editor", &err);
        read("밤", argc > 1 ? std::string(argv[1]) + ".night.png" : "");
        std::printf("해와 달: 바닥 %.1f → %.1f, 하늘 %.1f → %.1f, 직사광 %s, 그림자 %s\n", day_floor, night_floor, day_sky,
                    night_sky, ni["sky"].str("direct").c_str(), ni.str("shadow_from").c_str());
        if (ni["sky"].str("direct") != "moon") fail("해가 지평선 아래인데 달빛이 아님");
        if (!(night_floor < day_floor * 0.5)) fail("밤에 바닥이 어두워지지 않음");
        if (!(night_sky < day_sky * 0.5)) fail("밤에 하늘이 어두워지지 않음");
        ed.run("render.settings", editor::Json::parse(R"({"sun_elevation":53,"auto_exposure":true})"), "editor", &err);
        // 하늘·안개 (C4a 218·219): 물리 하늘의 하루 (한낮 파랑 → 노을 붉음 → 밤 어둠), 구름, HDR 그림 하늘, 안개
        {
          ed.run("render.settings", editor::Json::parse(R"({"auto_exposure":false,"sky_mode":"physical","atmo_aerial":0})"),
                 "editor", &err);
          // 하늘을 보도록 카메라를 들어 올린다 (지평선 위 10도)
          const ui::ViewCamera saved_cam = vp.camera();
          vp.camera().target = {0, 5, 0};
          vp.camera().pitch = -10;
          vp.camera().distance = 5;
          auto sky_rgb = [&] {
            const auto rect = view.ui().view();
            const int sx = int(rect.x + rect.w * 0.06f), sy = int(rect.y + rect.h * 0.4f);
            std::array<double, 3> acc{0, 0, 0};
            device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
              if (!ok) return;
              for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {
                  const size_t i = (size_t(sy + dy) * kW + size_t(sx + dx)) * 4;
                  for (size_t k = 0; k < 3; ++k) acc[k] += rgba[i + k] / 25.0;
                }
            });
            return acc;
          };
          auto at_sun = [&](double elevation, const char* name) {
            editor::Json a = editor::Json::object();
            a.set("sun_elevation", elevation);
            ed.run("render.settings", a, "editor", &err);
            if (!frames(4)) return std::array<double, 3>{-1, -1, -1};
            read(name, argc > 1 ? std::string(argv[1]) + "." + name + ".png" : "");
            return sky_rgb();
          };
          const auto noon = at_sun(53, "sky_noon");
          const editor::Json pi = ed.run("render.info", editor::Json::object(), "editor", &err);
          const auto dusk = at_sun(3, "sky_dusk");
          const auto night = at_sun(-30, "sky_night");
          const double noon_l = (noon[0] + noon[1] + noon[2]) / 3, night_l = (night[0] + night[1] + night[2]) / 3;
          std::printf("물리 하늘: 한낮 (%.0f,%.0f,%.0f) 노을 (%.0f,%.0f,%.0f) 밤 (%.0f,%.0f,%.0f), 방식 %s, LUT %.2f ms\n", noon[0],
                      noon[1], noon[2], dusk[0], dusk[1], dusk[2], night[0], night[1], night[2],
                      pi["sky"].str("mode").c_str(), pi["sky"].num("atmosphere_ms", -1));
          if (pi["sky"].str("mode") != "physical") fail("render.info의 하늘 방식이 physical이 아님");
          if (!(noon[2] > noon[0] + 10)) fail("물리 하늘 한낮이 파랗지 않음");
          if (!(dusk[0] / std::max(1.0, dusk[2]) > noon[0] / std::max(1.0, noon[2]) + 0.15)) fail("노을에 하늘이 붉어지지 않음");
          if (!(night_l < noon_l * 0.4)) fail("물리 하늘 밤이 어둡지 않음");
          // 해·달 원반: 천체를 겨누면 가운데에 둘레 하늘보다 밝은 원반이 있고, 크기를 네 배로 하면 넓이가 열여섯 배쯤 된다
          {
            const ui::ViewCamera aimed_from = vp.camera();
            vp.camera().target = {0, 500, 0};
            vp.camera().yaw = 0;  // 방위 180도를 본다
            vp.camera().pitch = -30;
            ed.run("render.settings", editor::Json::parse(R"({"lens_flare":0,"lens_starburst":0,"bloom":0,"stars":true})"), "editor", &err);
            const auto disc = [&](const char* mode, bool moon, double size) {
              editor::Json a = editor::Json::object();
              a.set("sky_mode", std::string(mode));
              a.set("sun_elevation", moon ? -30.0 : 30.0);
              a.set("sun_azimuth", moon ? 0.0 : 180.0);
              a.set(moon ? "moon_size" : "sun_size", size);
              ed.run("render.settings", a, "editor", &err);
              int count = 0;
              if (!frames(6)) return count;
              const std::string name = std::string(moon ? "moon_" : "sun_") + mode;
              read(name.c_str(), argc > 1 ? std::string(argv[1]) + "." + name + ".png" : "");
              const auto vr = view.ui().view();
              device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
                if (!ok) return;
                const auto sum = [&](float x, float y) {
                  const size_t i = (size_t(y) * kW + size_t(x)) * 4;
                  return int(rgba[i]) + rgba[i + 1] + rgba[i + 2];
                };
                // 해 둘레는 하늘도 밝아서 하얗게 찬 화소만, 달은 옆 하늘보다 밝은 화소를 센다
                const int over = moon ? sum(vr.x + vr.w * 0.5f - vr.h * 0.2f, vr.y + vr.h * 0.5f) + 45 : 700;
                for (float y = vr.y + vr.h * 0.3f; y < vr.y + vr.h * 0.7f; ++y)
                  for (float x = vr.x + vr.w * 0.5f - vr.h * 0.2f; x < vr.x + vr.w * 0.5f + vr.h * 0.2f; ++x)
                    if (sum(x, y) > over) ++count;
              });
              return count;
            };
            for (const char* mode : {"simple", "physical"})
              for (const bool moon : {false, true}) {
                const int small = disc(mode, moon, 2), big = disc(mode, moon, 8);
                std::printf("%s 원반 (%s): 크기 2에서 %d화소, 8에서 %d화소\n", moon ? "달" : "해", mode, small, big);
                if (small < 20) fail("원반이 보이지 않음");
                if (big < small * 8 || big > small * 32) fail("원반이 크기 설정만큼 커지지 않음");
              }
            // 스타버스트·플레어: 해가 보이면 하얗게 찬 화소가 늘고, 끄면 돌아온다
            {
              const int off = disc("simple", false, 4);
              ed.run("render.settings", editor::Json::parse(R"({"lens_starburst":2})"), "editor", &err);
              const int burst = disc("simple", false, 4);
              ed.run("render.settings", editor::Json::parse(R"({"lens_starburst":0})"), "editor", &err);
              const int again = disc("simple", false, 4);
              std::printf("스타버스트: 하얀 화소 %d → %d, 끄면 %d\n", off, burst, again);
              if (burst < off * 11 / 10) fail("스타버스트가 해에서 뻗지 않음");
              if (std::abs(again - off) > off / 20 + 2) fail("스타버스트를 꺼도 남음");
            }
            const gfx::RenderSettings base;
            editor::Json back = editor::Json::object();
            back.set("sky_mode", std::string("physical"));
            back.set("sun_size", base.sun_size);
            back.set("moon_size", base.moon_size);
            back.set("lens_flare", base.lens_flare);
            back.set("lens_starburst", base.lens_starburst);
            back.set("bloom", base.bloom);
            back.set("sun_azimuth", base.sun_azimuth);
            ed.run("render.settings", back, "editor", &err);
            vp.camera() = aimed_from;
          }
          // 구름: 한낮 하늘을 다 덮으면 위쪽 하늘이 하얘진다 (파랑이 줄고 빨강이 는다)
          at_sun(53, "sky_noon");
          auto top_rgb = [&] {
            std::array<double, 3> acc{0, 0, 0};
            const auto rect = view.ui().view();
            const int sx = int(rect.x + rect.w * 0.5f), sy = int(rect.y + rect.h * 0.25f);  // 도구 막대 아래
            device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
              if (!ok) return;
              const size_t i = (size_t(sy) * kW + size_t(sx)) * 4;
              for (size_t k = 0; k < 3; ++k) acc[k] = rgba[i + k];
            });
            return acc;
          };
          const auto clear = top_rgb();
          ed.run("render.settings", editor::Json::parse(R"({"clouds":true,"cloud_cover":1,"cloud_density":1,"cloud_height":300})"),
                 "editor", &err);
          if (!frames(4)) return 1;
          const auto cloudy = top_rgb();
          read("구름", argc > 1 ? std::string(argv[1]) + ".clouds.png" : "");
          std::printf("구름: 맑음 (%.0f,%.0f,%.0f) → 흐림 (%.0f,%.0f,%.0f)\n", clear[0], clear[1], clear[2], cloudy[0], cloudy[1], cloudy[2]);
          if (!(cloudy[0] > clear[0] + 15)) fail("구름이 하늘을 덮지 않음");
          ed.run("render.settings", editor::Json::parse(R"({"clouds":false})"), "editor", &err);
          // HDR 그림 하늘: 위는 빨강, 아래는 초록인 등장방형 그림 → 하늘 배경이 빨갛다
          const std::string sky_png = (dir / "sky_image.png").string();
          std::vector<uint8_t> sky_px(64 * 32 * 4);
          for (size_t y = 0; y < 32; ++y)
            for (size_t x = 0; x < 64; ++x) {
              uint8_t* q = &sky_px[(y * 64 + x) * 4];
              q[0] = y < 16 ? 230 : 20;
              q[1] = y < 16 ? 20 : 200;
              q[2] = 20;
              q[3] = 255;
            }
          if (!image::write_png(sky_png, sky_px, 64, 32)) return 1;
          editor::Json im = editor::Json::object();
          im.set("sky_mode", std::string("image"));
          im.set("sky_image", sky_png);
          ed.run("render.settings", im, "editor", &err);
          if (!frames(4)) return 1;
          const auto img = sky_rgb();
          const editor::Json ii = ed.run("render.info", editor::Json::object(), "editor", &err);
          read("그림 하늘", argc > 1 ? std::string(argv[1]) + ".sky_image.png" : "");
          std::printf("그림 하늘: (%.0f,%.0f,%.0f), 방식 %s\n", img[0], img[1], img[2], ii["sky"].str("mode").c_str());
          if (ii["sky"].str("mode") != "image") fail("그림 하늘이 그려지지 않음");
          if (!(img[0] > img[1] + 40 && img[0] > img[2] + 40)) fail("그림 하늘이 그림 색(빨강)이 아님");
          // 안개는 바닥을 보는 처음 카메라로
          vp.camera() = saved_cam;
          ed.run("render.settings", editor::Json::parse(R"({"sky_mode":"physical"})"), "editor", &err);
          // 구름 그림자: 하늘을 다 덮은 구름 밑의 바닥은 고르게 줄인 때(세기 0)보다 어둡고, render.info가 안다
          ed.run("render.settings", editor::Json::parse(R"({"clouds":true,"cloud_cover":1,"cloud_density":1,"cloud_height":1500,"cloud_shadow":0})"),
                 "editor", &err);
          if (!frames(4)) return 1;
          const double flat_shade = luma_at(spot_pt);
          const bool flat_flag = ed.run("render.info", editor::Json::object(), "editor", &err)["sky"].flag("cloud_shadow", true);
          ed.run("render.settings", editor::Json::parse(R"({"cloud_shadow":1})"), "editor", &err);
          if (!frames(4)) return 1;
          const double cloud_shade = luma_at(spot_pt);
          const bool shade_flag = ed.run("render.info", editor::Json::object(), "editor", &err)["sky"].flag("cloud_shadow", false);
          std::printf("구름 그림자: 바닥 밝기 %.1f → %.1f\n", flat_shade, cloud_shade);
          if (flat_flag || !shade_flag) fail("render.info가 구름 그림자를 모름");
          if (!(cloud_shade < flat_shade - 5)) fail("구름 그림자가 바닥을 어둡게 하지 않음");
          // 판 구름도 같은 그림자를 드리운다: 래스터(볼륨 끔), 레이트레이싱, 경로 추적(늘 판 구름)
          for (const char* how : {"raster", "raytracing", "path_tracing"}) {
            editor::Json plate = editor::Json::object();
            plate.set("mode", std::string(how));
            plate.set("cloud_volumetric", false);
            double shade_of[2]{};
            for (int on = 0; on < 2; ++on) {
              plate.set("cloud_shadow", double(on));
              ed.run("render.settings", plate, "editor", &err);
              if (!frames(12)) return 1;
              shade_of[on] = luma_at(spot_pt);
            }
            std::printf("판 구름 그림자 %s: 바닥 밝기 %.1f → %.1f\n", how, shade_of[0], shade_of[1]);
            if (!(shade_of[1] < shade_of[0] - 5)) fail("판 구름 그림자가 바닥을 어둡게 하지 않음");
          }
          ed.run("render.settings", editor::Json::parse(R"({"mode":"raster","cloud_volumetric":true})"), "editor", &err);
          ed.run("render.settings", editor::Json::parse(R"({"clouds":false})"), "editor", &err);
          if (!frames(3)) return 1;
          // 안개: 짙은 높이 안개를 깔면 바닥 밝기가 안개 빛으로 바뀌고 render.info가 안다
          if (!frames(3)) return 1;
          const double fog_before = luma_at(spot_pt);
          ed.run("render.settings", editor::Json::parse(R"({"fog":true,"fog_height_density":400,"fog_height":0,"fog_height_falloff":50})"),
                 "editor", &err);
          if (!frames(4)) return 1;
          const double fog_after = luma_at(spot_pt);
          const editor::Json fi = ed.run("render.info", editor::Json::object(), "editor", &err);
          read("안개", argc > 1 ? std::string(argv[1]) + ".fog.png" : "");
          std::printf("안개: 바닥 밝기 %.1f → %.1f, 안개 %s\n", fog_before, fog_after, fi["sky"].flag("fog", false) ? "켬" : "끔");
          if (!fi["sky"].flag("fog", false)) fail("render.info가 안개를 모름");
          if (!(std::abs(fog_after - fog_before) > 15)) fail("안개가 바닥을 가리지 않음");
          ed.run("render.settings", editor::Json::parse(R"({"fog":false})"), "editor", &err);
          ed.run("render.settings", editor::Json::parse(R"({"sky_mode":"simple","auto_exposure":true})"), "editor", &err);
        }
        ed.run("view.isolate", editor::Json::parse(R"({"on":false})"), "editor", &err);
        // 입자도 구름 그늘에서 어둡다 (따로 보기를 끈 뒤: 켜 두면 새 노드가 숨는다): 바닥을 가리는 짙은 연기 한 덩이 (밑은 멈춘 채 떠 있다)
        {
          const editor::Json puff = ed.run("scene.create", editor::Json::parse(
              R"({"name":"그늘 연기","shape":"particle_emitter","position":[2.6,0.6,-0.6],"select":false,"components":{"particle_emitter":{"rate":120,"lifetime":60,"speed":0,"gravity":0,"wind":0,"size_start":2,"size_end":2,"opacity_start":1,"opacity_end":1,"color_start":[0.6,0.6,0.6],"color_end":[0.6,0.6,0.6]}}})"),
              "editor", &err);
          ed.run("render.settings", editor::Json::parse(R"({"auto_exposure":false,"sky_mode":"physical","clouds":true,"cloud_cover":1,"cloud_density":1})"),
                 "editor", &err);
          double puff_of[2]{};
          for (int on = 0; on < 2; ++on) {
            ed.run("render.settings", editor::Json::parse(on ? R"({"cloud_shadow":1})" : R"({"cloud_shadow":0})"), "editor", &err);
            if (!frames(on ? 8 : 60)) return 1;
            puff_of[on] = luma_at(spot_pt);
            if (on) read("그늘 연기", argc > 1 ? std::string(argv[1]) + ".cloud_smoke.png" : "");
          }
          std::printf("입자 구름 그림자: 연기 밝기 %.1f → %.1f\n", puff_of[0], puff_of[1]);
          if (!(puff_of[1] < puff_of[0] - 4)) fail("구름 그림자가 입자를 어둡게 하지 않음");
          ed.run("scene.delete", editor::Json::parse("{\"ids\":[" + std::to_string(int(puff["id"].as_num())) + "]}"), "editor", &err);
          ed.run("render.settings", editor::Json::parse(R"({"clouds":false,"sky_mode":"simple","auto_exposure":true})"), "editor", &err);
          if (!frames(3)) return 1;
        }
        // 색 보정·비네트·후처리 구역 (C4b 221): 채도 0이면 하늘이 회색, 비네트는 가장자리만 어둡게,
        // 카메라를 둘러싼 후처리 구역이 장면 값을 덮고 render.info가 먹는 구역을 안다
        {
          ed.run("render.settings", editor::Json::parse(R"({"auto_exposure":false,"sky_mode":"physical","sun_elevation":53,"fog":false})"),
                 "editor", &err);
          const ui::ViewCamera saved_cam = vp.camera();
          vp.camera().target = {0, 5, 0};
          vp.camera().pitch = -10;
          vp.camera().distance = 5;
          auto px_rgb = [&](float ux, float uy) {
            const auto rect = view.ui().view();
            const int sx = int(rect.x + rect.w * ux), sy = int(rect.y + rect.h * uy);
            std::array<double, 3> acc{0, 0, 0};
            device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
              if (!ok) return;
              for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {
                  const size_t i = (size_t(sy + dy) * kW + size_t(sx + dx)) * 4;
                  for (size_t k = 0; k < 3; ++k) acc[k] += rgba[i + k] / 25.0;
                }
            });
            return acc;
          };
          auto lum = [](const std::array<double, 3>& col) { return (col[0] + col[1] + col[2]) / 3; };
          auto spread = [](const std::array<double, 3>& col) {
            return std::max({col[0], col[1], col[2]}) - std::min({col[0], col[1], col[2]});
          };
          if (!frames(4)) return 1;
          const auto sky0 = px_rgb(0.06f, 0.4f), mid0 = px_rgb(0.5f, 0.5f);
          ed.run("render.settings", editor::Json::parse(R"({"grade_saturation":0})"), "editor", &err);
          if (!frames(3)) return 1;
          const auto grey = px_rgb(0.06f, 0.4f);
          read("grade_grey", argc > 1 ? std::string(argv[1]) + ".grade_grey.png" : "");
          ed.run("render.settings", editor::Json::parse(R"({"grade_saturation":1,"vignette":1})"), "editor", &err);
          if (!frames(3)) return 1;
          const auto sky_v = px_rgb(0.06f, 0.4f), mid_v = px_rgb(0.5f, 0.5f);
          read("vignette", argc > 1 ? std::string(argv[1]) + ".vignette.png" : "");
          ed.run("render.settings", editor::Json::parse(R"({"vignette":0})"), "editor", &err);
          std::printf("색 보정: 하늘 (%.0f,%.0f,%.0f) → 채도 0 (%.0f,%.0f,%.0f); 비네트 가장자리 %.1f → %.1f, 가운데 %.1f → %.1f\n",
                      sky0[0], sky0[1], sky0[2], grey[0], grey[1], grey[2], lum(sky0), lum(sky_v), lum(mid0), lum(mid_v));
          if (!(spread(sky0) > 20 && spread(grey) < 6)) fail("채도 0인데 하늘이 회색이 아님");
          if (!(lum(sky_v) < lum(sky0) * 0.8)) fail("비네트가 가장자리를 어둡게 하지 않음");
          if (!(std::abs(lum(mid_v) - lum(mid0)) < std::max(4.0, lum(mid0) * 0.05))) fail("비네트가 가운데까지 어둡게 함");
          // 후처리 구역: 카메라 눈 자리에 채도 0 구역을 놓는다
          if (!frames(1)) return 1;
          const editor::Json here = ed.run("post.at", editor::Json::object(), "editor", &err);
          editor::Json pv = editor::Json::object();
          pv.set("shape", std::string("post_volume"));
          pv.set("position", here["point"]);
          const editor::Json made_pv = ed.run("scene.create", pv, "editor", &err);
          const double pv_id = made_pv["id"].is_num() ? made_pv["id"].as_num() : 0;
          editor::Json ps = editor::Json::object();
          editor::Json ids = editor::Json::array();
          ids.push(pv_id);
          ps.set("ids", ids);
          ps.set("component", std::string("post_volume"));
          ps.set("value", editor::Json::parse(R"({"size":[20,20,20],"set_saturation":true,"saturation":0})"));
          ed.run("scene.set", ps, "editor", &err);
          if (!frames(4)) return 1;
          const auto in_vol = px_rgb(0.06f, 0.4f);
          const editor::Json vi = ed.run("render.info", editor::Json::object(), "editor", &err);
          read("post_volume", argc > 1 ? std::string(argv[1]) + ".post_volume.png" : "");
          const editor::Json& act = vi["post"]["active"];
          std::printf("후처리 구역: 하늘 (%.0f,%.0f,%.0f), 먹는 구역 %d개, 채도 %.2f\n", in_vol[0], in_vol[1], in_vol[2],
                      act.is_arr() ? int(act.size()) : -1, vi["post"]["grade"].num("saturation", -1));
          if (!(act.is_arr() && act.size() == 1)) fail("render.info가 카메라를 둘러싼 후처리 구역을 모름");
          if (!(spread(in_vol) < 6)) fail("후처리 구역 안인데 채도 0이 먹지 않음");
          editor::Json del = editor::Json::object();
          del.set("ids", ids);
          ed.run("scene.delete", del, "editor", &err);
          // 프로브 GI (186): 해를 끄고(하늘 환경광만) 넓은 바닥 절반을 지붕으로 덮는다. 하늘 환경광만 쓰면
          // 지붕 밑과 트인 자리가 같은 밝기이고, 프로브 볼륨을 다 구우면 지붕 밑이 어두워진다.
          // 세기 0이면 환경광이 빠지고, 다시 굽기는 한 번 더 굽는다.
          {
            ed.run("render.settings", editor::Json::parse(R"({"sky_mode":"simple","sun_intensity":0})"), "editor", &err);
            auto make = [&](const char* json) {
              const editor::Json m = ed.run("scene.create", editor::Json::parse(json), "editor", &err);
              return m["id"].is_num() ? m["id"].as_num() : 0.0;
            };
            const double ground_id = make(R"({"name":"넓은 바닥","shape":"plane","position":[20,0,0],"select":false,
                                             "components":{"mesh":{"size":[12,1,12],"color":[0.5,0.5,0.5]}}})");
            const double roof_id = make(R"({"name":"지붕","shape":"box","position":[17,1.2,0],"select":false,
                                           "components":{"mesh":{"size":[6,0.2,12],"color":[0.5,0.5,0.5]}}})");
            editor::Json keep = editor::Json::array();
            keep.push(ground_id);
            keep.push(roof_id);
            editor::Json sel = editor::Json::object();
            sel.set("ids", keep);
            ed.run("selection.set", sel);
            ed.run("view.isolate", editor::Json::parse(R"({"on":true})"), "editor", &err);
            ed.run("selection.set", editor::Json::parse("{\"ids\":[]}"));
            vp.camera().target = {20, 0, 0};
            vp.camera().yaw = 0;
            vp.camera().pitch = 8;  // 양수는 내려다본다. 눈 높이 약 0.8 m (지붕 밑)
            vp.camera().distance = 6;
            auto luma_of = [&](DVec3 at) {
              float sx = 0, sy = 0;
              double sum = 0;
              int cnt = 0;
              if (!vp.camera().project(at, vp.view(), &sx, &sy)) return -1.0;
              device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
                if (!ok) return;
                for (int y = int(sy) - 2; y <= int(sy) + 2; ++y)
                  for (int x = int(sx) - 2; x <= int(sx) + 2; ++x) {
                    if (x < 0 || y < 0 || x >= int(kW) || y >= int(kH)) continue;
                    const size_t i = (size_t(y) * kW + size_t(x)) * 4;
                    sum += (double(rgba[i]) + double(rgba[i + 1]) + double(rgba[i + 2])) / 3;
                    ++cnt;
                  }
              });
              return cnt ? sum / cnt : -1.0;
            };
            const DVec3 roofed{17.5, 0, 0}, bare{22.5, 0, 0};
            if (!frames(4)) return 1;
            const double under0 = luma_of(roofed), open0 = luma_of(bare);
            // 비 가림: 눈을 덮으면 트인 바닥만 하얘지고 지붕 밑은 그대로다. 가림을 끄면 지붕 밑도 하얘진다
            ed.run("render.settings", editor::Json::parse(R"({"snow_cover":1})"), "editor", &err);
            if (!frames(4)) return 1;
            const double under_snow = luma_of(roofed), open_snow = luma_of(bare);
            const bool cover_flag = ed.run("render.info", editor::Json::object(), "editor", &err)["sky"].flag("rain_cover", false);
            read("비 가림", argc > 1 ? std::string(argv[1]) + ".rain_cover.png" : "");
            ed.run("render.settings", editor::Json::parse(R"({"rain_cover":false})"), "editor", &err);
            if (!frames(4)) return 1;
            const double under_all = luma_of(roofed);
            ed.run("render.settings", editor::Json::parse(R"({"rain_cover":true,"snow_cover":0})"), "editor", &err);
            if (!frames(4)) return 1;
            std::printf("비 가림: 눈 덮임에 지붕 밑 %.1f → %.1f (가림 끄면 %.1f), 트인 곳 %.1f → %.1f\n", under0, under_snow, under_all,
                        open0, open_snow);
            if (!cover_flag) fail("render.info가 비 가림을 모름");
            if (!(open_snow > open0 + 8)) fail("트인 바닥에 눈이 쌓이지 않음");
            if (!(std::abs(under_snow - under0) < 4)) fail("지붕 밑에 눈이 쌓임");
            if (!(under_all > under0 + 8)) fail("가림을 꺼도 지붕 밑이 그대로임");
            // 픽셀 GI (C6b): 프로브 없이도 화소마다 광선이 지붕 밑의 하늘을 가린다
            ed.run("render.settings", editor::Json::parse(R"({"mode":"raytracing","rt_ao":false})"), "editor", &err);
            if (!frames(8)) return 1;
            const double under_px = luma_of(roofed), open_px = luma_of(bare);
            read("pixel gi", argc > 1 ? std::string(argv[1]) + ".pixel_gi.png" : "");
            ed.run("render.settings", editor::Json::parse(R"({"mode":"raster"})"), "editor", &err);
            if (!frames(2)) return 1;
            std::printf("픽셀 GI: 지붕 밑 %.1f·트인 곳 %.1f (환경광만 %.1f·%.1f)\n", under_px, open_px, under0, open0);
            if (!(under_px < open_px * 0.75)) fail("픽셀 GI가 지붕 밑을 어둡게 하지 않음");
            if (!(open_px > open0 * 0.6)) fail("픽셀 GI가 트인 바닥까지 어둡게 함");
            const double pr_id = make(R"({"shape":"probe_volume","position":[20,0.55,0],"select":false})");
            editor::Json pids = editor::Json::array();
            pids.push(pr_id);
            auto set_probe = [&](const char* value) {
              editor::Json pset = editor::Json::object();
              pset.set("ids", pids);
              pset.set("component", std::string("probe_volume"));
              pset.set("value", editor::Json::parse(value));
              ed.run("scene.set", pset, "editor", &err);
            };
            set_probe(R"({"size":[8,0.8,8],"counts":[6,2,6],"per_frame":8})");
            editor::Json pi;
            for (int i = 0; i < 40; ++i) {
              if (!frames(1)) return 1;
              pi = ed.run("probe.info", editor::Json::object(), "editor", &err);
              if (pi.flag("ready", false)) break;
            }
            if (!frames(2)) return 1;
            const double under1 = luma_of(roofed), open1 = luma_of(bare);
            const editor::Json ri = ed.run("render.info", editor::Json::object(), "editor", &err);
            read("probes", argc > 1 ? std::string(argv[1]) + ".probes.png" : "");
            set_probe(R"({"intensity":0})");
            editor::Json pi0;
            for (int i = 0; i < 40; ++i) {
              if (!frames(1)) return 1;
              pi0 = ed.run("probe.info", editor::Json::object(), "editor", &err);
              if (pi0.flag("ready", false)) break;
            }
            if (!frames(2)) return 1;
            const double open_dark = luma_of(bare);
            const double bakes1 = pi0.num("bakes", 0);
            ed.run("probe.bake", editor::Json::object(), "editor", &err);
            editor::Json pi2;
            for (int i = 0; i < 40; ++i) {
              if (!frames(1)) return 1;
              pi2 = ed.run("probe.info", editor::Json::object(), "editor", &err);
              if (pi2.num("bakes", 0) > bakes1 && pi2.flag("ready", false)) break;
            }
            std::printf("프로브 GI: 환경광만 지붕 밑 %.1f·트인 곳 %.1f → 프로브 지붕 밑 %.1f·트인 곳 %.1f, 세기 0 트인 곳 %.1f, "
                        "프로브 %d/%d, 굽기 %d → %d (%.1f ms)\n",
                        under0, open0, under1, open1, open_dark, int(pi.num("baked", -1)), int(pi.num("total", -1)),
                        int(bakes1), int(pi2.num("bakes", -1)), pi.num("bake_ms", -1));
            if (!pi.flag("ready", false)) fail("프로브를 다 굽지 않음");
            if (int(pi.num("total", 0)) != 72) fail("프로브 수가 볼륨 칸 수(6x2x6)와 다름");
            if (!ri["probes"]["active"].is_obj()) fail("render.info가 프로브 볼륨을 모름");
            if (!(std::abs(under0 - open0) < std::max(3.0, open0 * 0.08))) fail("환경광만 쓸 때 지붕 밑과 트인 곳이 다름");
            if (!(under1 < open1 * 0.75)) fail("프로브 GI가 지붕 밑을 트인 곳보다 어둡게 하지 않음");
            if (!(open_dark < open1 * 0.5)) fail("프로브 세기 0인데 환경광이 남음");
            if (!(pi2.num("bakes", 0) > bakes1)) fail("다시 굽기가 굽지 않음");
            // 레이트레이싱 GI (C6): 프로브를 광선으로 구워도 지붕 밑이 어두워진다 (튕김 셋까지 이어 굽는다)
            set_probe(R"({"intensity":1})");
            ed.run("render.settings", editor::Json::parse(R"({"mode":"raytracing","rt_ao":false})"), "editor", &err);
            editor::Json pi3;
            for (int i = 0; i < 60; ++i) {
              if (!frames(1)) return 1;
              pi3 = ed.run("probe.info", editor::Json::object(), "editor", &err);
              if (pi3.flag("rays", false) && pi3.num("bakes", 0) >= pi2.num("bakes", 0) + 3 && pi3.flag("ready", false)) break;
            }
            if (!frames(2)) return 1;
            const double under_rt = luma_of(roofed), open_rt = luma_of(bare);
            read("probes rt", argc > 1 ? std::string(argv[1]) + ".probes_rt.png" : "");
            ed.run("render.settings", editor::Json::parse(R"({"mode":"raster"})"), "editor", &err);
            std::printf("프로브 GI 광선 굽기: 지붕 밑 %.1f·트인 곳 %.1f, 굽기 %d (%.1f ms)\n", under_rt, open_rt,
                        int(pi3.num("bakes", -1)), pi3.num("bake_ms", -1));
            if (!pi3.flag("rays", false)) fail("레이트레이싱을 켜도 프로브를 광선으로 굽지 않음");
            if (!(pi3.num("bakes", 0) >= pi2.num("bakes", 0) + 3)) fail("광선 프로브 굽기가 튕김 셋까지 이어 굽지 않음");
            if (!(under_rt < open_rt * 0.75)) fail("광선 프로브 GI가 지붕 밑을 어둡게 하지 않음");
            editor::Json gone = editor::Json::object();
            editor::Json gids = editor::Json::array();
            gids.push(pr_id);
            gids.push(roof_id);
            gids.push(ground_id);
            gone.set("ids", gids);
            ed.run("scene.delete", gone, "editor", &err);
            ed.run("view.isolate", editor::Json::parse(R"({"on":false})"), "editor", &err);
            ed.run("render.settings", editor::Json::parse(R"({"sun_intensity":1})"), "editor", &err);
          }
          vp.camera() = saved_cam;
          ed.run("render.settings", editor::Json::parse(R"({"sky_mode":"simple","auto_exposure":true})"), "editor", &err);
        }
      }
      // LOD 보기 (427·428): 상자에 거리 0부터 쓰는 LOD 단계를 주면 단계 1(노랑)로 그린다
      {
        ed.run("mesh.lod.generate", editor::Json::parse(R"({"ids":[1],"levels":[{"ratio":0.5,"distance":0}]})"), "editor", &err);
        ed.run("selection.set", editor::Json::parse("{\"ids\":[1]}"));
        ed.run("view.frame", editor::Json::parse("{}"));
        ed.run("selection.set", editor::Json::parse("{\"ids\":[]}"));
        ed.run("settings.set", editor::Json::parse(R"({"view_mode":"lod"})"), "editor", &err);
        if (!frames(4)) return 1;
        const auto& ld = view.nodes().lod_draws();
        float sx = 0, sy = 0;
        int yellow = 0;
        if (view.ui().project && view.ui().project(1, &sx, &sy))
          device->read_texture(targets.color, [&](bool ok, std::span<const uint8_t> rgba) {
            if (!ok) return;
            for (int y = int(sy) - 3; y <= int(sy) + 3; ++y)
              for (int x = int(sx) - 3; x <= int(sx) + 3; ++x) {
                if (x < 0 || y < 0 || x >= int(kW) || y >= int(kH)) continue;
                const size_t i = (size_t(y) * kW + size_t(x)) * 4;
                yellow += rgba[i] > 150 && rgba[i + 1] > 130 && rgba[i + 2] + 50 < rgba[i] ? 1 : 0;  // 톤매핑 뒤 노랑
              }
          });
        std::printf("LOD 보기: 단계 0 %zu개, 단계 1 %zu개, 상자 자리 노랑 %d/49\n", ld[0], ld[1], yellow);
        if (ld[1] < 1) fail("LOD 단계 1로 그리지 않음");
        if (yellow < 30) fail("LOD 보기에서 상자가 단계 색(노랑)이 아님");
        ed.run("settings.set", editor::Json::parse(R"({"view_mode":"lit"})"), "editor", &err);
      }
      // 셰이더 고쳐 보기: 돌고 있는 재질 셰이더를 고치면 상자가 새 색으로 바뀌고, 틀리게 고치면 앞의 판으로 계속 그린다.
      // 레이트레이싱에서 봐야 하드웨어 광선 판도 다시 만든 것을 쓰는지 안다.
      if (!ed.shaders().compiler().empty()) {
        const std::string mode = ed.run("render.settings", editor::Json::object())["settings"].str("mode");
        ed.run("render.settings", editor::Json::parse(R"({"mode":"raytracing","rt_hardware":true})"), "editor", &err);
        auto write = [&](std::string src) {
          editor::Json a = editor::Json::object();
          a.set("name", "material");
          a.set("source", src);
          return ed.run("shader.write", a, "editor", &err).flag("compiled", false);
        };
        const std::string src = ed.shaders().source("material");
        std::string edited = src;
        const std::string from = "return vec4<f32>(color, dist);";
        const size_t at = edited.rfind(from);
        if (at == std::string::npos) {
          fail("셰이더 고쳐 보기: 고칠 줄이 없음");
        } else {
          edited.replace(at, from.size(), "return vec4<f32>(vec3<f32>(4.0, 0.0, 0.0), dist);");
          if (!frames(4)) return 1;
          const Counts before = read("셰이더 고치기 전", "");
          if (!write(edited)) fail("고친 셰이더를 컴파일하지 못함");
          if (!frames(8)) return 1;
          const Counts after = read("셰이더 고친 뒤", "");
          if (after.red < 60 || after.red < before.red + 20) fail("고친 셰이더로 그리지 않음");
          if (device->ray_query() && !view.frame_info().rt_hardware) fail("고친 셰이더가 하드웨어 광선을 쓰지 않음");
          if (write(edited + "\nfn broken( {")) fail("틀린 셰이더가 통과함");
          if (!frames(4)) return 1;
          if (read("셰이더 틀리게 고침", "").red < 60) fail("틀린 셰이더 뒤에 앞의 판으로 그리지 않음");
          ed.run("shader.revert", editor::Json::parse(R"({"name":"material"})"), "editor", &err);
          if (!frames(8)) return 1;
          const Counts back = read("셰이더 되돌림", "");
          if (back.red > 40 || back.blue < 15) fail("셰이더를 되돌려도 고친 판으로 그림");
        }
        editor::Json restore = editor::Json::object();
        restore.set("mode", mode);
        ed.run("render.settings", restore, "editor", &err);
      }
      // 컬링 (429): 상자 1과 카메라 사이에 큰 상자를 두면 상자 1이 가려서 빠지고, 컬링을 끄면 다시 그린다
      {
        ed.run("selection.set", editor::Json::parse("{\"ids\":[1]}"));
        ed.run("view.frame", editor::Json::parse("{}"));
        ed.run("selection.set", editor::Json::parse("{\"ids\":[]}"));
        ui::Viewport& cv = view.viewport();
        const DVec3 eye = cv.camera().eye(), f = cv.camera().forward();
        const double dist = cv.camera().distance, side = std::max(1.2, dist * 0.6);
        editor::Json wall = editor::Json::parse(R"({"name":"가리개","shape":"box","select":false})");
        editor::Json comps = editor::Json::object(), mesh = editor::Json::object(), size = editor::Json::array(),
                     pos = editor::Json::array();
        for (int i = 0; i < 3; ++i) size.push(side);
        mesh.set("size", size);
        comps.set("mesh", mesh);
        wall.set("components", comps);
        const DVec3 at = eye + f * (dist * 0.5);
        pos.push(at.x);
        pos.push(at.y);
        pos.push(at.z);
        wall.set("position", pos);
        const editor::Json made_wall = ed.run("scene.create", wall, "editor", &err);
        ed.run("view.cull", editor::Json::parse(R"({"enabled":true,"occlusion":true,"show":false})"), "editor", &err);
        if (!frames(3)) return 1;
        const editor::Json on = ed.run("view.cull", editor::Json::object(), "editor", &err);
        const uint64_t drawn_on = ed.view().visible_nodes;
        ed.run("view.cull", editor::Json::parse(R"({"show":true})"), "editor", &err);
        if (!frames(2)) return 1;
        const uint64_t drawn_show = ed.view().visible_nodes;
        ed.run("view.cull", editor::Json::parse(R"({"enabled":false,"show":false})"), "editor", &err);
        if (!frames(2)) return 1;
        const editor::Json off = ed.run("view.cull", editor::Json::object(), "editor", &err);
        const uint64_t drawn_off = ed.view().visible_nodes;
        std::printf("컬링: 시험 %d, 가려짐 %d, 가리개 %d, 그린 노드 %llu (보기 %llu, 끄면 %llu)\n", int(on.num("tested", -1)),
                    int(on.num("occluded", -1)), int(on.num("occluders", -1)), (unsigned long long)drawn_on,
                    (unsigned long long)drawn_show, (unsigned long long)drawn_off);
        if (on.num("occluders", 0) < 1) fail("큰 상자가 가리개가 되지 않음");
        if (on.num("occluded", 0) < 1) fail("가린 상자를 빼지 않음");
        if (!(drawn_on < drawn_off)) fail("컬링을 켜도 그린 노드 수가 같음");
        if (!(drawn_show > drawn_on)) fail("컬링 보기에서 뺀 것을 색으로 그리지 않음");
        if (off.num("tested", -1) != 0) fail("컬링을 꺼도 시험함");
        ed.run("view.cull", editor::Json::parse(R"({"enabled":true})"), "editor", &err);
        if (made_wall["id"].is_num()) {
          editor::Json ids = editor::Json::array();
          ids.push(made_wall["id"]);
          editor::Json del = editor::Json::object();
          del.set("ids", ids);
          ed.run("scene.delete", del, "editor", &err);
        }
      }
    } else {
      // 예전 모습은 재질 값만 쓴다: 흰 바탕색이라 빨강·파랑이 보이지 않아야 한다
      const Counts c = read("예전 모습", argc > 1 ? argv[1] : "");
      if (c.red > 5 || c.blue > 50) fail("예전 모습에 그림이 보임");
    }
  }
  device.reset();
  std::error_code ec;
  fs::remove_all(dir, ec);
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("재질 그림 통과\n");
  return code;
}
