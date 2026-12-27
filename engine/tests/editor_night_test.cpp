// 자연현상 8단계: 밤하늘·무지개·오로라. 별하늘이 위도·항성시에 맞게 도는지(북극성 높이 = 위도, 항성일),
// 한계 등급, 시간대가 진짜 달 자리·위상을 그리기 설정에 넣는지, 날씨가 무지개를 켜는지, render.settings 칸.
// 그리기 자체(별, 은하수, 달 위상, 무지개, 오로라)는 gpu.editor.vulkan이 검증 오류 없이 그렸는지 본다.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/gfx/environment.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/gfx/stars.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace gfx = prism::gfx;

namespace {

constexpr double kDeg = 3.14159265358979323846 / 180;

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

// 적도 좌표 방향 e를 월드로 (행렬은 월드 → 적도라 전치를 곱한다)
std::array<double, 3> to_world(const std::array<double, 9>& r, const std::array<double, 3>& e) {
  return {r[0] * e[0] + r[3] * e[1] + r[6] * e[2], r[1] * e[0] + r[4] * e[1] + r[7] * e[2], r[2] * e[0] + r[5] * e[1] + r[8] * e[2]};
}

}  // namespace

TEST_CASE("밤하늘: 북극성 높이는 위도, 자오선의 적도 별은 남쪽 90−위도") {
  for (double lat : {37.5665, -33.9, 64.1}) {
    const auto r = gfx::equatorial_from_world(123.0, lat, 0);
    const auto pole = to_world(r, {0, 0, 1});
    CHECK(std::abs(std::asin(pole[1]) / kDeg - lat) < 1e-9);
    if (lat > 0) CHECK(pole[2] > 0);  // 북쪽(+z)
    // 적경 = 항성시인 적도 별: 남쪽 자오선 위, 높이 90 − 위도
    const auto s = to_world(r, {std::cos(123.0 * kDeg), std::sin(123.0 * kDeg), 0});
    CHECK(std::abs(std::asin(s[1]) / kDeg - (90 - std::abs(lat))) < 1e-9);
    CHECK(std::abs(s[0]) < 1e-9);
  }
  // 북쪽(+z)을 볼 때 동쪽은 오른손 쪽인 −x다. +x로 두면 별자리가 거울상이 된다
  const auto r = gfx::equatorial_from_world(0, 0, 0);
  const auto east = to_world(r, {0, 1, 0});  // 적경 90도, 항성시 0: 동쪽 지평선
  CHECK(east[0] < -0.999);
  // 해·달도 같은 쪽: 아침 해는 −x, 저녁 해는 +x에 있다
  gfx::TimeOfDay day;
  day.hour = 8;
  CHECK(std::sin(gfx::sky_bodies(day).sun_azimuth * kDeg) < -0.5);
  day.hour = 17;
  CHECK(std::sin(gfx::sky_bodies(day).sun_azimuth * kDeg) > 0.5);
}

TEST_CASE("밤하늘: 항성시는 한 시간에 15.04도 돈다") {
  gfx::TimeOfDay t;
  const double a = gfx::local_sidereal_time(t);
  const double b = gfx::local_sidereal_time(gfx::advance(t, 1));
  double d = b - a;
  if (d < 0) d += 360;
  CHECK(std::abs(d - 15.041) < 0.01);
  // 경도 1도 동쪽이면 1도 앞선다
  gfx::TimeOfDay e = t;
  e.longitude += 1;
  e.utc_offset = t.utc_offset;
  double dl = gfx::local_sidereal_time(e) - a;
  if (dl < 0) dl += 360;
  CHECK(std::abs(dl - 1) < 1e-6);
}

TEST_CASE("밤하늘: 한계 등급은 빛 공해·달·박명이 낮춘다") {
  const double dark = gfx::star_limiting_magnitude(-30, 0, -20, 1);
  CHECK(std::abs(dark - 6.5) < 1e-9);
  CHECK(gfx::star_limiting_magnitude(-30, 1, -20, 1) < 3.1);
  CHECK(gfx::star_limiting_magnitude(-30, 0, 30, 1) < 5.1);
  CHECK(gfx::star_limiting_magnitude(-30, 0, 30, 0) == dark);  // 삭이면 달이 별을 가리지 않는다
  CHECK(gfx::star_limiting_magnitude(-3, 0, -20, 1) < 2);
}

TEST_CASE("밤하늘: 시간대가 진짜 달과 항성시를 넣고, 날씨가 무지개를 켠다") {
  gfx::EnvironmentSettings env;
  env.clock = true;
  gfx::TimeOfDay now;
  now.year = 2026;
  now.month = 12;
  now.day = 24;
  now.hour = 21;
  const gfx::RenderSettings r = gfx::apply_environment({}, env, now, {});
  CHECK(r.moon_real);
  const gfx::SkyBodies b = gfx::sky_bodies(now);
  CHECK(r.moon_elevation == b.moon_elevation);
  CHECK(r.moon_phase > 0.45);  // 2026-12-24는 보름 무렵
  CHECK(r.moon_phase < 0.55);
  CHECK(std::abs(r.sky_lst - gfx::local_sidereal_time(now)) < 1e-9);
  // 무지개: 해가 낮고(42도 아래) 소나기가 오며 하늘이 아주 덮이지 않았을 때만
  gfx::EnvironmentSettings wx;
  wx.weather = true;
  gfx::WeatherState shower, rain;
  gfx::weather_preset("shower", shower);
  gfx::weather_preset("rain", rain);
  gfx::RenderSettings look;
  look.sun_elevation = 20;
  CHECK(gfx::apply_environment(look, wx, now, shower).rainbow > 0.2);
  CHECK(gfx::apply_environment(look, wx, now, rain).rainbow < 0.05);  // 거의 다 덮인 비
  look.sun_elevation = 50;
  CHECK(gfx::apply_environment(look, wx, now, shower).rainbow == 0);
  look.sun_elevation = -10;
  CHECK(gfx::apply_environment(look, wx, now, shower).rainbow == 0);
  look.rainbow = 0.4;  // 손 값이 더 크면 손 값
  CHECK(gfx::apply_environment(look, wx, now, shower).rainbow == 0.4);
}

TEST_CASE("해·달 크기: 기본은 진짜보다 크고, render.settings로 바꾸고 되돌린다") {
  Fx f;
  const auto s = [&]() { return f.ed.render_settings(); };
  const gfx::RenderSettings base;
  CHECK(s().moon_size == base.moon_size);
  CHECK(s().moon_size > 1);
  f.run("render.settings", R"({"sun_size":1,"moon_size":8})");
  CHECK(f.last_error.empty());
  CHECK(s().sun_size == 1);
  CHECK(s().moon_size == 8);
  f.run("render.settings", R"({"moon_size":0.1})");
  CHECK(!f.last_error.empty());
  f.run("edit.undo");
  CHECK(s().sun_size == base.sun_size);
  CHECK(s().moon_size == base.moon_size);
  f.run("edit.redo");
  CHECK(s().moon_size == 8);
}

TEST_CASE("밤하늘: render.settings로 바꾸고 끝값을 막고 되돌린다") {
  Fx f;
  f.run("render.settings", R"({"stars":false,"star_brightness":2,"light_pollution":0.8,"milky_way":0.5,"rainbow":0.7,"aurora":0.6,"night_key":0.5})");
  CHECK(f.last_error.empty());
  const gfx::RenderSettings& s = f.ed.render_settings();
  CHECK(!s.stars);
  CHECK(s.star_brightness == 2);
  CHECK(s.light_pollution == 0.8);
  CHECK(s.milky_way == 0.5);
  CHECK(s.rainbow == 0.7);
  CHECK(s.aurora == 0.6);
  CHECK(s.night_key == 0.5);
  f.run("render.settings", R"({"light_pollution":2})");
  CHECK(!f.last_error.empty());
  f.run("edit.undo");
  CHECK(f.ed.render_settings().stars);
  CHECK(f.ed.render_settings().aurora == 0);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["light_pollution"].as_num() == 0.3);
  CHECK(info["sky"]["star_limit"].is_num());
  CHECK(info["sky"]["night_sky"].is_bool());
}

TEST_CASE("별 목록: 밝은 것부터이고 등급마다 수가 맨눈 별 수와 맞고, 아는 별이 제자리에 있다") {
  const auto s = gfx::star_catalog();
  for (size_t i = 1; i < s.size(); ++i) CHECK(s[i - 1].mag <= s[i].mag);
  CHECK(gfx::stars_brighter_than(1) >= 13);
  CHECK(gfx::stars_brighter_than(1) <= 17);
  CHECK(gfx::stars_brighter_than(5) > 1450);
  CHECK(gfx::stars_brighter_than(5) < 1750);
  CHECK(gfx::stars_brighter_than(6.51) == s.size());
  // 적경·적위(도)에서 0.1도 안의 가장 밝은 별 등급
  auto at = [&](double ra, double dec) {
    const std::array<double, 3> d{std::cos(dec * kDeg) * std::cos(ra * kDeg), std::cos(dec * kDeg) * std::sin(ra * kDeg), std::sin(dec * kDeg)};
    for (const auto& c : s)
      if ((c.x * d[0] + c.y * d[1] + c.z * d[2]) / std::sqrt(double(c.x) * c.x + double(c.y) * c.y + double(c.z) * c.z) >
          std::cos(0.1 * kDeg))
        return c.mag / 100.0;
    return 99.0;
  };
  CHECK(std::abs(at(101.287, -16.716) + 1.46) < 0.1);  // 시리우스
  CHECK(std::abs(at(279.235, 38.784) - 0.03) < 0.1);   // 직녀성
  CHECK(std::abs(at(37.95, 89.264) - 2.0) < 0.1);      // 북극성
  CHECK(std::abs(at(213.915, 19.182) + 0.05) < 0.1);   // 아르크투루스
}

TEST_CASE("행성: 알려진 만남·충 날짜에 그 자리에 있다") {
  auto angle = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
    return std::acos(std::min(1.0, a[0] * b[0] + a[1] * b[1] + a[2] * b[2])) / kDeg;
  };
  // 2020-12-21 18:20 UTC 목성·토성 대접근: 0.1도
  const auto a = gfx::planets(gfx::julian_day(2020, 12, 21, 18.33));
  CHECK(angle(a[3].dir, a[4].dir) < 0.25);
  CHECK(std::abs(a[3].magnitude + 2.0) < 0.2);
  // 2020-10-13 화성 충: 해 반대쪽, −2.6등
  const auto b = gfx::planets(gfx::julian_day(2020, 10, 13, 23.3));
  CHECK(b[2].elongation > 172);
  CHECK(std::abs(b[2].magnitude + 2.6) < 0.2);
  // 2020-03-24 금성 동방 최대 이각 46.1도, 수성은 28도를 넘지 못한다
  CHECK(std::abs(gfx::planets(gfx::julian_day(2020, 3, 24, 22))[1].elongation - 46.1) < 0.2);
  for (int d = 0; d < 400; d += 5) CHECK(gfx::planets(2459000.5 + d)[0].elongation < 28.5);
}

TEST_CASE("행성: time.get이 자리와 밝기를 알려 주고 그리기 설정으로 끈다") {
  Fx f;
  f.run("time.set", R"({"clock":true,"date":"2020-12-21","hour":18,"latitude":37.57,"longitude":126.98,"utc_offset":9})");
  const Json r = f.run("time.get");
  CHECK(r["planets"].size() == 6);
  const Json& jupiter = r["planets"][3];
  CHECK(jupiter["name"].as_str() == "jupiter");
  CHECK(jupiter["elevation"].as_num() > 5);  // 서울 초저녁 남서쪽 낮은 하늘
  CHECK(jupiter["elevation"].as_num() < 25);
  CHECK(jupiter["azimuth"].as_num() > 110);  // 나침반 234도 = 엔진 126도
  CHECK(jupiter["azimuth"].as_num() < 150);
  CHECK(f.ed.look_settings().sky_day > 2459000);
  f.run("render.settings", R"({"planets":false})");
  CHECK(!f.ed.render_settings().planets);
}
