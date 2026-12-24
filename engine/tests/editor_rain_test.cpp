// 자연현상 5단계: 비·젖음·번개. 날씨가 젖음·웅덩이·내리는 것을 그리기 설정에 덮는지(손 값보다 큰 쪽),
// 번개가 결정적이고 1분 번개 수를 따르는지, render.settings로 바꾸고 되돌리는지.
// 그리기 자체(빗줄기, 젖은 면, 웅덩이 물결, 번쩍이는 구름)는 gpu.editor.vulkan이 검증 오류 없이 비를 그렸는지 본다.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/gfx/rain_cover.hpp"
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
  CHECK(gfx::snow_share(r) == 0);
  gfx::WeatherState s;
  gfx::weather_preset("snow", s);
  const gfx::RenderSettings rs = gfx::apply_environment({}, env, env.time, s);
  CHECK(gfx::snow_share(rs) == 1);
  env.weather = false;
  CHECK(gfx::apply_environment({}, env, env.time, w).rain == 0);
}

TEST_CASE("강수: 비를 켜 두고 기온만 내리면 눈, 올리면 비 (날씨, 방울·소리·쌓임·무지개가 함께)") {
  Fx f;
  f.run("weather.preset", R"({"name":"rain","seconds":0})");
  CHECK(f.run("weather.get").str("falling") == "rain");
  f.run("weather.set", R"({"temperature":-5})");
  CHECK(f.last_error.empty());
  CHECK(f.run("weather.get").str("falling") == "snow");
  CHECK(gfx::snow_share(f.ed.look_settings()) == 1);
  f.ed.environment_tick(0.1);
  CHECK(f.run("audio.ambience.info")["source"].as_str() == "weather");
  gfx::WeatherSim sim;
  sim.current = f.ed.weather_at({});
  sim.step(1, 0.5);
  CHECK(sim.current.snow_cover > 0.2);
  CHECK(sim.current.puddles == 0);
  f.run("weather.set", R"({"temperature":0.5})");
  CHECK(f.run("weather.get").str("falling") == "sleet");
  f.run("weather.set", R"({"temperature":10})");
  CHECK(f.run("weather.get").str("falling") == "rain");
  sim.current.temperature = 10;
  sim.step(1, 1);
  CHECK(sim.current.snow_cover < 0.2);  // 녹는다
  CHECK(sim.current.wetness > 0.5);
  f.run("edit.undo");  // 이어 고친 기온은 되돌리기 하나로 합쳐진다
  CHECK(f.run("weather.get").str("falling") == "rain");
  CHECK(f.run("weather.get")["state"].num("temperature", 0) == 14);
  f.run("weather.set", R"({"temperature":10,"precip_kind":"snow"})");  // 연출용으로 못 박은 것
  CHECK(f.run("weather.get").str("falling") == "snow");
  // 무지개는 비에만
  gfx::EnvironmentSettings env;
  env.weather = true;
  gfx::WeatherState w;
  w.precipitation = 0.6;
  gfx::RenderSettings look;
  look.sun_elevation = 20;
  CHECK(gfx::apply_environment(look, env, env.time, w).rainbow > 0.5);
  w.temperature = -5;
  CHECK(gfx::apply_environment(look, env, env.time, w).rainbow == 0);
}

TEST_CASE("강수: 날씨를 꺼 두고 손으로 켠 비도 같은 기온을 따른다") {
  Fx f;
  f.run("render.settings", R"({"rain":0.6})");
  CHECK(f.run("weather.get").str("falling") == "rain");
  f.run("weather.set", R"({"temperature":-5})");
  const Json w = f.run("weather.get");
  CHECK(!w["enabled"].as_bool());  // 기온만 고치면 날씨가 켜지지 않는다
  CHECK(w.str("falling") == "snow");
  f.run("time.set", R"({"clock":true})");
  CHECK(f.run("weather.get").str("falling") == "snow");
  f.run("render.settings", R"({"rain":0})");
  CHECK(f.run("weather.get").str("falling") == "none");
}

TEST_CASE("강수: 눈의 몫은 기온에 따라 이어지고, 날씨를 바꾸는 동안 튀지 않는다") {
  double last = gfx::snow_share(gfx::PrecipKind::Auto, -10);
  CHECK(last == 1);
  for (double t = -10; t <= 10; t += 0.05) {
    const double s = gfx::snow_share(gfx::PrecipKind::Auto, t);
    CHECK(s <= last + 1e-12);
    CHECK(last - s < 0.02);
    last = s;
  }
  CHECK(last == 0);
  gfx::WeatherState clear, rain, snow;
  gfx::weather_preset("clear", clear);
  gfx::weather_preset("rain", rain);
  gfx::weather_preset("snow", snow);
  double prev = 0;
  for (int i = 0; i <= 100; ++i) {
    CHECK(i == 0 || gfx::snow_share(gfx::mix(clear, snow, i / 100.0)) == 1);  // 맑음 → 눈: 비를 거치지 않는다
    const double s = gfx::snow_share(gfx::mix(rain, snow, i / 100.0));
    CHECK(std::abs(s - prev) < 0.03);
    prev = s;
  }
  CHECK(prev == 1);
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
  CHECK(info["settings"]["precip_kind"].as_str() == "auto");
  CHECK(info["sky"]["precip_drops"].is_num());
  CHECK(info["sky"]["lightning"].is_num());
}

TEST_CASE("비 가림: 같은 빗줄기 위의 점은 같은 칸을 읽고 높을수록 깊이가 크다") {
  const gfx::RainCover r = gfx::rain_cover({1234.5, 40, -77.25}, {1.7, -8.5, -0.85}, 128, 1024);
  const std::array<double, 3> roof{4, 10, -6};
  const double t = 1.5;  // 지붕 자리에서 1.5초 더 떨어진 점
  const std::array<double, 3> under{roof[0] + 1.7 * t, roof[1] - 8.5 * t, roof[2] - 0.85 * t};
  const auto a = r.at(roof), b = r.at(under);
  CHECK(std::abs(a[0] - b[0]) < 1e-9);
  CHECK(std::abs(a[1] - b[1]) < 1e-9);
  CHECK(a[2] > b[2]);
  // 그리는 행렬도 같은 자리를 가리킨다 (v는 아래쪽이 +)
  const prism::Vec4 c = r.clip() * prism::Vec4{float(under[0]), float(under[1]), float(under[2]), 1};
  CHECK(std::abs(c.x * 0.5 + 0.5 - b[0]) < 1e-5);
  CHECK(std::abs(0.5 - c.y * 0.5 - b[1]) < 1e-5);
  CHECK(std::abs(c.z - b[2]) < 1e-5);
}

TEST_CASE("비 가림: 카메라가 움직여도 칸은 월드에 서 있다") {
  const double texel = 128.0 / 1024;
  const std::array<double, 3> e0{10, 2, 5}, e1{10.37, 2, 4.81}, world{12.2, 0, 7.7}, fall{0, -8.5, 0};
  const auto a = gfx::rain_cover(e0, fall, 128, 1024).at({world[0] - e0[0], world[1] - e0[1], world[2] - e0[2]});
  const auto b = gfx::rain_cover(e1, fall, 128, 1024).at({world[0] - e1[0], world[1] - e1[1], world[2] - e1[2]});
  for (size_t i = 0; i < 2; ++i) {
    const double steps = (a[i] - b[i]) * 128 / texel;
    CHECK(std::abs(steps - std::round(steps)) < 1e-6);
  }
}

TEST_CASE("비 가림·튀는 물방울: render.settings로 켜고 끄고 되돌린다") {
  Fx f;
  CHECK(f.ed.render_settings().rain_cover);
  CHECK(f.ed.render_settings().rain_splashes);
  f.run("render.settings", R"({"rain_cover":false,"rain_splashes":false})");
  CHECK(f.last_error.empty());
  CHECK(!f.ed.render_settings().rain_cover);
  CHECK(!f.ed.render_settings().rain_splashes);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().rain_cover);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["rain_cover"].is_bool());
  CHECK(info["sky"]["rain_cover"].is_bool());
  CHECK(info["sky"]["rain_splashes"].is_num());
}

TEST_CASE("번개 줄기: 천둥이 나는 쪽·거리에 구름 밑에서 땅까지 이어지고 같은 번개면 같은 모양이다") {
  gfx::LightningFlash f;
  f.azimuth = 90;  // +x 쪽
  f.elevation = 20;
  f.distance = 2000;
  f.started = 12.5;
  const auto bolt = gfx::lightning_bolt(f, 1200, 7);
  CHECK(bolt.size() > 128);  // 본줄기 128 + 가지
  const double flat = 2000 * std::cos(20 * 3.14159265358979 / 180);
  CHECK(std::abs(bolt[127].b[0] - flat) < 0.5);  // 본줄기 끝이 땅의 그 자리
  CHECK(std::abs(bolt[127].b[1]) < 1e-3);
  CHECK(std::abs(bolt[127].b[2]) < 0.5);
  CHECK(std::abs(bolt[0].a[1] - 1200) < 1e-3);
  for (size_t i = 1; i < 128; ++i) CHECK(bolt[i].a == bolt[i - 1].b);
  for (const auto& s : bolt) CHECK(s.b[1] > -1);
  const auto again = gfx::lightning_bolt(f, 1200, 7);
  CHECK(again.size() == bolt.size());
  CHECK(again.back().b == bolt.back().b);
  f.started = 13;
  CHECK(gfx::lightning_bolt(f, 1200, 7)[60].b != bolt[60].b);
  CHECK(gfx::lightning_bolt(f, 1200, 4).size() == 16);  // 낮은 단계는 가지 없이
}

TEST_CASE("번개 치기: 날씨를 꺼도 번쩍이고 잦아들며 기록에 남지 않는다") {
  Fx f;
  CHECK(f.ed.look_settings().lightning == 0);
  const Json r = f.run("weather.strike", R"({"azimuth":30,"distance":3430})");
  CHECK(f.last_error.empty());
  CHECK(std::abs(r["thunder_delay"].as_num() - 10) < 0.01);
  const gfx::RenderSettings s = f.ed.look_settings();
  CHECK(s.lightning == 1);
  CHECK(s.lightning_azimuth == 30);
  CHECK(s.lightning_distance == 3430);
  CHECK(s.lightning_bolts);
  f.ed.environment_tick(0.7);
  CHECK(f.ed.look_settings().lightning == 0);
  f.run("render.settings", R"({"lightning_bolts":false})");
  CHECK(!f.ed.render_settings().lightning_bolts);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().lightning_bolts);
}
