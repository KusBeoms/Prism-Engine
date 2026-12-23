// game 플러그인 검사: 설정 바꾸기·되돌리기·틀린 값, 프로젝트 파일에 저장, 내보내기 부탁.
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "check.hpp"
#include "prism/editor/editor.hpp"
#include "prism/image/image.hpp"
#include "prism/image/zip.hpp"
#include "prism/kernel/kernel.hpp"

using prism::Kernel;
using prism::editor::Editor;
using prism::editor::Json;
namespace fs = std::filesystem;

namespace {
struct Fixture {
  Kernel kernel;
  Editor ed{kernel};
  std::string error;
  Fixture() {
    kernel.log().set_sink([](const prism::LogRecord&) {});
    std::string e;
    kernel.plugins().add_builtin(&e);
    kernel.plugins().start(&e);
  }
  Json run(const char* name, const std::string& args = "{}", const char* origin = "editor") {
    error.clear();
    return ed.run(name, Json::parse(args), origin, &error);
  }
};
std::string quoted(const fs::path& p) { return Json(p.generic_string()).stringify(); }
}  // namespace

TEST_CASE("게임 설정: 준 칸만 바뀌고 되돌리기가 된다") {
  Fixture f;
  CHECK_EQ(f.run("game.settings.get").str("version"), std::string("1.0.0"));
  f.run("game.settings.set", R"({"name":"별 줍기","fullscreen":true})", "mcp");
  CHECK_EQ(f.error, std::string());
  f.run("game.settings.set", R"({"width":1920,"height":1080})");
  Json s = f.run("game.settings.get");
  CHECK_EQ(s.str("name"), std::string("별 줍기"));
  CHECK(s["fullscreen"].as_bool());
  CHECK_EQ(int(s.num("width", 0)), 1920);
  f.run("edit.undo");
  s = f.run("game.settings.get");
  CHECK_EQ(int(s.num("width", 0)), 1280);
  CHECK(s["fullscreen"].as_bool());
  f.run("edit.undo");
  CHECK_EQ(f.run("game.settings.get").str("name"), std::string());
  f.run("edit.redo");
  CHECK_EQ(f.run("game.settings.get").str("name"), std::string("별 줍기"));
}

TEST_CASE("게임 설정: 틀린 값은 받지 않고 지금 값을 둔다") {
  Fixture f;
  for (const char* bad : {R"({"name":"a/b"})", R"({"name":"..x"})", R"({"name":"끝."})", R"({"name":"-x"})", R"({"id":"게임"})", R"({"id":"com"})", R"({"id":"com..a"})",
                          R"({"id":"com.1a"})", R"({"version":"1.0"})", R"({"version":"1.0.70000"})", R"({"version":"01.0.0"})",
                          R"({"width":10})", R"({"icon":"/etc/passwd"})", R"({"name":"좋음","version":"x"})"}) {
    f.run("game.settings.set", bad);
    CHECK(!f.error.empty());
  }
  CHECK_EQ(f.run("game.settings.get").str("name"), std::string());
  f.run("game.settings.set", R"({"id":"com.example.my-game","version":"2.10.3"})");
  CHECK_EQ(f.error, std::string());
}

TEST_CASE("게임 설정: 프로젝트 파일에 아이콘까지 담기고, 바꾸면 저장 안 됨이 된다") {
  const fs::path dir = fs::temp_directory_path() / ("prism_game_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(dir);
  const fs::path icon = dir / "내 아이콘.png", file = dir / "a.prism";
  const std::vector<uint8_t> px(16 * 16 * 4, 200);
  const auto png = prism::image::encode_png(px, 16, 16);
  std::ofstream(icon, std::ios::binary).write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
  {
    Fixture f;
    f.ed.use_data_dir((dir / "home1").string());
    f.run("scene.create", R"({"shape":"box"})");
    f.run("game.settings.set", "{\"name\":\"별\",\"icon\":" + quoted(icon) + "}");
    f.run("file.save.as", "{\"path\":" + quoted(file) + "}");
    CHECK_EQ(f.error, std::string());
    const std::string scene = f.run("scene.list").str("active");
    CHECK(!f.ed.scene_dirty(scene));
    f.run("game.settings.set", R"({"version":"1.0.1"})");
    CHECK(f.ed.scene_dirty(scene));
    f.run("edit.undo");
    CHECK(!f.ed.scene_dirty(scene));
  }
  prism::image::ZipReader zip;
  std::string text, e;
  CHECK(zip.open(file, &e));
  CHECK(zip.read_text(*zip.find("project.json"), 1 << 20, &text, &e));
  CHECK(text.find(dir.generic_string()) == std::string::npos);  // 이 컴퓨터의 폴더 이름은 남지 않는다
  const Json game = Json::parse(text)["game"];
  CHECK_EQ(game.str("name"), std::string("별"));
  CHECK(zip.find(game.str("icon")) != nullptr);
  zip.close();
  {
    Fixture f;
    f.ed.use_data_dir((dir / "home2").string());
    f.run("game.settings.set", R"({"name":"딴것","version":"9.9.9"})");
    f.run("file.open", "{\"path\":" + quoted(file) + "}");
    CHECK_EQ(f.error, std::string());
    const Json s = f.run("game.settings.get");
    CHECK_EQ(s.str("name"), std::string("별"));
    CHECK_EQ(s.str("version"), std::string("1.0.0"));
    CHECK(fs::exists(s.str("icon")));
  }
  std::error_code ec;
  fs::remove_all(dir, ec);
}

TEST_CASE("내보내기: AI는 부탁만 하고 상태는 에디터만 적는다") {
  Fixture f;
  CHECK_EQ(f.run("game.export.status").str("state"), std::string("none"));
  const Json r = f.run("game.export", R"({"targets":["mac-arm64","web"]})", "mcp");
  CHECK_EQ(r.str("state"), std::string("asked"));
  CHECK_EQ(r["targets"].size(), size_t(2));
  f.run("game.export", R"({"targets":["ps5"]})");
  CHECK(!f.error.empty());
  f.run("game.export.report", R"({"state":"done"})", "mcp");
  CHECK(!f.error.empty());
  f.run("game.export.report", R"({"state":"running","message":"1/2"})");
  f.run("game.export");
  CHECK(!f.error.empty());  // 도는 중에 또 부탁하지 못한다
  f.run("game.export.report", R"({"state":"done","message":"끝"})");
  CHECK_EQ(f.run("game.export.status").str("message"), std::string("끝"));
}
