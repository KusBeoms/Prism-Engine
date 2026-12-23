// 자연현상 4R: 반사 설정. 품질 단계가 화면·평면 반사를 막고, render.settings로 바꾸고 되돌리고,
// 메시의 거울 값(반사율·색·거칠기)과 판 거울의 면(가운데·비추는 쪽·반 크기)을 씬에서 읽는지.
// 그리기 자체(화면 반사·평면 반사·레이트레이싱 겹 반사)는 gpu.editor.vulkan이 검증 오류 없이 도는지 본다.
#include <cmath>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/mirrors.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace editor = prism::editor;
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

bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) < eps; }

}  // namespace

TEST_CASE("반사: 품질 단계가 화면 반사 걸음과 평면 반사를 막는다") {
  gfx::RenderSettings s;
  s.ssr_steps = 64;
  CHECK(gfx::effective(s, gfx::quality_profile("high")).ssr_steps == 48);
  CHECK(gfx::effective(s, gfx::quality_profile("medium")).ssr_steps == 24);
  CHECK(gfx::effective(s, gfx::quality_profile("web")).ssr_steps == 16);
  CHECK(gfx::effective(s, gfx::quality_profile("high")).planar_reflections);
  const gfx::RenderSettings low = gfx::effective(s, gfx::quality_profile("low"));
  CHECK(!low.ssr);
  CHECK(!low.planar_reflections);
}

TEST_CASE("반사: render.settings로 바꾸고 끝값을 막고 되돌린다") {
  Fx f;
  f.run("render.settings", R"({"ssr":false,"ssr_steps":32,"ssr_roughness":0.2,"planar_resolution":0.75,
                               "rt_reflection_bounces":12,"path_mirror_bounces":24,"path_denoise":false})");
  CHECK(f.last_error.empty());
  const gfx::RenderSettings& s = f.ed.render_settings();
  CHECK(!s.ssr);
  CHECK(s.ssr_steps == 32);
  CHECK(near(s.ssr_roughness, 0.2));
  CHECK(near(s.planar_resolution, 0.75));
  CHECK(s.rt_reflection_bounces == 12);
  CHECK(s.path_mirror_bounces == 24);
  CHECK(!s.path_denoise);
  CHECK(gfx::RenderSettings{}.path_denoise);  // 기본은 켬
  f.run("render.settings", R"({"rt_reflection_bounces":20})");
  CHECK(!f.last_error.empty());  // 스키마가 16을 넘지 못하게 막는다
  CHECK(f.ed.render_settings().rt_reflection_bounces == 12);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().ssr);
  CHECK(f.ed.render_settings().rt_reflection_bounces == 4);
  const Json info = f.run("render.info");
  CHECK(info["settings"]["rt_reflection_bounces"].as_num() == 4);
  CHECK(info["reflections"]["ssr"].is_bool());
  CHECK(info["reflections"]["mirrors"].as_num() == 0);
}

TEST_CASE("반사: 메시 거울 값은 기본값과 끝값으로 읽는다") {
  const editor::MirrorSettings d = editor::mirror_settings(Json::parse(R"({"mirror":true})"));
  CHECK(d.mirror);
  CHECK(near(d.reflectance, 0.9));
  CHECK(d.tint.y > d.tint.x);  // 은박 거울은 살짝 초록
  const editor::MirrorSettings m =
      editor::mirror_settings(Json::parse(R"({"mirror":true,"mirror_reflectance":0.5,"mirror_tint":[1,0.5,0.25],"mirror_roughness":0.5})"));
  CHECK(near(m.roughness, 0.2));  // 거울 거칠기는 0.2까지
  const auto c = editor::mirror_color(m);
  CHECK(near(c.x, 0.5));
  CHECK(near(c.y, 0.25));
  CHECK(near(c.z, 0.125));
  CHECK(!editor::mirror_settings(Json::parse(R"({"color":[1,1,1]})")).mirror);
}

TEST_CASE("반사: 판 거울은 노드 +Y로 비추고 크기를 반 크기로 준다") {
  Fx f;
  f.run("scene.create", R"({"name":"거울","shape":"plane","components":{"transform":{"position":[1,2,-3],"rotation":[90,0,0],
                           "scale":[4,1,2]},"mesh":{"shape":"plane","mirror":true}}})");
  CHECK(f.last_error.empty());
  f.run("scene.create", R"({"name":"상자 거울","shape":"box","components":{"mesh":{"shape":"box","mirror":true}}})");
  f.run("scene.create", R"({"name":"그냥 판","shape":"plane"})");
  const auto mirrors = editor::scene_mirrors(f.ed.scene(), {10, 0, 0});
  CHECK(mirrors.size() == 1);  // 판 거울만 평면 반사를 한다
  if (mirrors.size() != 1) return;
  const editor::MirrorPlane& p = mirrors[0];
  CHECK(near(p.point.x, 11, 1e-9));
  CHECK(near(p.point.y, 2, 1e-9));
  CHECK(near(p.point.z, -3, 1e-9));
  CHECK(near(p.normal.z, 1, 1e-9));  // X로 90도: +Y가 +Z로
  CHECK(near(std::abs(p.half_u.x), 2, 1e-9));
  CHECK(near(std::abs(p.half_v.y), 1, 1e-9));
  CHECK(near(p.radius, std::sqrt(4.0 + 1.0), 1e-9));
  const Json info = f.run("render.info");
  CHECK(info["reflections"]["mirrors"].as_num() == 1);
  // 숨긴 노드는 빼고
  CHECK(editor::scene_mirrors(f.ed.scene(), {}, [](editor::NodeId) { return false; }).empty());
}
