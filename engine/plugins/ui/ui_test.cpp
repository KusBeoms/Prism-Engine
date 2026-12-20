// ui 플러그인 검사: 화면 목록 명령, 되돌리기(에디터와 MCP가 같은 기록), 토픽 묶음, 상태 값.
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;

namespace {

struct Fixture {
  Kernel kernel;
  Editor ed{kernel};
  std::vector<std::string> screen_msgs, state_msgs;
  Fixture() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string error;
    kernel.plugins().add_builtin(&error);
    kernel.plugins().start(&error);
    auto grab = [](void* user, const void* msg, uint32_t size) {
      static_cast<std::vector<std::string>*>(user)->emplace_back(static_cast<const char*>(msg), size);
    };
    kernel.bus().subscribe(kernel.bus().topic("ui.screen"), grab, &screen_msgs);
    kernel.bus().subscribe(kernel.bus().topic("ui.state"), grab, &state_msgs);
  }
  Json run(const char* name, const char* args = "{}", const char* origin = "editor", std::string* error = nullptr) {
    std::string e;
    Json r = ed.run(name, Json::parse(args), origin, &e);
    if (error) *error = e;
    return r;
  }
  size_t count() { return run("ui.screen.list")["screens"].size(); }
};

}  // namespace

TEST_CASE("ui: 화면 더하기·보이기·빼기와 되돌리기") {
  Fixture f;
  CHECK_EQ(f.count(), size_t(0));
  f.run("ui.screen.add", R"({"name":"hud"})");
  Json list = f.run("ui.screen.list");
  CHECK_EQ(list["screens"].size(), size_t(1));
  CHECK_EQ(list["screens"][0].str("entry"), std::string("index.html"));
  CHECK(list["screens"][0]["visible"].as_bool());
  f.run("ui.screen.show", R"({"name":"hud","visible":false})");
  CHECK(!f.run("ui.screen.list")["screens"][0]["visible"].as_bool());
  f.run("edit.undo");  // 숨기기를 되돌린다
  CHECK(f.run("ui.screen.list")["screens"][0]["visible"].as_bool());
  f.run("edit.undo");  // 더하기를 되돌린다
  CHECK_EQ(f.count(), size_t(0));
  f.run("edit.redo");
  CHECK_EQ(f.count(), size_t(1));
  // MCP가 한 것도 같은 기록
  f.run("ui.screen.add", R"({"name":"main-menu","entry":"menu/index.html","visible":false})", "mcp");
  CHECK_EQ(f.count(), size_t(2));
  f.run("edit.undo");
  CHECK_EQ(f.count(), size_t(1));
  f.run("ui.screen.remove", R"({"name":"hud"})");
  CHECK_EQ(f.count(), size_t(0));
}

TEST_CASE("ui: 잘못된 이름과 화면 폴더 밖 경로는 막는다") {
  Fixture f;
  std::string error;
  f.run("ui.screen.add", R"({"name":"HUD"})", "editor", &error);
  CHECK(!error.empty());
  for (const char* entry : {"../secret.html", "/etc/passwd", "a/../../b.html", "C:/x.html", "a\\b.html"}) {
    error.clear();
    f.run("ui.screen.add", (std::string(R"({"name":"x","entry":)") + Json(entry).stringify() + "}").c_str(), "editor", &error);
    CHECK(!error.empty());
  }
  error.clear();
  f.run("ui.screen.add", R"({"name":"x"})");
  f.run("ui.screen.add", R"({"name":"x"})", "editor", &error);
  CHECK(!error.empty());  // 같은 이름
  CHECK_EQ(f.count(), size_t(1));
}

TEST_CASE("ui: 토픽은 명령이 불릴 때 쌓이고 프레임 끝에 한 번에 간다") {
  Fixture f;
  f.run("ui.screen.add", R"({"name":"hud"})");
  f.run("ui.state.set", R"({"key":"score","value":3})");
  f.run("ui.state.set", R"({"key":"hp","value":{"now":80,"max":100}})");
  CHECK(f.screen_msgs.empty());  // 아직 전달 전
  f.kernel.frame();
  CHECK_EQ(f.screen_msgs.size(), size_t(1));
  CHECK(f.screen_msgs[0].find("\"visible\":true") != std::string::npos);
  CHECK_EQ(f.state_msgs.size(), size_t(2));
  CHECK(f.state_msgs[0].find("\"score\"") != std::string::npos);
  f.run("ui.screen.remove", R"({"name":"hud"})");
  f.kernel.frame();
  CHECK(f.screen_msgs.back().find("\"removed\":true") != std::string::npos);
  // 상태 값 읽기
  CHECK_EQ(f.run("ui.state.get", R"({"key":"score"})")["value"].as_num(), 3.0);
  CHECK_EQ(f.run("ui.state.get")["values"]["hp"]["max"].as_num(), 100.0);
}
