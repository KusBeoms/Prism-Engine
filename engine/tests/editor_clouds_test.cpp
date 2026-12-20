// 자연현상 3단계: 볼륨 구름 설정. 품질 단계가 걸음 수를 막고, 날씨가 구름 종류·높이·두께를 정하고,
// 날씨 안개가 위를 볼 때 구름을 가리지 않게 높이 안개로 들어가는지, render.settings로 바꾸고 되돌리는지.
// 그리기 자체(잡음 부피·진행·합치기)는 gpu.editor.vulkan이 검증 오류 없이 도는지 본다.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/gfx/environment.hpp"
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

TEST_CASE("볼륨 구름: 품질 단계가 걸음 수를 막는다") {
  gfx::RenderSettings s;
  s.clouds = true;
  s.cloud_steps = 128;
  CHECK(gfx::effective(s, gfx::quality_profile("high")).cloud_steps == 96);
  CHECK(gfx::effective(s, gfx::quality_profile("high")).cloud_volumetric);
  CHECK(gfx::effective(s, gfx::quality_profile("medium")).cloud_steps == 48);
  CHECK(gfx::effective(s, gfx::quality_profile("web")).cloud_steps == 32);
  const gfx::RenderSettings low = gfx::effective(s, gfx::quality_profile("low"));
  CHECK(!low.cloud_volumetric);  // 판 구름
  CHECK(low.clouds);
}

TEST_CASE("볼륨 구름: 날씨가 구름 종류·높이·두께를 정하고 안개는 땅 가까이에") {
  gfx::EnvironmentSettings env;
  env.weather = true;
  gfx::WeatherState storm;
  gfx::weather_preset("thunderstorm", storm);
  const gfx::RenderSettings r = gfx::apply_environment({}, env, env.time, storm);
  CHECK(r.clouds);
  CHECK(r.cloud_type == 3);  // 적란운
  CHECK(r.cloud_thickness > 5000);
  CHECK(r.fog);
  gfx::WeatherState overcast;
  gfx::weather_preset("overcast", overcast);
  const gfx::RenderSettings o = gfx::apply_environment({}, env, env.time, overcast);
  CHECK(o.cloud_type == 1);  // 층적운
  CHECK(o.cloud_height < 1500);
  // 바로 위로 보는 광학 깊이 (높이 안개 적분 + 구름 밑까지 거리 안개)가 작아야 구름이 보인다
  const double up = o.fog_height_density / 1000 * o.fog_height_falloff + o.fog_distance_density / 1000 * o.cloud_height;
  CHECK(up < 1.0);
  gfx::WeatherState cirrus;
  gfx::weather_preset("sandstorm", cirrus);
  const gfx::RenderSettings c = gfx::apply_environment({}, env, env.time, cirrus);
  CHECK(c.cloud_type == 5);
  CHECK(c.cloud_height > 6000);
}

TEST_CASE("볼륨 구름: render.settings로 바꾸고 되돌린다") {
  Fx f;
  Json r = f.run("render.settings", R"({"clouds":true,"cloud_type":"cumulonimbus","cloud_thickness":6000,"cloud_steps":80,"cloud_detail":0.5})");
  CHECK(f.last_error.empty());
  CHECK(f.ed.render_settings().cloud_type == 3);
  CHECK(f.ed.render_settings().cloud_thickness == 6000);
  CHECK(f.ed.render_settings().cloud_steps == 80);
  CHECK(f.ed.render_settings().cloud_volumetric);
  f.run("render.settings", R"({"cloud_type":"nimbus"})");
  CHECK(!f.last_error.empty());
  f.run("render.settings", R"({"cloud_volumetric":false})");
  CHECK(!f.ed.render_settings().cloud_volumetric);
  f.run("edit.undo");
  f.run("edit.undo");
  CHECK(f.ed.render_settings().cloud_type == 0);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["cloud_type"].as_str() == "cumulus");
  CHECK(info["sky"]["clouds_volumetric"].is_bool());
}
