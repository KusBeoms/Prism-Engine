// 자연현상 1단계: 시간대(해·달 자리), 날씨 상태와 바뀜, 쌓이는 젖음·눈, 바람장, 날씨 구역.
// 명령(time.* weather.* wind.*)이 되돌려지고, 씬 파일에 저장되고, 그리기 값(look_settings)에 들어가는지 본다.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/weather_zones.hpp"
#include "prism/gfx/environment.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;
namespace fs = std::filesystem;
namespace gfx = prism::gfx;

namespace {

bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }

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
  NodeId zone(DVec3 p, const std::string& values) {
    char buf[128];
    std::snprintf(buf, sizeof buf, R"({"shape":"weather_zone","position":[%g,%g,%g]})", p.x, p.y, p.z);
    const NodeId id = NodeId(run("scene.create", buf)["id"].as_num());
    run("scene.set", "{\"ids\":[" + std::to_string(id) + "],\"component\":\"weather_zone\",\"value\":" + values + "}");
    return id;
  }
};

fs::path temp_dir(const char* tag) {
  const auto n = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path p = fs::temp_directory_path() / (std::string("prism_") + tag + "_" + std::to_string(n));
  fs::remove_all(p);
  fs::create_directories(p);
  return p;
}

}  // namespace

TEST_CASE("천문: 서울 하지 정오 해 고도, 춘분, 달 위상, 율리우스일") {
  CHECK(near(gfx::julian_day(2000, 1, 1, 12), 2451545.0, 1e-6));
  gfx::TimeOfDay t;  // 서울 기본값
  t.year = 2024, t.month = 6, t.day = 21, t.hour = 12.5;  // 서울 남중은 12시 반쯤 (경도 127°, 표준 135°)
  const gfx::SkyBodies s = gfx::sky_bodies(t);
  CHECK(near(s.sun_elevation, 90 - 37.5665 + 23.44, 0.5));  // 하지 남중 고도 ≈ 75.9°
  t.month = 3, t.day = 20;
  CHECK(near(gfx::sky_bodies(t).sun_elevation, 90 - 37.5665, 1.0));  // 춘분 ≈ 52.4°
  t.hour = 0;
  CHECK(gfx::sky_bodies(t).sun_elevation < -30);  // 자정
  // 보름 2024-01-25 17:54 UTC(서울 26일 02:54), 삭 2024-01-11 11:57 UTC(서울 20:57)
  gfx::TimeOfDay m;
  m.year = 2024, m.month = 1, m.day = 26, m.hour = 3;
  CHECK(near(gfx::sky_bodies(m).moon_phase, 0.5, 0.03));
  CHECK(gfx::sky_bodies(m).moon_illumination > 0.97);
  m.day = 11, m.hour = 20;
  const double ph = gfx::sky_bodies(m).moon_phase;
  CHECK((ph < 0.03 || ph > 0.97));
  // 시간 흐르기: 날짜를 넘긴다
  gfx::TimeOfDay a;
  a.year = 2024, a.month = 12, a.day = 31, a.hour = 23;
  const gfx::TimeOfDay b = gfx::advance(a, 2.5);
  CHECK(b.year == 2025);
  CHECK(b.month == 1);
  CHECK(b.day == 1);
  CHECK(near(b.hour, 1.5, 1e-9));
}

TEST_CASE("날씨: 미리 설정, 섞기, 바뀌는 시간, 쌓이는 젖음과 눈") {
  for (std::string_view n : gfx::weather_preset_names()) {
    gfx::WeatherState w;
    CHECK(gfx::weather_preset(n, w));
  }
  gfx::WeatherState none;
  CHECK(!gfx::weather_preset("monsoon", none));
  gfx::WeatherState clear, rain;
  gfx::weather_preset("clear", clear);
  gfx::weather_preset("rain", rain);
  CHECK(rain.precipitation > 0.3);
  const gfx::WeatherState half = gfx::mix(clear, rain, 0.5);
  CHECK(near(half.cloud_cover, (clear.cloud_cover + rain.cloud_cover) / 2, 1e-9));

  gfx::WeatherSim sim;
  sim.current = clear;
  sim.change_to(rain, 10);
  CHECK(sim.changing());
  sim.step(5, 0);
  CHECK(sim.current.precipitation > 0);
  CHECK(sim.current.precipitation < rain.precipitation);
  sim.step(6, 0);
  CHECK(!sim.changing());
  CHECK(near(sim.current.precipitation, rain.precipitation, 1e-9));
  // 비가 1시간 오면 땅이 젖고 웅덩이가 생긴다
  for (int i = 0; i < 60; ++i) sim.step(1, 1.0 / 60);
  CHECK(sim.current.wetness > 0.9);
  CHECK(sim.current.puddles > 0.3);
  // 그치고 따뜻하면 마른다
  sim.change_to(clear, 0);
  for (int i = 0; i < 6 * 60; ++i) sim.step(1, 1.0 / 60);
  CHECK(sim.current.wetness < 0.2);
  // 영하의 눈은 쌓인다
  gfx::WeatherState snow;
  gfx::weather_preset("snow", snow);
  CHECK(snow.temperature < 0);
  sim.change_to(snow, 0);
  for (int i = 0; i < 60; ++i) sim.step(1, 1.0 / 60);
  CHECK(sim.current.snow_cover > 0.3);
}

TEST_CASE("바람장: 방향으로 불고, 돌풍은 자리와 시각에 따라 바뀌지만 이어진다") {
  gfx::WeatherState w;
  w.wind_direction = 90;  // +x 쪽 (엔진 방위)
  w.wind_speed = 10;
  w.gust = 0;
  const auto v = gfx::wind_at(w, {0, 0, 0}, 0);
  CHECK(near(std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]), 10, 0.5));
  CHECK(std::abs(v[0]) > std::abs(v[2]) * 5);
  w.gust = 1;
  const auto a = gfx::wind_at(w, {0, 0, 0}, 0);
  const auto b = gfx::wind_at(w, {0, 0, 0}, 0.01);
  const auto c = gfx::wind_at(w, {0, 0, 0}, 7.3);
  CHECK(std::abs(a[0] - b[0]) < 0.5);  // 잇달아
  CHECK(std::abs(a[0] - c[0]) > 1e-3);  // 바뀐다
}

TEST_CASE("time.* 명령: 시각을 바꾸면 해가 움직이고, 흐르고, 되돌려진다") {
  Fx f;
  Json r = f.run("time.get");
  CHECK(f.last_error.empty());
  CHECK(!r["clock"].as_bool());
  r = f.run("time.set", R"({"date":"2024-06-21","hour":12.5})");
  CHECK(f.last_error.empty());
  CHECK(r["clock"].as_bool());  // 시각을 주면 켠다
  CHECK(near(r["sun"]["elevation"].as_num(), 75.9, 0.6));
  CHECK(!r["night"].as_bool());
  // 그리기 값에 해 자리가 들어간다
  CHECK(near(f.ed.look_settings().sun_elevation, r["sun"]["elevation"].as_num(), 0.01));
  // 밤이면 가로등
  r = f.run("time.set", R"({"hour":23})");
  CHECK(r["night"].as_bool());
  CHECK(f.ed.look_settings().street_lights);
  CHECK(!f.ed.render_settings().street_lights);  // 그리기 설정 자체는 그대로
  // 흐르기: 실제 10초 × 60 = 장면 10분
  f.run("time.set", R"({"running":true,"time_scale":60,"hour":10})");
  for (int i = 0; i < 10; ++i) f.ed.environment_tick(1.0);
  r = f.run("time.get");
  CHECK(near(r["now"]["hour"].as_num(), 10 + 10.0 / 60, 1e-3));
  CHECK(near(r["hour"].as_num(), 10, 1e-9));  // 설정 값은 그대로
  // 되돌리기
  f.run("edit.undo");
  f.run("edit.undo");
  r = f.run("time.get");
  CHECK(near(r["hour"].as_num(), 12.5, 1e-9));
  f.run("edit.undo");
  CHECK(!f.run("time.get")["clock"].as_bool());
  f.run("time.set", R"({"date":"2024-13-01"})");
  CHECK(!f.last_error.empty());
}

TEST_CASE("weather.* 명령: 미리 설정이 시간에 걸쳐 바뀌고, 구름·안개·해 세기에 들어가고, 되돌려진다") {
  Fx f;
  const double sun0 = f.ed.look_settings().sun_intensity;
  Json r = f.run("weather.preset", R"({"name":"overcast","seconds":4})");
  CHECK(f.last_error.empty());
  CHECK(r["enabled"].as_bool());
  CHECK(r["preset"].as_str() == "overcast");
  CHECK(r["changing"].as_bool());
  f.ed.environment_tick(1);  // 한 걸음은 1초까지만 (멈췄다 돌아온 큰 걸음은 자른다)
  f.ed.environment_tick(1);
  r = f.run("weather.get");
  CHECK(r["changing"].as_bool());
  const double mid = r["current"]["cloud_cover"].as_num();
  for (int i = 0; i < 3; ++i) f.ed.environment_tick(1);
  r = f.run("weather.get");
  CHECK(!r["changing"].as_bool());
  CHECK(r["current"]["cloud_cover"].as_num() > mid);
  const gfx::RenderSettings look = f.ed.look_settings();
  CHECK(look.clouds);
  CHECK(look.cloud_cover > 0.8);
  CHECK(look.sun_intensity < sun0 * 0.6);
  // 값을 바꾸면 custom
  r = f.run("weather.set", R"({"fog":0.8})");
  CHECK(r["preset"].as_str() == "custom");
  CHECK(f.ed.look_settings().fog);
  // 쌓인 값은 바로
  r = f.run("weather.set", R"({"wetness":0.7})");
  CHECK(near(r["current"]["wetness"].as_num(), 0.7, 1e-6));
  f.run("weather.preset", R"({"name":"monsoon"})");
  CHECK(!f.last_error.empty());
  // 되돌리기 세 번이면 날씨가 꺼진다
  f.run("edit.undo");
  f.run("edit.undo");
  f.run("edit.undo");
  r = f.run("weather.get");
  CHECK(!r["enabled"].as_bool());
  CHECK(!f.ed.look_settings().fog);
  CHECK(f.run("weather.presets")["presets"].size() == 11);
}

TEST_CASE("wind.* 명령: 바람을 바꾸고 한 점을 잰다") {
  Fx f;
  Json r = f.run("wind.set", R"({"direction":0,"speed":12,"gust":0})");
  CHECK(f.last_error.empty());
  CHECK(near(r["speed"].as_num(), 12, 1e-9));
  r = f.run("wind.sample", R"({"position":[3,1,4],"time":2})");
  CHECK(f.last_error.empty());
  CHECK(near(r["speed"].as_num(), 12, 0.6));
  f.run("edit.undo");
  CHECK(!near(f.run("wind.get")["speed"].as_num(), 12, 1e-9));
}

TEST_CASE("날씨 구역: 상자 안은 구역 날씨, 밖으로 섞이고, 멀면 전체 날씨") {
  Fx f;
  f.run("weather.preset", R"({"name":"clear","seconds":0})");
  const NodeId z = f.zone({0, 0, 0}, R"({"preset":"snow","size":[20,20,20],"blend":10})");
  CHECK(z != 0);
  CHECK(f.last_error.empty());
  gfx::WeatherState snow;
  gfx::weather_preset("snow", snow);
  CHECK(near(f.ed.weather_at({0, 0, 0}).temperature, snow.temperature, 1e-6));
  const double edge = f.ed.weather_at({15, 0, 0}).temperature;  // 상자 밖 5m (섞이는 거리 10m의 반)
  CHECK(edge > snow.temperature + 1);
  CHECK(edge < f.ed.weather_at({100, 0, 0}).temperature);
  gfx::WeatherState clear;
  gfx::weather_preset("clear", clear);
  CHECK(near(f.ed.weather_at({100, 0, 0}).temperature, clear.temperature, 1e-6));
  // 카메라가 들어가면 그리기 값이 구역 날씨를 쓴다
  f.ed.view_eye = {0, 0, 0};
  Json r = f.run("weather.get");
  CHECK(r["zones"].size() == 1);
  CHECK(near(r["zones"][0]["weight_at_view"].as_num(), 1, 1e-6));
  CHECK(near(r["at_view"]["temperature"].as_num(), snow.temperature, 1e-3));
  // 끄면 안 먹는다
  f.run("scene.set", "{\"ids\":[" + std::to_string(z) + "],\"component\":\"weather_zone\",\"value\":{\"enabled\":false}}");
  CHECK(near(f.ed.weather_at({0, 0, 0}).temperature, clear.temperature, 1e-6));
}

TEST_CASE("환경 저장·열기: 시간대·날씨·그리기 설정이 씬 파일에 남는다") {
  const fs::path dir = temp_dir("env");
  const fs::path file = dir / "env.pscene";
  {
    Fx f;
    f.run("time.set", R"({"date":"2025-02-03","hour":18.25,"latitude":35.1})");
    f.run("weather.preset", R"({"name":"thunderstorm","seconds":0})");
    f.run("file.save.as", "{\"path\":\"" + file.generic_string() + "\"}");
    CHECK(f.last_error.empty());
  }
  Fx g;
  g.run("file.open", "{\"path\":\"" + file.generic_string() + "\"}");
  CHECK(g.last_error.empty());
  Json t = g.run("time.get");
  CHECK(t["date"].as_str() == "2025-02-03");
  CHECK(near(t["hour"].as_num(), 18.25, 1e-6));
  CHECK(near(t["latitude"].as_num(), 35.1, 1e-6));
  Json w = g.run("weather.get");
  CHECK(w["enabled"].as_bool());
  CHECK(w["preset"].as_str() == "thunderstorm");
  CHECK(w["state"]["lightning_rate"].as_num() > 0);
  fs::remove_all(dir);
}

TEST_CASE("환경 옛 파일(형식 3): 비·눈을 따로 적은 씬을 열어도 내리는 것이 그대로다") {
  const fs::path dir = temp_dir("precip3");
  const fs::path file = dir / "old.pscene";
  auto open = [&](Fx& f, const std::string& kind, double temperature, double amount, const char* where) {
    const std::string t = std::to_string(temperature), p = std::to_string(amount);
    const bool weather = std::string(where) == "weather";
    std::ofstream(file, std::ios::trunc)
        << R"({"format":"prism.scene","version":3,"name":"옛","next_id":1,"roots":[],"layers":[],"nodes":[],"render":{"rain":)" << (weather ? "0" : p)
        << R"(,"precip_kind":")" << (weather ? "rain" : kind) << R"("},"environment":{"weather":)" << (weather ? "true" : "false")
        << R"(,"preset":"custom","state":{"precipitation":)" << (weather ? p : "0") << R"(,"precip_kind":")" << (weather ? kind : "rain")
        << R"(","temperature":)" << t << "}}}";
    f.run("file.open", "{\"path\":\"" + file.generic_string() + "\",\"upgrade\":false}");
    CHECK(f.last_error.empty());
  };
  const std::pair<const char*, double> kinds[] = {{"rain", 0.0}, {"sleet", 0.5}, {"snow", 1.0}};
  for (const char* where : {"weather", "render"})
    for (const auto& [kind, share] : kinds)
      for (double t : {-12.0, -1.0, 0.0, 0.5, 2.0, 25.0}) {
        Fx f;
        open(f, kind, t, 0.6, where);
        const gfx::RenderSettings r = f.ed.look_settings();
        CHECK(near(r.rain, 0.6, 1e-6));
        CHECK(near(gfx::snow_share(r), share));
      }
  // 기온과 맞던 것은 auto가 되어, 기온을 바꾸면 따라 바뀐다
  Fx f;
  open(f, "rain", 14, 0.6, "weather");
  CHECK(f.run("weather.get")["state"].str("precip_kind") == "auto");
  f.run("weather.set", R"({"temperature":-5})");
  CHECK(f.run("weather.get").str("falling") == "snow");
  Fx g;
  open(g, "snow", 14, 0.6, "weather");
  CHECK(g.run("weather.get")["state"].str("precip_kind") == "snow");
  // 미리 설정은 모두 기온으로 정하고, 예전에 적던 종류와 같다
  for (std::string_view n : gfx::weather_preset_names()) {
    gfx::WeatherState w;
    gfx::weather_preset(n, w);
    CHECK(w.precip_kind == gfx::PrecipKind::Auto);
    CHECK(gfx::snow_share(w) == (n == "snow" || n == "blizzard" ? 1.0 : 0.0));
  }
  fs::remove_all(dir);
}
