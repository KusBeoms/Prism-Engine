// MCP 서버 (JSON-RPC 2.0, 한 줄에 메시지 하나, stdio). localhost 밖으로는 열지 않는다.
// 도구 목록은 에디터 명령에서 그대로 만든다: 이름은 '.'을 '_'로 바꾼 것, 입력 스키마는 명령 스키마.
// 도구 호출은 Editor::call(origin "mcp")로 가므로 실행 취소 기록·읽기 전용·사람 확인 규칙을 따른다.
#pragma once

#include <functional>
#include <iosfwd>
#include <string>
#include <string_view>

#include "prism/editor/editor.hpp"

namespace prism::editor {

class McpServer {
public:
  explicit McpServer(Editor& editor);

  // 메시지 하나를 처리하고 응답 줄을 돌려준다 (알림이면 빈 문자열)
  std::string handle(std::string_view line);
  // 클라이언트에 보낼 알림 (예: 도구 목록이 바뀜). initialize 뒤에만 보낸다.
  std::string tools_changed_notification() const;

  // stdin에서 읽고 stdout에 쓴다. 끝나면(EOF) 0.
  int run(std::istream& in, std::ostream& out);

  bool initialized() const { return initialized_; }

  // 화면이 있는 판(--render)은 프레임 하나를 돌리는 함수를 준다. 부르기 앞에 한 번 돌리고,
  // 스키마에 x-follow가 있는 명령(view.screenshot)은 뒤따르는 명령이 until을 참으로 돌려줄 때까지 프레임을 돌린다.
  std::function<void()> tick;

private:
  Json tools() const;
  Editor& editor_;
  bool initialized_ = false;
};

}  // namespace prism::editor
