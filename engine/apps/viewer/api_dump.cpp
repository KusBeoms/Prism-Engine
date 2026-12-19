// prism_api_dump: 게임 코드·에디터·MCP가 부르는 공개 API(명령 전체)를 파일로 찍는다.
//   prism_api_dump              기계가 읽는 API 정의(JSON, commands_api_json)
//   prism_api_dump --markdown   사람이 읽는 명령 문서(마크다운, help.docs와 같은 글)
// 3D 뷰 앱(prism_viewer)과 같은 명령을 등록한다: 에디터 코어 + 뷰어 명령(viewer.*) + 기본 플러그인.
// GPU와 창은 쓰지 않는다. tools/gen-api.mjs가 이 출력으로 docs/api/와 TS 타입을 만든다.
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>

#include "prism/editor/editor.hpp"
#include "prism/kernel/kernel.hpp"
#include "viewer_commands.hpp"

int main(int argc, char** argv) {
  bool markdown = false;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--markdown")) {
      markdown = true;
    } else {
      std::fprintf(stderr, "쓰는 법: prism_api_dump [--markdown]\n");
      return 2;
    }
  }
  prism::Kernel kernel;
  prism::viewer::ViewerState state;
  prism::viewer::register_commands(kernel, state);
  prism::editor::Editor editor(kernel);
  std::string error;
  if (!kernel.plugins().add_builtin(&error) || !kernel.plugins().start(&error)) {
    std::fprintf(stderr, "플러그인을 올리지 못함: %s\n", error.c_str());
    return 1;
  }
  if (markdown)
    std::cout << prism::editor::commands_markdown(editor);
  else
    std::cout << prism::editor::commands_api_json(editor) << "\n";
  return 0;
}
