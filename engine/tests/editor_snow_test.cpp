// 자연현상 6단계: 눈 덮임과 바람에 흔들리는 메시. 날씨의 눈 덮임이 그리기 설정에 덮이는지(손 값보다 큰 쪽),
// render.settings로 바꾸고 되돌리는지, 메시 wind_sway가 스키마로 막히는지.
// 그리기 자체(흰 눈 덮임, 흔들리는 정점)는 gpu.editor.vulkan이 검증 오류 없이 그렸는지 본다.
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

TEST_CASE("눈: 날씨의 눈 덮임이 손 값보다 크면 그것을 쓴다") {
  gfx::EnvironmentSettings env;
  env.weather = true;
  gfx::WeatherState w;
  gfx::weather_preset("snow", w);
  w.snow_cover = 0.6;
  gfx::RenderSettings look;
  look.snow_cover = 0.2;
  CHECK(std::abs(gfx::apply_environment(look, env, env.time, w).snow_cover - 0.6) < 1e-9);
  look.snow_cover = 0.9;  // 손 값이 더 크다
  CHECK(std::abs(gfx::apply_environment(look, env, env.time, w).snow_cover - 0.9) < 1e-9);
  env.weather = false;
  look.snow_cover = 0.1;
  CHECK(std::abs(gfx::apply_environment(look, env, env.time, w).snow_cover - 0.1) < 1e-9);
}

TEST_CASE("눈: render.settings로 바꾸고 끝값을 막고 되돌린다") {
  Fx f;
  f.run("render.settings", R"({"snow_cover":0.4,"vegetation_wind":false})");
  CHECK(f.last_error.empty());
  CHECK(std::abs(f.ed.render_settings().snow_cover - 0.4) < 1e-9);
  CHECK(!f.ed.render_settings().vegetation_wind);
  f.run("render.settings", R"({"snow_cover":1.5})");
  CHECK(!f.last_error.empty());
  f.run("edit.undo");
  CHECK(f.ed.render_settings().snow_cover == 0);
  CHECK(f.ed.render_settings().vegetation_wind);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["snow_cover"].as_num() == 0);
  CHECK(info["settings"]["vegetation_wind"].as_bool());
}

TEST_CASE("바람: 메시 wind_sway는 0..1이고 바람은 결정적이다") {
  Fx f;
  f.run("scene.create", R"({"name":"나무","shape":"cone","components":{"mesh":{"shape":"cone","wind_sway":0.7}}})");
  CHECK(f.last_error.empty());
  f.run("scene.create", R"({"name":"너무 흔들림","shape":"cone","components":{"mesh":{"shape":"cone","wind_sway":2}}})");
  CHECK(!f.last_error.empty());
  f.run("scene.create", R"({"name":"가지","shape":"cone","components":{"mesh":{"shape":"cone","wind_sway":0.7,"wind_branches":1}}})");
  CHECK(f.last_error.empty());
  f.run("scene.create", R"({"name":"넘침","shape":"cone","components":{"mesh":{"shape":"cone","wind_branches":-1}}})");
  CHECK(!f.last_error.empty());
  gfx::WeatherState w;
  w.wind_speed = 8;
  const auto a = gfx::wind_at(w, {1, 2, 3}, 4.5, 7), b = gfx::wind_at(w, {1, 2, 3}, 4.5, 7);
  CHECK(a == b);
  CHECK(std::hypot(a[0], a[2]) > 1);
}
