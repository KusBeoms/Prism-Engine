# MCP로 AI 에이전트 붙이기

C++ 판 화면 없는 MCP 서버(`prism_mcp`)는 [빌드하고 실행하기](build.md#c-mcp-서버-prism_mcp)에 있다. 아래는 켜진 에디터에 붙는 웹소켓 MCP 서버(`mcp/server.mjs`)다.


1. `npm run mcp` (또는 `node mcp/server.mjs --read-only`). stderr에 토큰과 게임 주소에 붙일 값이 찍힌다.
2. 게임을 `?editor=1&mcpToken=<토큰>`으로 연다. 에디터가 `ws://127.0.0.1:7357`로 붙는다.
3. 에이전트 설정 예(Claude Code): `claude mcp add prism -- node /경로/mcp/server.mjs --token <고정 토큰>`

새 에디터(Electron, `editor-app/`)에 붙이기: 설치한 앱에는 서버가 함께 들어 있다. 에디터 툴바의 AI 표시(또는 도움말 > AI 도구 연결)를 누르고 쓰는 도구의 **추가**를 누르면 끝난다(Node.js 필요). 설정 파일을 쓰는 도구는 `prism` 칸만 바꾸고 원본을 `<파일>.before-prism`으로 남긴다. Claude Code와 Codex는 터미널 탭에서 그 도구의 명령을 돌린다. 직접 넣으려면 도움말 > 에디터 도움말의 명령을 복사한다. 기본 설치 경로는 이렇다.

| 설치 | `server.mjs` 자리 |
|---|---|
| 맥 | `/Applications/Prism Engine.app/Contents/Resources/mcp/server.mjs` |
| 윈도우 | `%LOCALAPPDATA%\Programs\Prism Engine\resources\mcp\server.mjs` |
| 리눅스 deb | `/opt/Prism Engine/resources/mcp/server.mjs` |
| 리눅스 AppImage | `~/.prism/mcp/server.mjs` (켤 때 앱이 복사해 둔다) |
| 소스 | `<저장소>/mcp/server.mjs` |

```sh
claude mcp add --scope user prism -- node "/Applications/Prism Engine.app/Contents/Resources/mcp/server.mjs" --token-file ~/.prism/mcp-token
```

이렇게 하고 에디터를 켜면(AI CLI는 오른쪽 터미널 탭에서 띄울 수 있다. 한 번에 하나만 이어진다),
에디터가 같은 토큰 파일을 읽어 붙는다(툴바에 "AI 연결됨"). 도구는 C++ 엔진 명령 그대로이고 사람과 같은 되돌리기 기록에 쌓인다. 툴바의 "읽기만"을 누르면 바꾸는 도구가 막힌다.
브라우저 판 에디터(`npm run serve:web` 또는 `dist/web`을 올린 곳)는 주소 끝에 `?mcpToken=<토큰>&mcpPort=7357`을 붙여 연다. 서버는 localhost 주소의 페이지만 받는다.

서버는 127.0.0.1에서만 열고, 토큰과 Origin(localhost, 새 에디터의 `prism://app`)을 확인한다. 도구는 엔진 명령 그대로이고, 상태를 바꾼 도구는 `history_undo`로 되돌린다.

## AI가 사람과 똑같이 할 수 있는 것

- **플레이 조작:** `play_step`에 `input`(move `[x, z]` 월드 방향, up, jump, run)을 주면 그 프레임 동안 플레이어가 걷고 뛴다. 사람의 W·A·S·D·Space와 같다.
- **요소 편집:** `view_elements`로 켠 뒤 `view_elements_selection`으로 사람이 고른 점·선·면을 읽고, `view_elements_select`로 고른다. 번호는 `mesh_edit_elements`와 같다.
- **화면 보기:** `view_screenshot` 한 번이면 그림이 써질 때까지 기다려 MCP 그림(image)으로 돌려준다(스키마의 `x-follow`가 `view_screenshot_get`을 대신 불러 준다). 남겨 둔 그림을 다시 받을 때는 `view_screenshot_get`을 쓴다.
- **거리 재기:** `measure_distance`(점 또는 노드 사이). 3D 뷰의 M 도구와 같은 값이다.
- **읽기 전용 모드:** 상태를 바꾸지 않는 명령(길 찾기 상태·경로, 카메라 옮기기, 거리 재기)은 "읽기만"에서도 돈다.
- **Electron 에디터의 파일:** 디스크 파일은 사람이 파일 메뉴로 고른다. AI는 사람이 연 씬을 `file_save`(경로 없이)로 저장하고, 에디터가 그 파일에 바로 쓴다. 경로를 주는 다른 file 도구(열기·다른 이름으로 저장·내보내기)는 이 앱에서 막힌다.
- **모델 가져오기:** `file_import`에 이 컴퓨터의 절대 경로(`~/`도 된다)를 주면 사람이 고르지 않아도 들어온다. 폴더 제한은 없다. 모델에 적힌 `.bin`·`.mtl`·그림도 함께 찾고, 못 찾은 그림은 결과의 `report.missing_textures`에 이름이 나온다. "읽기만"과 사람 확인(`approval`)은 그대로 걸리고 `edit_undo`로 되돌린다. 웹 엔진은 한 번에 모양 128 MB, 그림 512 MB까지다(네이티브 엔진은 한도가 없다). 브라우저 판은 디스크를 못 읽어 막힌다.
- **앱으로 내보내기:** `game_settings_set`으로 이름·첫 씬을 정하고 `game_export`로 부탁한다. 에디터에 창이 열리고, 폴더를 고르고 시작하는 것은 사람이다. 결과는 `game_export_status`로 본다.
- **창 없는 `prism_mcp --render`:** 창 없이 화면 밖에 3D 뷰를 그려, 카메라(`view_camera_*`, `viewer_camera_*`)와 `view_screenshot`이 에디터 없이도 돈다. `--render` 없이 켜면 3D 뷰 명령(`view_*`, `perf_flythrough_*`)이 없다.
- **AI가 한 일 보기:** Electron 에디터의 `기록` 탭에서 AI(MCP)가 한 일은 보라색 줄로 보이고, 줄에 마우스를 올리면 누가 했는지 나온다.

## 빈 곳 검사

`node tools/check-ui-coverage.mjs`(CI의 check)는 상태를 바꾸는 명령마다 ImGui 에디터(메뉴·패널·3D 뷰 도구·오른쪽 클릭·단축키)와 Electron 에디터(기능 창·패널·오른쪽 클릭)에 사람이 부를 자리가 있는지, 읽는 이름의 명령에 `x-readonly`가 있는지, 읽는 명령에 결과 모양 `x-result`가 있고 그 칸마다 제목(`title`)이 있는지 본다. 기능 창은 영어 키 대신 이 제목을 보인다. 에디터 명령의 결과 모양은 `engine/src/editor/result_schemas.cpp` 한곳에 적고, 플러그인은 자기 스키마에 단다. 일부러 사람 화면을 두지 않는 명령은 스키마에 `"x-ui": "none"`과 까닭 `"x-ui-why"`를 단다. `--list`는 명령마다 어느 에디터에 자리가 있는지 찍는다.

## 도구 목록

에디터(Electron·브라우저 판)와 `prism_mcp`가 내놓는 도구는 C++ 엔진 명령이다. 전체 목록과 입력·결과 형식은 [명령 문서](../api/commands.md)에 있고(도구 이름은 명령 이름의 점을 `_`로 바꾼 것, 사람만 부르는 `x-human-only` 명령은 도구가 아니다), 명령 정의에서 `node tools/gen-api.mjs`로 만든다.
아래 표는 멈춘 TS 판(`?editor=1`로 여는 게임 페이지)의 도구다.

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
