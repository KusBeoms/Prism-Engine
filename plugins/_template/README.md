# plugins/_template

새 기능 플러그인을 만들 때 이 폴더를 복사한다.

1. 폴더 이름과 `manifest.name`을 바꾼다(`prism.기능`).
2. 컴포넌트, 시스템(읽기·쓰기), 명령, 패널을 setup에서 등록하고 manifest에도 같게 적는다.
3. `npm run plugins:json`으로 `plugin.json`을 다시 만든다.
4. `tests/plugins.test.mjs`의 플러그인 목록에 넣고 `npm run check`를 돌린다.
5. `mcp/README.md`에 도구 설명과 결과 형식을 적는다.

로더는 setup에서 등록한 것과 manifest가 다르면 엔진을 멈춘다. 명령마다 같은 이름의 MCP 도구가 `mcpTools`에 있어야 한다.
