# MCP에서 쓰는 법

명령 이름의 `.`을 `_`로 바꾼 도구가 된다.

- 화면 목록: `ui_screen_list`
- 화면 만들기: `ui_screen_add {name}` (처음 파일까지), 고치기: `ui_file_list`, `ui_file_get`, `ui_file_set {name, path, text}`
- 보이기·숨기기·빼기: `ui_screen_show`, `ui_screen_remove`
- 미리보기 그림 뜨기: `ui_preview_capture {name, width, height}` 다음 `ui_preview_get {name}` — `ready`가 참이면 PNG 그림 내용이 온다.
  그림은 켜진 에디터가 게임 화면(3D 뷰 카메라) 위에 그린다. 에디터 없이 도는 `prism_mcp`에서는 그림이 오지 않는다
- 게임 상태 값: `ui_state_set`, `ui_state_get`

AI가 고친 것은 사람의 되돌리기 기록에 같이 남는다. `.ts`를 고치면 켜진 에디터가 같은 이름 `.js`를 만든다.
화면 폴더(`ui.root.set`)와 에디터 길(`ui.file.compiled`, `ui.preview.pending`, `ui.preview.put`)은 사람 전용이라 도구로 나오지 않는다.
