# MCP로 AI 에이전트 붙이기

C++ 판 화면 없는 MCP 서버(`prism_mcp`)는 [빌드하고 실행하기](build.md#c-mcp-서버-prism_mcp)에 있다. 아래는 켜진 에디터에 붙는 웹소켓 MCP 서버(`mcp/server.mjs`)다.


1. `npm run mcp` (또는 `node mcp/server.mjs --read-only`). stderr에 토큰과 게임 주소에 붙일 값이 찍힌다.
2. 게임을 `?editor=1&mcpToken=<토큰>`으로 연다. 에디터가 `ws://127.0.0.1:7357`로 붙는다.
3. 에이전트 설정 예(Claude Code): `claude mcp add prism -- node /경로/mcp/server.mjs --token <고정 토큰>`

새 에디터(Electron, `editor-app/`)에 붙이기: 에이전트 설정을 `claude mcp add prism -- node /경로/mcp/server.mjs --token-file ~/.prism/mcp-token`으로 하고 에디터를 켜면,
에디터가 같은 토큰 파일을 읽어 붙는다(툴바에 "MCP 연결됨"). 도구는 C++ 엔진 명령 그대로이고 사람과 같은 되돌리기 기록에 쌓인다. 툴바의 "읽기만"을 누르면 바꾸는 도구가 막힌다.

서버는 127.0.0.1에서만 열고, 토큰과 Origin(localhost, 새 에디터의 `prism://app`)을 확인한다. 도구는 엔진 명령 그대로이고, 상태를 바꾼 도구는 `history_undo`로 되돌린다.

## 도구 목록

| 플러그인 | 도구 |
|---|---|
| 커널 | `history_undo`, `history_redo`, `history_list`, `profiler_get` 등 커널 명령 |
| prism.gfx | `gfx_getEffects`, `gfx_setEffects`, `gfx_setQuality`, `gfx_setColorMode`, `gfx_metrics`, `gfx_furnace`(BRDF 백색로 검사), `gfx_getPost`, `gfx_setPost`(톤매핑·노출·블룸·FXAA·TAA) |
| prism.material | `material_list`, `material_get`, `material_set`, `material_reset`, `material_apply`, `material_debugView`, `material_status` |
| prism.render | `render_getPath`, `render_setPath`(classic, pbr: 품질 프로필에 맞춰 효과를 한꺼번에 켜고 끈다) |
| prism.lights | `lights_status`, `lights_list`, `lights_add`, `lights_clear`, `lights_fromGlow`(빛나는 메시에서 광원 뽑기), `lights_setNight`(밤 배율 자동·수동) |
| prism.env | `env_get`, `env_set`, `env_rebuild`, `env_probe`(한 방향의 조도·사전 필터 휘도) |
| prism.scene | `scene_list`, `scene_get`, `object_create`, `object_transform`, `object_setVisible`, `object_delete`, `camera_get`, `camera_set`, `render_screenshot` |
| prism.world | `world_origin`, `world_toCell`, `world_setRebaseThreshold` |
| prism.bench | `bench_run`, `bench_status`, `bench_result`, `bench_compare` |

정확한 목록과 입력 스키마는 MCP `tools/list`가 돌려준다(명령에서 자동으로 만든다). 각 플러그인의 `plugin.json`에도 적혀 있다.


[← 문서 목록](README.md) · [← 처음 화면](../../README.md)
