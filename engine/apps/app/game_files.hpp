// 내보낸 게임의 자리: 게임 폴더 찾기, game.json 읽기, 저장 폴더 정하기. 창과 GPU에 기대지 않아 따로 시험한다.
//
// 게임 폴더에는 파일 둘이 있다 (editor-app/src/export가 만든다).
//   game.json   {"format":1,"name","id","version","scene","width","height","fullscreen","mode"}
//   game.prism  에디터가 저장한 프로젝트 그대로
// 맥은 앱 묶음의 Contents/Resources/game, 다른 운영체제는 실행 파일 옆 game에 있다.
#pragma once

#include <filesystem>
#include <string>

namespace prism::app {

struct Game {
  std::string name = "Prism Game", id = "prism.game", version = "1.0.0";
  std::string scene;  // 비면 프로젝트가 정한 씬
  std::string mode;   // play.start의 mode. 비면 game(스크립트), 안 되면 walk
  int width = 1280, height = 720;
  bool fullscreen = false;
  std::filesystem::path project;  // game.prism
};

/** 실행 파일 폴더(SDL_GetBasePath)에서 게임 폴더를 찾는다. 없으면 빈 경로 */
std::filesystem::path find_game(const std::filesystem::path& base);
/** 게임 폴더나 .prism 파일을 읽는다. 못 읽으면 거짓과 이유 */
bool load_game(const std::filesystem::path& where, Game* out, std::string* why);
/** 이 게임이 저장 자료를 두는 폴더 (앱 id마다 하나). PRISM_GAME_HOME으로 바꾼다 */
std::filesystem::path save_dir(const std::string& id);

}  // namespace prism::app
