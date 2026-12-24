// 게임 폴더 찾기와 game.json 읽기 (플레이어가 창을 띄우기 전에 하는 일).
#include <filesystem>
#include <fstream>
#include <string>

#include "check.hpp"
#include "game_files.hpp"

namespace fs = std::filesystem;
using namespace prism::app;

namespace {
struct Temp {
  const fs::path dir = fs::temp_directory_path() / "prism-game-files";
  ~Temp() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
};
fs::path folder(const char* name) {
  static const Temp temp;  // 시험이 끝나면 지운다
  const fs::path d = temp.dir / name;
  fs::remove_all(d);
  fs::create_directories(d / "game");
  return d;
}
void put(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; }
}  // namespace

TEST_CASE("게임 폴더: 실행 파일 옆과 맥 앱 묶음에서 찾는다") {
  const fs::path d = folder("find");
  CHECK(find_game(d).empty());
  put(d / "game" / "game.json", "{}");
  CHECK_EQ(find_game(d).filename().string(), std::string("game"));
  const fs::path mac = folder("find-mac");
  fs::create_directories(mac / "Contents" / "MacOS");
  fs::create_directories(mac / "Contents" / "Resources" / "game");
  put(mac / "Contents" / "Resources" / "game" / "game.json", "{}");
  CHECK(!find_game(mac / "Contents" / "MacOS").empty());
  CHECK(!find_game(mac / "Contents" / "Resources").empty());
}

TEST_CASE("game.json: 값을 읽고 틀린 것은 까닭과 함께 거절한다") {
  const fs::path d = folder("load") / "game";
  Game g;
  std::string why;
  CHECK(!load_game(d, &g, &why));
  put(d / "game.json", R"({"format":1,"name":"공원","id":"com.example.park","version":"1.2.3","scene":"첫 씬","width":99999,"height":720,"fullscreen":true,"mode":"walk"})");
  CHECK(!load_game(d, &g, &why));
  CHECK_EQ(why, std::string("game.prism이 없음"));
  put(d / "game.prism", "x");
  CHECK(load_game(d, &g, &why));
  CHECK_EQ(g.name, std::string("공원"));
  CHECK_EQ(g.scene, std::string("첫 씬"));
  CHECK_EQ(g.width, 7680);
  CHECK(g.fullscreen);
  put(d / "game.json", R"({"format":1,"id":"../../밖"})");
  CHECK(!load_game(d, &g, &why));  // 저장 폴더 이름이 되므로 경로를 벗어나는 id는 받지 않는다
  put(d / "game.json", R"({"format":2})");
  CHECK(!load_game(d, &g, &why));
}

TEST_CASE("저장 폴더: 앱 id마다 다르고 이상한 id에는 주지 않는다") {
  CHECK(save_dir("com.example.a") != save_dir("com.example.b"));
  CHECK(save_dir("..").empty());
  CHECK(save_dir("a/b").empty());
}
