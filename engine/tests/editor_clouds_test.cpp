// 자연현상 3단계: 볼륨 구름 설정. 품질 단계가 걸음 수를 막고, 날씨가 구름 종류·높이·두께를 정하고,
// 날씨 안개가 위를 볼 때 구름을 가리지 않게 높이 안개로 들어가는지, render.settings로 바꾸고 되돌리는지.
// 그리기 자체(잡음 부피·진행·합치기)는 gpu.editor.vulkan이 검증 오류 없이 도는지 본다.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/gfx/cloud_shadow.hpp"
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

TEST_CASE("구름 그림자: 같은 해 광선 위의 점은 지도의 같은 자리를 읽는다") {
  const std::array<double, 3> sun{0.48, 0.6, 0.64};
  const gfx::CloudShadowMap m = gfx::cloud_shadow_map(120, 5000, -300, sun, 1500, 16000, 512);
  const std::array<double, 3> ground{300, -118, -450};
  const double t = 900;
  const auto a = m.uv(ground), b = m.uv({ground[0] + sun[0] * t, ground[1] + sun[1] * t, ground[2] + sun[2] * t});
  CHECK(std::abs(a[0] - b[0]) < 1e-9);
  CHECK(std::abs(a[1] - b[1]) < 1e-9);
  // 구름 밑면의 점은 자기 잡음 자리를 읽는다
  const auto c = m.uv({200, m.base, 700});
  CHECK(std::abs(m.origin[0] + (c[0] - 0.5) * m.extent - (5000 + 200)) < 1e-6);
  CHECK(std::abs(m.origin[1] + (c[1] - 0.5) * m.extent - (-300 + 700)) < 1e-6);
}

TEST_CASE("구름 그림자: 카메라가 조금 움직여도 칸은 같은 자리에 선다") {
  const std::array<double, 3> sun{0.6, 0.8, 0};
  const double texel = 16000.0 / 512;
  const auto a = gfx::cloud_shadow_map(10, 1000, 1000, sun, 1500, 16000, 512);
  const auto b = gfx::cloud_shadow_map(10, 1007.3, 991.1, sun, 1500, 16000, 512);
  for (size_t i = 0; i < 2; ++i) {
    const double steps = (b.origin[i] - a.origin[i]) / texel;
    CHECK(std::abs(steps - std::round(steps)) < 1e-9);
    CHECK(b.off[i] >= 0);
    CHECK(b.off[i] < texel);
  }
}

TEST_CASE("환경광 굽기의 구름: 덮은 만큼 하늘이 구름 색으로 바뀌고 땅 쪽은 그대로다") {
  CHECK(gfx::cloud_haze_alpha(0.1, 1) == 0);
  CHECK(gfx::cloud_haze_alpha(1, 0.5) == 0.5);
  gfx::CloudHaze h;
  h.alpha = 1;
  h.sun = {10, 10, 10};
  h.amb = {0.5, 0.5, 0.5};
  const std::array<double, 3> blue{0.1, 0.2, 0.8};
  CHECK(gfx::cloud_haze_over(h, {0, -1, 0}, blue) == blue);
  const auto side = gfx::cloud_haze_over(h, {1, 0.5, 0}, blue);
  CHECK(std::abs(side[0] - (0.5 + 1.5 * (1 + 2.5 * std::pow(0.5, 8)))) < 1e-9);
  CHECK(std::abs(side[0] - side[2]) < 1e-9);
  h.alpha = 0;
  CHECK(gfx::cloud_haze_over(h, {0, 1, 0}, blue) == blue);
}

TEST_CASE("구름 그림자: 해질녘에는 고른 어두움으로 돌아간다") {
  CHECK(gfx::cloud_shadow_fade(0.5) == 1);
  CHECK(gfx::cloud_shadow_fade(0.02) == 0);
  const auto m = gfx::cloud_shadow_map(0, 0, 0, {1, 0.0, 0}, 1500, 16000, 512);
  CHECK(std::isfinite(m.uv({10, 5, 10})[0]));
}

TEST_CASE("구름 그림자: render.settings로 바꾸고 되돌리고 저장 값에 들어간다") {
  Fx f;
  CHECK(f.ed.render_settings().cloud_shadow == 1);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["cloud_shadow"].as_num() == 1);
  CHECK(info["sky"]["cloud_shadow"].is_bool());
  f.run("render.settings", R"({"cloud_shadow":0.25})");
  CHECK(f.last_error.empty());
  CHECK(f.ed.render_settings().cloud_shadow == 0.25);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().cloud_shadow == 1);
  f.run("render.settings", R"({"cloud_shadow":2})");
  CHECK(!f.last_error.empty());
}
