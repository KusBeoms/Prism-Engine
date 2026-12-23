// C4b 후처리 구역 (221): post_volume 노드를 만들고, 값은 scene.set으로 바꾸고, post.at·render.info가 카메라 자리에서
// 먹는 구역과 섞은 값을 알린다. 섞기는 상자 안 1, 밖 blend 미터에서 0, 우선순위가 높은 구역이 나중에 덮는다.
#include <cmath>
#include <cstdio>
#include <string>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/post_volumes.hpp"
#include "prism/kernel/kernel.hpp"

using prism::DVec3;
using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
using prism::editor::NodeId;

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
  NodeId volume(DVec3 p, const std::string& values) {
    char buf[128];
    std::snprintf(buf, sizeof buf, R"({"shape":"post_volume","position":[%g,%g,%g]})", p.x, p.y, p.z);
    const NodeId id = NodeId(run("scene.create", buf)["id"].as_num());
    run("scene.set", "{\"ids\":[" + std::to_string(id) + "],\"component\":\"post_volume\",\"value\":" + values + "}");
    return id;
  }
  Json at(DVec3 p) {
    char buf[128];
    std::snprintf(buf, sizeof buf, R"({"point":[%g,%g,%g]})", p.x, p.y, p.z);
    return run("post.at", buf);
  }
};

}  // namespace

TEST_CASE("후처리 구역 (221): 상자 안에서 바꾸고, 밖으로 섞이는 거리만큼 이어지고, 멀면 장면 값") {
  Fx f;
  const NodeId v = f.volume({0, 0, 0}, R"({"size":[10,10,10],"blend":4,"set_saturation":true,"saturation":0,"set_vignette":true,"vignette":0.8})");
  CHECK(v != 0);
  CHECK(f.last_error.empty());
  CHECK(f.ed.scene().get(v)->name == "후처리 구역");
  // 안: 다 먹는다
  Json r = f.at({1, 1, 1});
  CHECK(r["active"].size() == 1);
  CHECK(near(r["active"][0].num("weight", 0), 1));
  CHECK(near(r["grade"].num("saturation", -1), 0));
  CHECK(near(r["grade"].num("vignette", -1), 0.8));
  // 상자 면에서 2 m 밖: 절반
  r = f.at({7, 0, 0});
  CHECK(near(r["active"][0].num("weight", 0), 0.5));
  CHECK(near(r["grade"].num("saturation", -1), 0.5));
  // 멀리: 없음, 장면 값
  r = f.at({50, 0, 0});
  CHECK(r["active"].size() == 0);
  CHECK(near(r["grade"].num("saturation", -1), 1));
  CHECK(near(r["grade"].num("vignette", -1), 0));
  // 켜지 않은 값(대비)은 그대로
  CHECK(near(f.at({0, 0, 0})["grade"].num("contrast", -1), 1));
  // 노드를 옮기고 키우면 상자도 따라간다
  f.run("scene.set", "{\"ids\":[" + std::to_string(v) + "],\"component\":\"transform\",\"key\":\"scale\",\"value\":[3,1,1]}");
  CHECK(f.at({16, 0, 0})["active"].size() == 1);
  // 숨기거나 끄면 안 먹는다
  f.run("scene.set", "{\"ids\":[" + std::to_string(v) + "],\"component\":\"post_volume\",\"key\":\"enabled\",\"value\":false}");
  CHECK(f.at({0, 0, 0})["active"].size() == 0);
  f.run("edit.undo");
  CHECK(f.at({0, 0, 0})["active"].size() == 1);
}

TEST_CASE("후처리 구역: 우선순위가 높은 것이 나중에 덮고, unbound는 어디서나, 틀린 값은 막는다") {
  Fx f;
  f.run("render.settings", R"({"grade_contrast":1.2,"bloom":0.1})");
  const NodeId low = f.volume({0, 0, 0}, R"({"priority":0,"set_contrast":true,"contrast":0.6,"set_bloom":true,"bloom":0.5})");
  const NodeId high = f.volume({0, 0, 0}, R"({"priority":5,"set_contrast":true,"contrast":1.8,"weight":0.5})");
  Json r = f.at({0, 0, 0});
  CHECK(r["active"].size() == 2);
  CHECK(NodeId(r["active"][0].num("id", 0)) == low);
  CHECK(NodeId(r["active"][1].num("id", 0)) == high);
  // 0.6에서 1.8로 절반: 1.2
  CHECK(near(r["grade"].num("contrast", 0), 1.2));
  CHECK(near(r["grade"].num("bloom", 0), 0.5));
  // 밖에서는 장면 값
  r = f.at({100, 0, 0});
  CHECK(near(r["grade"].num("contrast", 0), 1.2));
  CHECK(near(r["grade"].num("bloom", 0), 0.1));
  // unbound: 어디서나
  const NodeId all = f.volume({0, 0, 0}, R"({"unbound":true,"set_temperature":true,"temperature":0.7,"set_tint":true,"tint":[1,0.5,0.5]})");
  r = f.at({5000, 0, 0});
  CHECK(r["active"].size() == 1);
  CHECK(NodeId(r["active"][0].num("id", 0)) == all);
  CHECK(near(r["grade"].num("temperature", 0), 0.7));
  CHECK(near(r["grade"]["tint"][1].as_num(), 0.5));
  // 스키마: 범위 밖은 막는다
  f.run("scene.set", "{\"ids\":[" + std::to_string(all) + "],\"component\":\"post_volume\",\"key\":\"saturation\",\"value\":5}");
  CHECK(!f.last_error.empty());
  // render.info에도 지금 카메라 자리의 값이 있다
  f.ed.view_eye = {0, 0, 0};
  const Json info = f.run("render.info");
  CHECK(info["post"]["active"].size() == 3);
  CHECK(near(info["post"].num("volumes", 0), 3));
}

TEST_CASE("색 보정 장면 값은 render.settings로 고치고 범위를 지킨다") {
  Fx f;
  f.run("render.settings", R"({"grade_saturation":1.5,"grade_temperature":-0.5,"grade_tint":[1,0.9,0.8],"vignette":0.3})");
  CHECK(f.last_error.empty());
  const auto s = f.ed.render_settings();
  CHECK(near(s.grade_saturation, 1.5));
  CHECK(near(s.grade_temperature, -0.5));
  CHECK(near(s.grade_tint[2], 0.8));
  CHECK(near(s.vignette, 0.3));
  f.run("render.settings", R"({"vignette":2})");
  CHECK(!f.last_error.empty());
  f.run("render.settings", R"({"grade_contrast":0.1})");
  CHECK(!f.last_error.empty());
  // 직접 함수: 블렌드 거리 0이면 상자 밖은 0
  prism::editor::PostVolume v;
  v.blend = 0;
  CHECK(prism::editor::post_volume_weight(v, {5.1, 0, 0}) == 0);
  CHECK(prism::editor::post_volume_weight(v, {4.9, 0, 0}) == 1);
}

TEST_CASE("레이트레이싱 설정 (C6): render.settings로 켜고 되돌리고, 품질 web·low는 끄고, render.info가 알린다") {
  using prism::gfx::RenderMode;
  Fx f;
  CHECK(f.ed.render_settings().mode == RenderMode::Raster);
  f.run("render.settings", R"({"mode":"path_tracing","rt_ao_rays":4,"rt_sun_angle":1.5,"path_bounces":5})");
  CHECK(f.last_error.empty());
  auto s = f.ed.render_settings();
  CHECK(s.mode == RenderMode::PathTraced);
  CHECK(s.rt_reflections && s.rt_ao && s.rt_gi && s.rt_hardware);
  CHECK(s.rt_ao_rays == 4 && near(s.rt_sun_angle, 1.5) && s.path_bounces == 5);
  // 품질 단계: high는 그대로, web·low는 래스터로 내린다
  CHECK(prism::gfx::effective(s, prism::gfx::quality_profile("high")).mode == RenderMode::PathTraced);
  CHECK(prism::gfx::effective(s, prism::gfx::quality_profile("web")).mode == RenderMode::Raster);
  CHECK(prism::gfx::effective(s, prism::gfx::quality_profile("low")).mode == RenderMode::Raster);
  // 범위 밖·모르는 방식·예전 첫 레이트레이싱 칸은 거절
  f.run("render.settings", R"({"rt_ao_rays":40})");
  CHECK(!f.last_error.empty());
  f.run("render.settings", R"({"path_bounces":0})");
  CHECK(!f.last_error.empty());
  f.run("render.settings", R"({"mode":"hybrid"})");
  CHECK(!f.last_error.empty());
  f.run("render.settings", R"({"rt_pixel_gi":false})");
  CHECK(!f.last_error.empty());
  f.run("render.settings", R"({"mode":"raytracing"})");
  CHECK(f.last_error.empty());
  // 픽셀 GI (C6b): 해상도·쌓기 범위
  f.run("render.settings", R"({"rt_gi_resolution":0.25,"rt_gi_history":8})");
  CHECK(f.last_error.empty());
  CHECK(near(f.ed.render_settings().rt_gi_resolution, 0.25) && f.ed.render_settings().rt_gi_history == 8);
  f.run("render.settings", R"({"rt_gi_resolution":2})");
  CHECK(!f.last_error.empty());
  // 하드웨어 광선은 끌 수 있고, 되돌리기 하나로 돌아온다
  f.run("render.settings", R"({"rt_hardware":false})");
  CHECK(f.last_error.empty());
  CHECK(!f.ed.render_settings().rt_hardware);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().rt_hardware);
  // render.info: 설정과 rt 상태 칸
  const Json info = f.run("render.info");
  CHECK(info["settings"].str("mode") == "raytracing");
  CHECK(info["rt"].is_obj());
  CHECK(info["rt"].has("hardware") && info["rt"].has("hardware_supported"));
  CHECK(info["rt"].has("triangles") && info["rt"].has("path_samples"));
  // 되돌리기 (에디터와 MCP가 같은 기록을 쓴다)
  f.run("edit.undo");
  CHECK(near(f.ed.render_settings().rt_gi_resolution, 0.5) && f.ed.render_settings().mode == RenderMode::RayTraced);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().mode == RenderMode::PathTraced);
  f.run("edit.redo");
  CHECK(f.ed.render_settings().mode == RenderMode::RayTraced);
}

TEST_CASE("그리기 방식 (render.mode): 세 방식을 고르고, 품질 단계가 막으면 active와 이유를 알리고, 되돌린다") {
  using prism::gfx::RenderMode;
  Fx f;
  Json r = f.run("render.mode");  // 읽기만
  CHECK(r.str("mode") == "raster");
  CHECK(r.str("active") == "raster");
  CHECK(!r.has("reason"));
  r = f.run("render.mode", R"({"mode":"raytracing"})");
  CHECK(f.last_error.empty());
  CHECK(f.ed.render_settings().mode == RenderMode::RayTraced);
  CHECK(r.str("mode") == "raytracing");
  r = f.run("render.mode", R"({"mode":"path_tracing"})");
  CHECK(f.ed.render_settings().mode == RenderMode::PathTraced);
  // web 품질에서는 레이트레이싱이 꺼진다: 고른 값은 남고 active만 raster
  f.run("render.quality", R"({"profile":"web"})");
  r = f.run("render.mode");
  CHECK(r.str("mode") == "path_tracing");
  CHECK(r.str("active") == "raster");
  CHECK(r.has("reason"));
  f.run("render.quality", R"({"profile":"high"})");
  CHECK(f.run("render.mode").str("active") == "path_tracing");
  // 모르는 방식은 거절, 되돌리기는 한 단계씩
  f.run("render.mode", R"({"mode":"rt_v1"})");
  CHECK(!f.last_error.empty());
  f.run("edit.undo");
  CHECK(f.ed.render_settings().mode == RenderMode::RayTraced);
  f.run("edit.undo");
  CHECK(f.ed.render_settings().mode == RenderMode::Raster);
  // C++ 쪽 이름 바꾸기
  RenderMode m = RenderMode::Raster;
  CHECK(prism::gfx::parse_render_mode("path_tracing", m));
  CHECK(m == RenderMode::PathTraced);
  CHECK(!prism::gfx::parse_render_mode("nope", m));
  CHECK(prism::gfx::render_mode_name(RenderMode::RayTraced) == "raytracing");
  // 형식 이전 씬 값(raytracing·path_trace 켬끔)도 읽는다
  f.run("render.put", R"({"scene":")" + f.ed.active_scene() + R"(","render":{"raytracing":true,"path_trace":true}})");
  CHECK(f.ed.render_settings().mode == RenderMode::PathTraced);
}
