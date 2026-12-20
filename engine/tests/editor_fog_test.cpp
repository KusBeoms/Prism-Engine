// 자연현상 4단계: 볼륨 안개 설정. 품질 단계가 걸음 수를 막고(low는 닫힌 식 안개),
// render.settings로 바꾸고 끝값을 막고 되돌리는지. 그리기 자체(그림자 지도를 읽는 걷기, 광원 빛, 덩어리 잡음)는
// gpu.editor.vulkan이 검증 오류 없이 볼륨 안개를 그렸는지 본다.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace gfx = prism::gfx;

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

TEST_CASE("볼륨 안개: 품질 단계가 걸음 수를 막는다") {
  gfx::RenderSettings s;
  s.fog = true;
  s.fog_steps = 64;
  CHECK(gfx::effective(s, gfx::quality_profile("high")).fog_steps == 48);
  CHECK(gfx::effective(s, gfx::quality_profile("medium")).fog_steps == 24);
  CHECK(gfx::effective(s, gfx::quality_profile("web")).fog_steps == 12);
  CHECK(gfx::effective(s, gfx::quality_profile("high")).fog_volumetric);
  const gfx::RenderSettings low = gfx::effective(s, gfx::quality_profile("low"));
  CHECK(!low.fog_volumetric);  // 닫힌 식 안개
}

TEST_CASE("볼륨 안개: render.settings로 바꾸고 끝값을 막고 되돌린다") {
  Fx f;
  f.run("render.settings", R"({"fog":true,"fog_steps":32,"fog_vol_distance":250,"fog_noise":0.6,"fog_noise_size":20,
                               "fog_lights":false,"fog_light_scatter":5})");
  CHECK(f.last_error.empty());
  const gfx::RenderSettings& s = f.ed.render_settings();
  CHECK(s.fog_steps == 32);
  CHECK(std::abs(s.fog_vol_distance - 250) < 1e-9);
  CHECK(std::abs(s.fog_noise - 0.6) < 1e-9);
  CHECK(std::abs(s.fog_noise_size - 20) < 1e-9);
  CHECK(!s.fog_lights);
  CHECK(std::abs(s.fog_light_scatter - 5) < 1e-9);
  f.run("render.settings", R"({"fog_steps":100})");
  CHECK(!f.last_error.empty());  // 스키마가 64를 넘지 못하게 막는다
  f.run("render.settings", R"({"fog_volumetric":false})");
  CHECK(!f.ed.render_settings().fog_volumetric);
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(f.ed.render_settings().fog_steps == 24);
  CHECK(f.ed.render_settings().fog_lights);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["fog_volumetric"].as_bool());
  CHECK(info["sky"]["fog_volumetric"].is_bool());
}
