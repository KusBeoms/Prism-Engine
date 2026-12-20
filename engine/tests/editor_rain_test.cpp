// 자연현상 5단계: 비·젖음·번개. 날씨가 젖음·웅덩이·내리는 것을 그리기 설정에 덮는지(손 값보다 큰 쪽),
// 번개가 결정적이고 1분 번개 수를 따르는지, render.settings로 바꾸고 되돌리는지.
// 그리기 자체(빗줄기, 젖은 면, 웅덩이 물결, 번쩍이는 구름)는 gpu.editor.vulkan이 검증 오류 없이 비를 그렸는지 본다.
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

TEST_CASE("비: 날씨가 젖음·웅덩이·내리는 것을 덮는다 (손 값보다 큰 쪽)") {
  gfx::EnvironmentSettings env;
  env.weather = true;
  gfx::WeatherState w;
  gfx::weather_preset("rain", w);
  w.wetness = 0.8;
  w.puddles = 0.4;
  gfx::RenderSettings look;
  look.puddles = 0.6;  // 손 값이 더 크다
  const gfx::RenderSettings r = gfx::apply_environment(look, env, env.time, w);
  CHECK(std::abs(r.surface_wetness - 0.8) < 1e-9);
  CHECK(std::abs(r.puddles - 0.6) < 1e-9);
  CHECK(r.rain > 0.3);
  CHECK(r.precip_kind == 0);
  gfx::WeatherState s;
  gfx::weather_preset("snow", s);
  const gfx::RenderSettings rs = gfx::apply_environment({}, env, env.time, s);
  CHECK(rs.precip_kind == 2);
  env.weather = false;
  CHECK(gfx::apply_environment({}, env, env.time, w).rain == 0);
}

TEST_CASE("번개: 결정적이고 1분 번개 수를 따른다") {
  CHECK(gfx::lightning_flash(10.0, 0.0).intensity == 0);
  int flashes = 0;
  double last = -1, peak = 0;
  for (int i = 0; i < 60000; ++i) {  // 10분을 0.01초씩. 번개 하나는 깜박임 셋이라 시작 시각으로 센다
    const gfx::LightningFlash f = gfx::lightning_flash(i * 0.01, 6.0, 3);
    peak = std::max(peak, f.intensity);
    if (f.intensity > 0.2 && f.started != last) {
      ++flashes;
      last = f.started;
    }
  }
  CHECK(peak <= 1.0);
  CHECK(peak > 0.9);
  CHECK(flashes >= 40);  // 1분에 6번 × 10분 = 60 언저리
  CHECK(flashes <= 80);
  const gfx::LightningFlash a = gfx::lightning_flash(123.45, 6.0, 3), b = gfx::lightning_flash(123.45, 6.0, 3);
  CHECK(a.intensity == b.intensity);
  CHECK(a.azimuth == b.azimuth);
}

TEST_CASE("비: 날씨가 바탕 소리에 비·바람·천둥·젖음을 넣는다 (소리 고리)") {
  Fx f;
  CHECK(!f.ed.weather_sound_active());
  f.run("weather.set", R"({"enabled":true})");
  f.run("weather.preset", R"({"name":"thunderstorm","seconds":0})");
  CHECK(f.last_error.empty());
  f.ed.environment_tick(0.1);
  CHECK(f.ed.weather_sound_active());
  const Json info = f.run("audio.ambience.info");
  CHECK(info["source"].as_str() == "weather");
  f.run("weather.set", R"({"enabled":false})");
  f.ed.environment_tick(0.1);
  CHECK(!f.ed.weather_sound_active());
}

TEST_CASE("비: render.settings로 바꾸고 끝값을 막고 되돌린다") {
  Fx f;
  f.run("render.settings", R"({"surface_wetness":0.7,"puddles":0.3,"puddle_size":5,"rain":0.6,"precip_kind":"snow","rain_streaks":false})");
  CHECK(f.last_error.empty());
  const gfx::RenderSettings& s = f.ed.render_settings();
  CHECK(std::abs(s.surface_wetness - 0.7) < 1e-9);
  CHECK(std::abs(s.puddles - 0.3) < 1e-9);
  CHECK(std::abs(s.puddle_size - 5) < 1e-9);
  CHECK(std::abs(s.rain - 0.6) < 1e-9);
  CHECK(s.precip_kind == 2);
  CHECK(!s.rain_streaks);
  f.run("render.settings", R"({"precip_kind":"hail"})");
  CHECK(!f.last_error.empty());
  f.run("edit.undo");
  CHECK(f.ed.render_settings().rain == 0);
  CHECK(f.ed.render_settings().rain_streaks);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["precip_kind"].as_str() == "rain");
  CHECK(info["sky"]["precip_drops"].is_num());
  CHECK(info["sky"]["lightning"].is_num());
}
