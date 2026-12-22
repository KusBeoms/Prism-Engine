// 자연현상 7단계: 물. 파도 식이 결정적이고 CPU 수면 높이가 GPU 수면(정점을 옮긴 자리)과 1 cm 안으로 맞는지,
// 바람은 파도 높이만 바꾸는지, water.* 명령과 water 컴포넌트, render.settings 물 칸.
// 그리기 자체(수면·굴절·물 밑·물빛 무늬)는 gpu.editor.vulkan이 검증 오류 없이 물을 그렸는지 본다.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/water.hpp"
#include "prism/gfx/water.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace gfx = prism::gfx;
namespace editor = prism::editor;

namespace {

struct Fx {
  Kernel kernel;
  Editor ed{kernel};
  std::string last_error;
  Fx() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
  }
  Json run(const std::string& name, const std::string& args = "{}") {
    std::string error;
    Json r = ed.run(name, Json::parse(args), "editor", &error);
    last_error = error;
    return r;
  }
};

}  // namespace

TEST_CASE("물: 미리 설정 넷과 바람이 정하는 파고") {
  CHECK(gfx::water_preset_names().size() == 4);
  gfx::WaterParams ocean, lake;
  CHECK(gfx::water_preset("ocean", ocean));
  CHECK(gfx::water_preset("lake", lake));
  CHECK(!gfx::water_preset("pond", lake));
  CHECK(ocean.kind == gfx::WaterKind::Ocean);
  const gfx::WaterWaves calm = gfx::water_waves(ocean, 3, 45), storm = gfx::water_waves(ocean, 15, 45);
  CHECK(storm.significant_height > calm.significant_height * 4);
  CHECK(std::abs(storm.significant_height - 0.21 * 225 / gfx::kWaterGravity) < 0.05);  // 바다는 PM 어림 그대로
  // 바람은 높이만 바꾼다: 파장·방향·처음 위상은 같다 (바람이 바뀌어도 수면이 튀지 않는다)
  for (int i = 0; i < gfx::kWaterWaves; ++i) {
    CHECK(calm.w[size_t(i)].k == storm.w[size_t(i)].k);
    CHECK(calm.w[size_t(i)].phase0 == storm.w[size_t(i)].phase0);
  }
  CHECK(gfx::water_waves(lake, 15, 45).significant_height < 0.4);  // 호수는 짧은 파도만
  // 같은 값이면 늘 같다
  const gfx::WaterWaves again = gfx::water_waves(ocean, 15, 45);
  CHECK(gfx::water_height(again, 12.5, -40, 33.3) == gfx::water_height(storm, 12.5, -40, 33.3));
}

TEST_CASE("물: CPU 수면 높이가 옮긴 정점 자리와 1 cm 안으로 맞는다") {
  gfx::WaterParams ocean;
  gfx::water_preset("ocean", ocean);
  ocean.choppiness = 1;
  const gfx::WaterWaves waves = gfx::water_waves(ocean, 18, 120, 7);
  double worst = 0;
  for (int i = 0; i < 200; ++i) {
    // GPU가 격자 점 (x0, z0)를 옮긴 자리
    const double x0 = -300 + i * 3.7, z0 = 150 - i * 1.9, t = 10 + i * 0.37;
    const auto d = gfx::water_displacement(waves, x0, z0, t);
    const double h = gfx::water_height(waves, x0 + d[0], z0 + d[2], t);
    worst = std::max(worst, std::abs(h - d[1]));
  }
  CHECK(worst < 0.01);
  // 셰이더 위상: k·(D·(p − o)) + water_phase(o)가 k·(D·p) − ωt + φ와 같다 (2π로 접어서)
  const gfx::WaterWave& w = waves.w[3];
  const double ox = 51234.5, oz = -8765.25, px = ox + 13.0, pz = oz - 7.0, t = 1234.5;
  const double a = w.k * (w.dir_x * (px - ox) + w.dir_z * (pz - oz)) + gfx::water_phase(w, ox, oz, t);
  const double b = w.k * (w.dir_x * px + w.dir_z * pz) - w.omega * t + w.phase0;
  CHECK(std::abs(std::sin(a) - std::sin(b)) < 1e-6);
}

TEST_CASE("물: 만들기·미리 설정·되돌리기와 수면 높이") {
  Fx f;
  const Json made = f.run("scene.create", R"({"name":"호수","shape":"water","position":[10,1,10]})");
  CHECK(f.last_error.empty());
  const int id = int(made["id"].as_num());
  const Json node = f.run("scene.node", "{\"id\":" + std::to_string(id) + "}");
  CHECK(node["components"]["water"]["kind"].as_str() == "lake");
  CHECK(node["components"]["transform"]["scale"][0].as_num() == 20);
  f.run("water.preset", "{\"name\":\"river\",\"ids\":[" + std::to_string(id) + "]}");
  CHECK(f.last_error.empty());
  Json info = f.run("water.info");
  CHECK(info["count"].as_num() == 1);
  CHECK(info["bodies"][0]["kind"].as_str() == "river");
  CHECK(info["bodies"][0]["flow_speed"].as_num() == 1.5);
  f.run("edit.undo");
  CHECK(f.run("water.info")["bodies"][0]["kind"].as_str() == "lake");
  const Json presets = f.run("water.presets");
  CHECK(presets["presets"].size() == 4);
  for (const Json& p : presets["presets"].arr()) CHECK(!p.str("title").empty());  // 단추 이름
  // 판 안이면 수면 높이, 밖이면 없음
  Json h = f.run("water.height", R"({"x":12,"z":8})");
  CHECK(h["found"].as_bool());
  CHECK(std::abs(h["level"].as_num() - 1) < 1e-9);
  CHECK(std::abs(h["height"].as_num() - 1) < 0.3);
  CHECK(!f.run("water.height", R"({"x":40,"z":8})")["found"].as_bool());
  // 바다는 어디서나, 둘이 덮으면 높은 쪽
  f.run("scene.create", R"({"name":"바다","shape":"water","components":{"transform":{"position":[0,-2,0]},"water":{"kind":"ocean"}}})");
  CHECK(f.run("water.height", R"({"x":4000,"z":-900})")["found"].as_bool());
  CHECK(f.run("water.height", R"({"x":12,"z":8})")["id"].as_num() == id);
  // 같은 시각이면 같은 값
  CHECK(f.run("water.height", R"({"x":4000,"z":-900,"time":12})")["height"].as_num() ==
        f.run("water.height", R"({"x":4000,"z":-900,"time":12})")["height"].as_num());
  // 스키마가 모르는 종류와 끝값을 막는다
  f.run("scene.create", R"({"name":"웅덩이","shape":"water","components":{"water":{"kind":"pond"}}})");
  CHECK(!f.last_error.empty());
  f.run("scene.create", R"({"name":"맑음","shape":"water","components":{"water":{"clarity":100}}})");
  CHECK(!f.last_error.empty());
}

TEST_CASE("물: 바다는 하나만 그리고, 숨긴 물은 뺀다") {
  Fx f;
  f.run("scene.create", R"({"name":"바다1","shape":"water","components":{"water":{"kind":"ocean"}}})");
  f.run("scene.create", R"({"name":"바다2","shape":"water","components":{"water":{"kind":"ocean"}}})");
  f.run("scene.create", R"({"name":"꺼진 호수","shape":"water","components":{"water":{"enabled":false}}})");
  CHECK(editor::water_bodies(f.ed.scene()).size() == 1);
}

TEST_CASE("물: render.settings 물 칸을 바꾸고 되돌린다") {
  Fx f;
  f.run("render.settings", R"({"water":false,"water_caustics":false,"underwater":false})");
  CHECK(f.last_error.empty());
  CHECK(!f.ed.render_settings().water);
  CHECK(!f.ed.render_settings().water_caustics);
  CHECK(!f.ed.render_settings().underwater);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().water);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["water"].as_bool());
}
