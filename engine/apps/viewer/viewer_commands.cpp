#include "viewer_commands.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "editor_view.hpp"
#include "prism/city/json.hpp"

namespace prism::viewer {
namespace {

using city::Json;

std::string num(double v) {
  if (!std::isfinite(v)) return "0";
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.6g", v);
  return buf;
}

std::string camera_json(const ui::ViewCamera& o) {
  return "{\"yaw\":" + num(o.yaw) + ",\"pitch\":" + num(o.pitch) + ",\"distance\":" + num(o.distance) +
         ",\"target\":[" + num(o.target.x) + "," + num(o.target.y) + "," + num(o.target.z) + "],\"fov\":" +
         num(o.fov_deg) + "}";
}

int32_t camera_get(void* user, const char*, PrismCommandCtx* ctx) {
  auto* s = static_cast<ViewerState*>(user);
  detail::command_result(ctx, camera_json(s->orbit).c_str());
  return 0;
}

int32_t camera_set(void* user, const char* args, PrismCommandCtx* ctx) {
  auto* s = static_cast<ViewerState*>(user);
  Json a;
  const char* text = args && *args ? args : "{}";
  if (!Json::valid(text) || !(a = Json::parse(text)).is_obj()) {
    detail::command_error(ctx, "인자가 JSON 객체가 아님");
    return 1;
  }
  ui::ViewCamera o = s->orbit;
  auto number = [&](const char* key, double lo, double hi, double& out) -> bool {
    const Json& v = a[key];
    if (v.is_null()) return true;
    if (!v.is_num() || !std::isfinite(v.as_num())) {
      detail::command_error(ctx, (std::string(key) + ": 숫자가 아님").c_str());
      return false;
    }
    out = std::clamp(v.as_num(), lo, hi);
    return true;
  };
  double fov = o.fov_deg;
  if (!number("yaw", -3600, 3600, o.yaw) || !number("pitch", -89, 89, o.pitch) ||
      !number("distance", ui::ViewCamera::kMinDistance, 3000, o.distance) || !number("fov", 10, 120, fov))
    return 1;
  o.yaw = std::fmod(std::fmod(o.yaw, 360.0) + 360.0, 360.0);
  o.fov_deg = float(fov);
  const Json& t = a["target"];
  if (!t.is_null()) {
    if (!t.is_arr() || t.arr().size() != 3 || !t.arr()[0].is_num() || !t.arr()[1].is_num() || !t.arr()[2].is_num()) {
      detail::command_error(ctx, "target: 숫자 3개 배열이어야 함");
      return 1;
    }
    o.target = {t.arr()[0].as_num(), t.arr()[1].as_num(), t.arr()[2].as_num()};
  }
  // 눈 자리: 눈에서 목표를 보도록 방위·올려본 각·거리를 다시 잰다 (실내처럼 눈높이에서 찍을 때)
  const Json& e = a["eye"];
  if (!e.is_null()) {
    if (!e.is_arr() || e.arr().size() != 3 || !e.arr()[0].is_num() || !e.arr()[1].is_num() || !e.arr()[2].is_num()) {
      detail::command_error(ctx, "eye: 숫자 3개 배열이어야 함");
      return 1;
    }
    const DVec3 eye{e.arr()[0].as_num(), e.arr()[1].as_num(), e.arr()[2].as_num()};
    const DVec3 d = eye - o.target;
    const double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (len < 1e-6) {
      detail::command_error(ctx, "eye: 목표와 같은 자리");
      return 1;
    }
    o.yaw = std::fmod(std::atan2(d.x, d.z) / xf::kDeg + 360.0, 360.0);
    o.pitch = std::clamp(std::asin(std::clamp(d.y / len, -1.0, 1.0)) / xf::kDeg, -89.0, 89.0);
    if (len < ui::ViewCamera::kMinDistance) {  // 너무 가까우면 목표를 눈에서 최소 거리로 민다
      const DVec3 fwd = o.forward();
      o.target = eye + fwd * ui::ViewCamera::kMinDistance;
      o.distance = ui::ViewCamera::kMinDistance;
    } else {
      o.distance = std::min(len, 3000.0);
    }
  }
  s->orbit = o;
  detail::command_result(ctx, camera_json(o).c_str());
  return 0;
}

int32_t camera_reset(void* user, const char*, PrismCommandCtx* ctx) {
  auto* s = static_cast<ViewerState*>(user);
  s->orbit = ui::ViewCamera{};
  detail::command_result(ctx, camera_json(s->orbit).c_str());
  return 0;
}

int32_t stats(void* user, const char*, PrismCommandCtx* ctx) {
  auto* s = static_cast<ViewerState*>(user);
  std::string out = "{\"backend\":" + json_quote(s->backend) + ",\"adapter\":" + json_quote(s->adapter) +
                    ",\"hardware_rays\":" + (s->hardware_rays ? "true" : "false") +
                    ",\"width\":" + std::to_string(s->width) + ",\"height\":" + std::to_string(s->height) +
                    ",\"frames\":" + std::to_string(s->frames);
  if (s->city) {
    const auto& m = s->city->mesh();
    out += ",\"triangles\":" + std::to_string(m.triangles.size() / 3) + ",\"buildings\":" +
           std::to_string(m.buildings) + ",\"props\":" + std::to_string(m.props) + ",\"trees\":" +
           std::to_string(m.trees);
  }
  out += ",\"ui_font\":" + json_quote(s->view ? s->view->font() : "") + ",\"missing_glyphs\":" +
         json_quote(s->view ? s->view->missing_glyphs() : "") + "}";
  detail::command_result(ctx, out.c_str());
  return 0;
}

const char* kStats =
    "{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false,\"x-readonly\":true,"
    "\"x-result\":{\"type\":\"object\",\"properties\":{"
    "\"backend\":{\"type\":\"string\",\"title\":\"그래픽 방식\"},"
    "\"adapter\":{\"type\":\"string\",\"title\":\"그래픽 장치\"},"
    "\"hardware_rays\":{\"type\":\"boolean\",\"title\":\"하드웨어 광선 추적\",\"description\":\"장치가 받으면 참. 거짓이면 레이트레이싱을 소프트웨어로 계산한다\"},"
    "\"width\":{\"type\":\"integer\",\"title\":\"가로(픽셀)\"},"
    "\"height\":{\"type\":\"integer\",\"title\":\"세로(픽셀)\"},"
    "\"frames\":{\"type\":\"integer\",\"title\":\"그린 프레임\"},"
    "\"triangles\":{\"type\":\"integer\",\"title\":\"도시 삼각형\"},"
    "\"buildings\":{\"type\":\"integer\",\"title\":\"건물\"},"
    "\"props\":{\"type\":\"integer\",\"title\":\"소품\"},"
    "\"trees\":{\"type\":\"integer\",\"title\":\"나무\"},"
    "\"ui_font\":{\"type\":\"string\",\"title\":\"3D 뷰 글꼴\",\"description\":\"비어 있으면 영문만 있는 기본 글꼴\"},"
    "\"missing_glyphs\":{\"type\":\"string\",\"title\":\"글꼴에 없는 글자\",\"description\":\"쓰려고 했지만 글꼴에 없어 ?로 보인 글자들\"}"
    "}}}";
// "x-undo": 에디터가 부르기 전에 read 결과를 받아 두고, 되돌릴 때 write로 다시 쓴다(editor/native-bridge.ts).
const char* kCameraGet =
    R"J({"type":"object","properties":{},"additionalProperties":false,"x-readonly":true,"x-result":{"type":"object","properties":{
      "yaw":{"type":"number","title":"방위각(도)"},"pitch":{"type":"number","title":"올려본 각(도)"},"distance":{"type":"number","title":"거리(m)"},
      "target":{"type":"array","title":"바라보는 점(m)","items":{"type":"number"}},"fov":{"type":"number","title":"화각(도)"}}}})J";
const char* kReset =
    "{\"type\":\"object\",\"properties\":{},\"additionalProperties\":false,"
    "\"x-ui\":\"none\",\"x-ui-why\":\"TS 에디터·게임 코드용 뷰어 카메라. 에디터는 3D 뷰에서 카메라를 직접 움직인다\","
    "\"x-undo\":{\"read\":\"viewer.camera.get\",\"write\":\"viewer.camera.set\"}}";
const char* kCameraSet =
    "{\"type\":\"object\",\"additionalProperties\":false,"
    "\"x-ui\":\"none\",\"x-ui-why\":\"TS 에디터·게임 코드용 뷰어 카메라. 에디터는 3D 뷰에서 카메라를 직접 움직인다\","
    "\"x-undo\":{\"read\":\"viewer.camera.get\",\"write\":\"viewer.camera.set\"},\"properties\":{"
    "\"yaw\":{\"type\":\"number\",\"title\":\"방위각(도)\",\"description\":\"+z에서 +x 쪽으로 돈 각도\"},"
    "\"pitch\":{\"type\":\"number\",\"title\":\"올려본 각(도)\",\"minimum\":-89,\"maximum\":89},"
    "\"distance\":{\"type\":\"number\",\"title\":\"거리(m)\",\"minimum\":0.5,\"maximum\":3000},"
    "\"eye\":{\"type\":\"array\",\"title\":\"눈 자리(m, 도시 기준). 주면 눈에서 target을 보도록 방위·각·거리를 잰다\","
    "\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
    "\"target\":{\"type\":\"array\",\"title\":\"바라보는 점(m, 도시 기준)\",\"items\":{\"type\":\"number\"},"
    "\"minItems\":3,\"maxItems\":3},"
    "\"fov\":{\"type\":\"number\",\"title\":\"화각(도)\",\"minimum\":10,\"maximum\":120}}}";

}  // namespace

void register_commands(Kernel& kernel, ViewerState& state) {
  const char* plugin = "prism.viewer";
  kernel.commands().add({"viewer.camera.get", "뷰어 카메라 상태(방위각, 올려본 각, 거리, 바라보는 점, 화각)",
                         kCameraGet, camera_get, &state},
                        plugin);
  kernel.commands().add({"viewer.camera.set", "뷰어 카메라를 바꾼다. 준 값만 바뀐다", kCameraSet, camera_set, &state},
                        plugin);
  kernel.commands().add({"viewer.camera.reset", "뷰어 카메라를 처음 자리로", kReset, camera_reset, &state}, plugin);
  kernel.commands().add({"viewer.stats", "뷰어 상태(백엔드, 장치, 하드웨어 광선 지원, 크기, 그린 프레임 수, 도시 삼각형·건물·소품·나무 수, 3D 뷰 글꼴과 글꼴에 없는 글자)",
                         kStats, stats, &state},
                        plugin);
}

}  // namespace prism::viewer
