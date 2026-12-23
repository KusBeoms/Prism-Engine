# prism.template

새 플러그인을 만들 때 복사하는 틀이다. 에디터의 플러그인 관리에서 "새 플러그인"을 누르거나
MCP·스크립트에서 `plugin.scaffold`(이름 예: `acme.trees`, `confirm: true`)를 부르면
이 폴더가 `plugins/acme.trees/`로 복사되고 이름이 바뀐다.

- `template.cpp`: 명령을 등록한다. 명령 하나가 에디터 메뉴·팔레트·인스펙터 입력과 MCP 도구가 된다.
- `editor/`: 에디터 화면. `index.ts`를 에디터 빌드가 찾아 붙인다(`docs/guide/editor-features.md`).
- `mcp/`: AI가 이 플러그인 도구를 어떻게 쓰면 되는지 적는 곳.
- `plugin.json`: 이름, 버전, 요구하는 엔진 API, 의존 플러그인.

엔진에 붙이기: `engine/CMakeLists.txt`에 `add_subdirectory(plugins/acme.trees)`를 넣고,
쓰는 실행 파일에 `prism_link_plugins(<exe> ... acme_trees)`를 더한다.
