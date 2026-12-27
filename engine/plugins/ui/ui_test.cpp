// ui 플러그인 검사: 화면 목록 명령, 되돌리기(에디터와 MCP가 같은 기록), 토픽 묶음, 상태 값.
#include <filesystem>
#include <fstream>
#include <iterator>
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

TEST_CASE("ui: 터치 조작 화면") {
  Fixture f;
  f.run("ui.screen.add", R"({"name":"touch","kind":"touch"})");
  const std::string html = f.run("ui.file.get", R"({"name":"touch","path":"index.html"})").stringify();
  CHECK(html.find("data-stick=") != std::string::npos);
  CHECK(html.find("<script") == std::string::npos);  // 속성만 있다
  f.run("edit.undo");
  CHECK_EQ(f.count(), size_t(0));
}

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

TEST_CASE("ui: 화면 파일 — 처음 파일, 쓰기·읽기·되돌리기, TS를 바꾼 JS") {
  Fixture f;
  f.run("ui.screen.add", R"({"name":"hud"})");
  Json files = f.run("ui.file.list", R"({"name":"hud"})")["files"];
  CHECK_EQ(files.size(), size_t(4));  // index.html, style.css, app.ts, app.js
  CHECK(f.run("ui.file.get", R"({"name":"hud","path":"index.html"})").str("text").find("style.css") != std::string::npos);
  f.run("ui.file.set", R"({"name":"hud","path":"style.css","text":"body{color:red}"})");
  CHECK_EQ(f.run("ui.file.get", R"({"name":"hud","path":"style.css"})").str("text"), std::string("body{color:red}"));
  f.run("edit.undo");
  CHECK(f.run("ui.file.get", R"({"name":"hud","path":"style.css"})").str("text").find("transparent") != std::string::npos);
  f.run("edit.redo");
  CHECK_EQ(f.run("ui.file.get", R"({"name":"hud","path":"style.css"})").str("text"), std::string("body{color:red}"));
  // 새 파일, 같은 글은 바뀜 아님
  CHECK(f.run("ui.file.set", R"({"name":"hud","path":"parts/menu.html","text":"<p>메뉴</p>"})")["changed"].as_bool());
  CHECK(!f.run("ui.file.set", R"({"name":"hud","path":"parts/menu.html","text":"<p>메뉴</p>"})")["changed"].as_bool());
  // 경로·종류 막기
  std::string e;
  f.run("ui.file.set", R"({"name":"hud","path":"../x.html","text":""})", "editor", &e);
  CHECK(!e.empty());
  f.run("ui.file.set", R"({"name":"hud","path":"a.exe","text":""})", "editor", &e);
  CHECK(!e.empty());
  // compiled: 짝 .ts가 있는 .js만, 기록에 안 남는다
  const size_t before = f.ed.history().size();
  f.run("ui.file.compiled", R"({"name":"hud","path":"app.js","text":"// js"})", "editor", &e);
  CHECK(e.empty());
  CHECK_EQ(f.ed.history().size(), before);
  f.run("ui.file.compiled", R"({"name":"hud","path":"other.js","text":""})", "editor", &e);
  CHECK(!e.empty());
  // 파일이 바뀌면 앱이 다시 읽게 changed를 단다
  f.screen_msgs.clear();
  f.run("ui.file.set", R"({"name":"hud","path":"style.css","text":"body{}"})");
  f.kernel.frame();
  CHECK(!f.screen_msgs.empty() && f.screen_msgs.back().find("\"changed\":true") != std::string::npos);
  // template:false는 빈 화면
  f.run("ui.screen.add", R"({"name":"blank","template":false})");
  CHECK_EQ(f.run("ui.file.list", R"({"name":"blank"})")["files"].size(), size_t(0));
}

TEST_CASE("ui: 화면 폴더에 쓰고 다시 읽는다") {
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / "prism_ui_root_test";
  fs::remove_all(dir);
  {
    Fixture f;
    f.run("ui.screen.add", R"({"name":"hud"})");
    f.run("ui.root.set", (R"({"path":")" + dir.generic_string() + R"(","load":false})").c_str());
    CHECK(fs::exists(dir / "screens.json"));
    CHECK(fs::exists(dir / "hud" / "index.html"));
    f.run("ui.file.set", R"({"name":"hud","path":"style.css","text":"p{}"})");
    std::ifstream in(dir / "hud" / "style.css");
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK_EQ(text, std::string("p{}"));
  }
  {
    Fixture f;
    Json r = f.run("ui.root.set", (R"({"path":")" + dir.generic_string() + R"("})").c_str());
    CHECK(r["loaded"].as_bool());
    CHECK_EQ(f.count(), size_t(1));
    CHECK_EQ(f.run("ui.file.get", R"({"name":"hud","path":"style.css"})").str("text"), std::string("p{}"));
    CHECK_EQ(f.run("ui.root.get").str("path"), dir.generic_string());
  }
  fs::remove_all(dir);
}

TEST_CASE("ui: 미리보기 그림 요청 → 에디터가 넣음 → 받기") {
  Fixture f;
  f.run("ui.screen.add", R"({"name":"hud"})");
  std::string e;
  f.run("ui.preview.get", R"({"name":"hud"})", "mcp", &e);
  CHECK(!e.empty());  // 요청 전
  const Json req = f.run("ui.preview.capture", R"({"name":"hud","width":640,"height":360})", "mcp");
  CHECK(!f.run("ui.preview.get", R"({"name":"hud"})")["ready"].as_bool());
  Json pending = f.run("ui.preview.pending")["requests"];
  CHECK_EQ(pending.size(), size_t(1));
  CHECK_EQ(pending[0]["width"].as_num(), 640.0);
  f.run("ui.preview.put", R"({"id":1,"data":"not-png"})", "editor", &e);
  CHECK(!e.empty());
  const std::string put = R"({"id":)" + std::to_string(int(req["id"].as_num())) + R"(,"data":"iVBORw0KGgoAAAA"})";
  f.run("ui.preview.put", put.c_str());
  const Json got = f.run("ui.preview.get", R"({"name":"hud"})", "mcp");
  CHECK(got["ready"].as_bool());
  CHECK_EQ(got.str("mimeType"), std::string("image/png"));
  CHECK_EQ(f.run("ui.preview.pending")["requests"].size(), size_t(0));
}
