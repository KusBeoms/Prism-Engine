// 뷰어 명령 검사: GPU 없이 커널과 C API(prism_command_call)로 부른다.
// TS 에디터와 MCP가 쓰는 길(웹은 WASM 내보내기)과 같은 입구다.
#include <cmath>
#include <cstring>
#include <string>

#include "check.hpp"
#include "prism/city/json.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

using prism::city::Json;

namespace {

Json call(const char* name, const char* args) {
  char* out = prism_command_call(name, args);
  std::string text = out ? out : "";
  prism_string_free(out);
  CHECK(Json::valid(text));
  return Json::valid(text) ? Json::parse(text) : Json();
}

double num(const Json& j, const char* key) { return j[key].is_num() ? j[key].as_num() : -1e300; }

}  // namespace

TEST_CASE("뷰어 명령: 목록과 읽기 전용 표시") {
  prism::Kernel kernel;
  prism::viewer::ViewerState state;
  prism::viewer::register_commands(kernel, state);
  for (const char* name : {"viewer.camera.get", "viewer.camera.set", "viewer.camera.reset", "viewer.stats"})
    CHECK(kernel.commands().has(name));
  char* list = prism_command_list();
  std::string text = list ? list : "";
  prism_string_free(list);
  CHECK(text.find("viewer_camera_set") != std::string::npos);
  CHECK(text.find("x-readonly") != std::string::npos);
}

TEST_CASE("뷰어 명령: 카메라 읽기·바꾸기·되돌리기") {
  prism::Kernel kernel;
  prism::viewer::ViewerState state;
  prism::viewer::register_commands(kernel, state);

  Json got = call("viewer.camera.get", "{}");
  CHECK(got.flag("ok", false));
  CHECK(num(got["result"], "distance") > 300 && num(got["result"], "distance") < 400);

  Json set = call("viewer.camera.set", "{\"yaw\":-90,\"pitch\":120,\"distance\":0.1,\"target\":[1,2,3],\"fov\":70}");
  CHECK(set.flag("ok", false));
  CHECK_EQ(state.orbit.yaw, 270.0);      // 0~360으로 감는다
  CHECK_EQ(state.orbit.pitch, 89.0);     // 범위로 묶는다
  CHECK_EQ(state.orbit.distance, 0.5);   // 가장 가까운 거리
  CHECK_EQ(state.orbit.target.y, 2.0);
  CHECK_EQ(double(state.orbit.fov_deg), 70.0);

  // 준 값만 바뀐다
  call("viewer.camera.set", "{\"distance\":800}");
  CHECK_EQ(state.orbit.distance, 800.0);
  CHECK_EQ(state.orbit.yaw, 270.0);

  // 눈 자리: 눈높이에서 목표를 본다 (실내 사진). 내려다보지 않고 올려다볼 수도 있다
  call("viewer.camera.set", "{\"target\":[0,2,-4],\"eye\":[0,1.5,0]}");
  CHECK(std::fabs(state.orbit.pitch - (-7.125)) < 0.01);  // asin(-0.5 / √16.25)
  CHECK(std::fabs(state.orbit.yaw - 0.0) < 1e-9);
  CHECK(std::fabs(state.orbit.distance - std::sqrt(16.25)) < 1e-9);
  CHECK(std::fabs(state.orbit.eye().y - 1.5) < 1e-9);
  CHECK(std::fabs(state.orbit.eye().z - 0.0) < 1e-9);

  Json reset = call("viewer.camera.reset", "{}");
  CHECK(reset.flag("ok", false));
  CHECK_EQ(state.orbit.yaw, prism::ui::ViewCamera{}.yaw);
}

TEST_CASE("뷰어 명령: 잘못된 인자는 오류로, 상태는 그대로") {
  prism::Kernel kernel;
  prism::viewer::ViewerState state;
  prism::viewer::register_commands(kernel, state);
  const double before = state.orbit.distance;
  for (const char* bad : {"{\"distance\":\"멀리\"}", "{\"target\":[1,2]}", "[1,2,3]", "{\"yaw\":", "not json"}) {
    Json r = call("viewer.camera.set", bad);
    CHECK(!r.flag("ok", true));
    CHECK(r["error"].is_str());
  }
  CHECK_EQ(state.orbit.distance, before);
}

TEST_CASE("뷰어 명령: 상태 보고") {
  prism::Kernel kernel;
  prism::viewer::ViewerState state;
  state.backend = "test";
  state.width = 640;
  state.height = 360;
  state.frames = 7;
  prism::viewer::register_commands(kernel, state);
  Json r = call("viewer.stats", "{}");
  CHECK(r.flag("ok", false));
  CHECK_EQ(r["result"].str("backend"), std::string("test"));
  CHECK(!r["result"].flag("hardware_rays", true));
  CHECK_EQ(num(r["result"], "frames"), 7.0);
  CHECK_EQ(num(r["result"], "width"), 640.0);
  // 화면이 없으면 글꼴 칸은 비어 있다
  CHECK_EQ(r["result"].str("ui_font", "없음"), std::string(""));
  CHECK_EQ(r["result"].str("missing_glyphs", "없음"), std::string(""));
}
