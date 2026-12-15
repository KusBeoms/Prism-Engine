// prism_mcp: 화면 없는 Prism Engine 에디터 코어를 MCP 서버(stdio)로 띄운다.
//   prism_mcp                 MCP 서버 (Claude Desktop·Claude Code 등의 mcp 설정에 이 실행 파일을 넣는다)
//   prism_mcp --readonly      AI가 읽기만 한다
//   prism_mcp --approval      AI 명령을 사람이 확인한 뒤 적용 (화면 있는 에디터에서 쓴다)
//   prism_mcp --docs          모든 명령 문서(마크다운)를 찍고 끝낸다
// 로그는 stderr로 간다. stdout은 MCP 메시지만 쓴다.
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>

#include "prism/editor/editor.hpp"
#include "prism/editor/mcp_server.hpp"
#include "prism/kernel/kernel.hpp"

int main(int argc, char** argv) {
  bool docs = false, readonly = false, approval = false;
  for (int i = 1; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--docs")) docs = true;
    else if (!std::strcmp(argv[i], "--readonly")) readonly = true;
    else if (!std::strcmp(argv[i], "--approval")) approval = true;
    else {
      std::fprintf(stderr, "쓰는 법: prism_mcp [--readonly] [--approval] [--docs]\n");
      return 2;
    }
  }
  prism::Kernel kernel;
  std::string error;
  if (!kernel.plugins().add_builtin(&error) || !kernel.plugins().start(&error)) {
    std::fprintf(stderr, "플러그인을 올리지 못함: %s\n", error.c_str());
    return 1;
  }
  prism::editor::Editor editor(kernel);
#ifdef PRISM_TEMPLATE_DIR
  editor.set_template_dir(PRISM_TEMPLATE_DIR);
#endif
  if (docs) {
    std::cout << prism::editor::commands_markdown(editor);
    return 0;
  }
  editor.mcp().readonly = readonly;
  editor.mcp().approval = approval;
  prism::editor::McpServer server(editor);
  std::ios::sync_with_stdio(false);
  return server.run(std::cin, std::cout);
}
