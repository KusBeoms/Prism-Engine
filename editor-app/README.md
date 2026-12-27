# Prism 에디터 (Electron, HTML·CSS·TypeScript)

계획서 "Prism Engine 에디터 재구성 계획서: Unity식 UI 구조와 Electron 판"의 새 에디터다.
화면 구조는 Unity 에디터를 따르고(위 메뉴·툴바, 왼쪽 아웃라이너, 가운데 3D 뷰, 오른쪽 인스펙터, 아래 에셋·기록),
안의 기능은 Prism의 명령과 플러그인이 정한다. 모든 편집은 엔진의 명령 한 번 부르기다(`prism_command_call`).

지금은 **1단계(뼈대)**, **2단계(핵심 창)**, **3단계 첫 판(기능 창·작업 공간)** 이 들어 있다.

| 들어 있는 것 | 파일 |
|---|---|
| Electron 껍데기: 창, 운영체제 메뉴, 파일 읽기·쓰기, 배치 저장, 페이지·엔진 파일 내주기(`prism://app/`) | `src/main/main.ts`, `paths.ts` |
| preload: 페이지에 정해 둔 함수만 내보냄(contextIsolation·sandbox 켬, nodeIntegration 끔) | `src/main/preload.ts` |
| Platform 접점: Electron 판과 브라우저 판이 같은 창 코드를 씀 | `src/app/platform.ts` |
| UI API(`@prism/editor`)와 기능 모으기: 기능마다 폴더 하나가 창·메뉴·작업 공간을 선언하고 빌드가 찾아 붙인다. [기능 더하는 법](../docs/guide/editor-features.md) | `src/api/`, `src/features/`, `src/app/registry.ts`, `features.mjs` |
| 도킹·탭·배치 저장(dockview-core, MIT) | `src/app/dock.ts` |
| 디자인 토큰: 회색 단계, 강조색 하나, 글자 크기·간격·모서리·높이 한 벌. 3D 뷰 위 엔진 창(ImGui)도 같은 색(`apply_prism_colors`) | `src/app/theme/tokens.css` |
| 위 띠 한 줄(로고·메뉴·작업 공간 / 플레이 / AI 연결·명령 찾기), 아이콘(직접 그린 SVG) | `src/app/shell.ts`, `src/api/icons.ts` |
| 3D 뷰 도구 줄(HTML): 기즈모, 축·중심, 붙이기, 고르기, 재기·요소 편집, 도시 도구, 보기 방식, 셀·치수·충돌체·평면도·고른 것만, 가기·화면 저장. 엔진은 이 줄을 숨긴다(`Viewport::html_chrome`) | `src/features/view/viewtools.ts` |
| WASM+WebGPU 엔진을 3D 뷰 캔버스에 띄우기(`prism_viewer --host`) | `src/app/engine.ts` |
| 네이티브 엔진(설치한 앱의 기본): `prism_editor_host`(맥 Metal, 윈도우·리눅스 Vulkan, 창 없이 그림)를 띄워 같은 Engine 접점으로 붙는다. 창 > 엔진에서 바꾸고, 상태 줄에 엔진·GPU·광선 방식이 보인다. 못 뜨거나 죽으면 까닭을 알리고 하던 작업째 웹 엔진으로 간다. 명령은 관으로 한 줄 JSON을 막고 묻고, 3D 뷰는 소켓(윈도우는 파일)으로 받아 캔버스에 놓는다. 자세한 것은 [빌드 안내](../docs/guide/build.md) | `src/main/host.ts`, `src/main/engine-session.ts`, `src/app/native-engine.ts`, `engine/apps/host/` |
| 명령 다리와 변경 토픽(엔진이 프레임마다 한 번 묶어 보내는 `prism_changes()`) | `src/app/engine.ts`, `topics.ts` |
| 파일 메뉴(새로·열기·저장·다른 이름으로 저장), 되돌리기·다시 하기 | `src/app/documents.ts`, `shell.ts` |
| 켜진 에디터에 MCP 잇기: `mcp/server.mjs`의 127.0.0.1 웹소켓에 토큰 파일(`~/.prism/mcp-token`)로 붙어 엔진 명령을 도구로 내놓음. AI가 한 것도 같은 되돌리기 기록. 툴바의 연결 표시와 "읽기만"(`mcp.set`) | `src/app/mcp.ts`, `src/main/mcp-token.ts` |
| 아웃라이너: 가상 목록(보이는 줄만 DOM, 노드 13만 개에서 DOM 줄 42개·스크롤 그리기 1ms대), 찾기(이름·t:·tag:·mat:·layer:), 펼치기, 눈·자물쇠, 끌어 놓아 부모 바꾸기, F2 이름, Delete, 화살표, H | `src/features/outliner/` |
| 인스펙터: 엔진 컴포넌트 스키마로 만든 칸(숫자·끌기·벡터·색·선택·글·JSON), 여러 개 고르면 다른 값은 —, 이름, 컴포넌트 붙이기·떼기. 끌기는 되돌리기 한 번 | `src/features/inspector/` |
| 에셋 브라우저: 왼쪽 폴더·오른쪽 타일(메시·프리팹·재질. 재질은 바탕색 그림을 줄여 보임, `asset.preview`), 찾기·종류·타일 크기, 두 번 눌러 놓기, 폴더로 끌어 옮기기, 재질을 아웃라이너 줄에 놓아 입히기, 3D 뷰에 놓기, F2 이름, Shift+U 쓰는 곳 고르기. 위쪽 단추로 온라인 재질 라이브러리(`texlib.*`)를 열어 찾기·크기 보고 받기·입히기 | `src/features/assets/` |
| 메뉴(파일·편집·만들기·창·도움말. macOS 앱은 시스템 메뉴바에, 윈도·리눅스와 브라우저 판은 창 위 띠에), 명령 찾기(Ctrl+K, 입력이 필요한 명령은 스키마 칸), 3D 뷰 밖에서도 엔진 키맵의 Ctrl 단축키(Ctrl+D 복제 등) | `src/app/shell.ts`, `palette.ts`, `main.ts`, `src/main/mac-menu.ts` |
| 기능 창 14개(광원·그리기, 물리, 애니메이션, 소리, 길 찾기·군중, 도시·지형, 월드 셀, 성능, 셰이더·재질, 플러그인, 레이어, MCP, 편집 도구, 설정·단축키): 위에는 상태 명령 값, 아래에는 그 기능의 명령과 스키마 칸. 창 메뉴에서 연다. MCP 창에는 사람 확인을 켰을 때 기다리는 AI 요청마다 승인·거절 단추 | `src/api/command-panel.ts`, `src/features/` |
| 아웃라이너와 3D 뷰의 오른쪽 클릭 메뉴: `context.commands` 목록, 인자가 필요한 명령은 스키마 칸 | `src/api/context-menu.ts` |
| 파일 > 모델 가져오기·내보내기: glTF·FBX·OBJ·USD 등을 함께 쓰는 .bin·그림과 같이 골라 `file.import`, 대화 상자로 고른 파일 하나에 `file.export`. 패널에서도 F·T·Shift+H(3D 뷰 보기)가 먹는다 | `src/app/documents.ts`, `src/main/main.ts` |
| 파일 > 앱으로 내보내기: 미리 빌드한 플레이어(`players/`)에 프로젝트·이름·아이콘을 입혀 맥·윈도우·리눅스 앱과 브라우저 판을 만든다. 명령줄 `tools/export-game.mjs`도 같은 코드 | `src/export/`, `src/main/export.ts`, `src/player/`(브라우저 판 페이지), `engine/plugins/game/editor/` |
| 작업 공간 탭(편집·도시·조명·애니메이션·성능): 공간마다 기능 창을 더한 기본 배치, 배치는 공간마다 따로 남음 | `src/app/dock.ts`, 자리는 기능마다 `places` |
| 그 밖의 창: 3D 뷰, 플레이 뷰(자리만), 기록·알림(누르면 원인 노드를 고름), 되돌리기 기록, 도움말(도움말 메뉴) | `src/features/view/`, `records/`, `help/` |
| 2D 화면 작업대(8단계, "2D 화면" 작업 공간): 화면·파일·요소 나무, 게임 화면(3D 뷰 카메라) 위 미리보기(1280×720·1920×1080·폰), 고른 요소의 스타일 칸(CSS 규칙 고치기), 코드 칸(HTML·CSS·TS). 코드 칸은 monaco-editor(MIT)이고 `prism.call('…')`의 명령 이름·인자가 자동완성되고 틀린 인자에 밑줄이 선다(타입은 `prism-api.d.ts`, `engine/apps/app/ui/prism.d.ts`). 묶음은 `dist/app/code/`에 따로 두고 작업대를 처음 열 때 읽는다. TS는 sucrase(MIT)로 타입만 지운 JS를 함께 넣는다. 미리보기는 격리된 iframe(`ui-preview.html`). AI의 `ui_preview_capture`도 여기서 그린다. 화면 파일은 씬 옆 `<씬>.assets/ui`에 씬과 같이 저장 | `src/features/ui/` |


## 실행하기

엔진은 같은 저장소의 웹 빌드(`prism_viewer.js`, `prism_viewer.wasm`)를 쓴다. 먼저 웹 엔진을 빌드한다.

```sh
# 저장소 맨 위에서 (Emscripten 7.0.5: https://emscripten.org/docs/getting_started/downloads.html)
source <emsdk>/emsdk_env.sh
emcmake cmake -S . -B build/web -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/web --target prism_viewer
```

그다음 에디터를 띄운다.

```sh
cd editor-app
npm install
npm start
```

엔진 파일이 다른 곳에 있으면 `PRISM_ENGINE_DIR=<prism_viewer.js가 있는 폴더> npm start`.
맥과 윈도는 WebGPU가 기본으로 켜져 있다. 리눅스는 앱이 `--enable-unsafe-webgpu`와 Vulkan 플래그를 켜고 뜬다.

- 3D 뷰를 누르면 키가 엔진으로 간다(W·E·R 도구, F 맞추기 등). 3D 뷰 밖에서 Ctrl/Cmd+Z·S·O·N은 메뉴 동작이다.
- 배치는 바뀔 때마다 사용자 데이터 폴더의 `layout.json`에 남는다. 창 > 배치 되돌리기로 기본 배치(왼쪽 23%, 오른쪽 28%, 아래 26%)로 돌아간다.
- 열기·저장은 대화 상자로 고르거나 두 번 누른 `.prism` 프로젝트 파일, 또는 `.pscene` 파일과 그 옆 `<이름>.assets/` 폴더만 읽고 쓴다(모델 가져오기는 읽기만 하고, AI는 경로로도 부른다. 아래 [AI(MCP) 붙이기](#aimcp-붙이기)). 쓸 때는 임시 파일에 다 쓴 뒤 바꾼다.

## 브라우저 판

Electron 창과 같은 코드를 크롬(WebGPU)에서 연다. 파일 열기는 파일 고르기(프로젝트 `.prism` 하나, 또는 씬 `.pscene`과 에셋 파일을 함께 고른다), 저장은 내려받기이고, 배치는 브라우저 저장소에 남는다.

```sh
npm run build:web    # dist/web: 페이지 + engine/(prism_viewer.js·.wasm). 아무 정적 서버로 올린다
npm run serve:web    # 시험 서버 http://127.0.0.1:8040/ (엔진 폴더: 인자나 PRISM_ENGINE_DIR)
```

AI를 잇을 때는 주소 끝에 `?mcpToken=<토큰>&mcpPort=7357`을 붙인다.

## 터미널

오른쪽 터미널 탭은 연 프로젝트 파일이 있는 폴더(저장 전이면 홈)에서 셸을 연다. 화면은 xterm.js(`src/features/terminal/`), 셸은 node-pty(`src/main/terminal.ts`)다.
셸은 main이 쥐고 있어 작업 공간이나 엔진을 바꿔도 돌던 AI CLI가 이어진다. 셸을 다루는 IPC는 에디터 페이지에서 온 것만 받고, MCP 도구로는 내놓지 않는다.
node-pty는 네이티브 모듈이다. 맥·윈도우는 미리 빌드된 것을 쓰고, 리눅스는 `npm install`이 빌드하므로 python3, make, g++가 필요하다.

## AI(MCP) 붙이기

AI 연결 창(툴바의 AI 표시)이 도구마다 MCP를 단추로 더한다. 도구를 늘리려면 `src/main/ai-tools.ts`의 `TOOLS`에 한 줄을, 터미널에서 띄울 CLI는 `src/features/terminal/clis.ts`에 더한다.

```sh
claude mcp add --scope user prism -- node <저장소>/mcp/server.mjs --token-file ~/.prism/mcp-token
```

설치한 앱에는 서버가 함께 들어 있다(`resources/mcp/server.mjs`). 이 컴퓨터의 실제 경로로 채운 명령은 도움말 > 에디터 도움말에서 복사한다(`src/main/mcp-install.ts`).

그다음 에디터를 켜면 툴바에 "MCP 연결됨"이 뜬다. 토큰 파일 자리는 `PRISM_MCP_TOKEN_FILE`, 포트는 `PRISM_MCP_PORT`(기본 7357)로 바꾼다.

AI와 파일: 디스크 파일은 사람이 파일 메뉴(대화 상자)로 고른다. AI는 사람이 연 씬을 `file_save`(경로 없이)로 저장할 수 있고,
그러면 에디터가 그 운영체제 파일에 바로 쓴다(명령 찾기로 부른 `file.save`도 같다). 경로를 주는 `file_open`·`file_save_as`·
`file_export`는 이 앱에서 막힌다. 경로가 엔진 안 가상 파일이라 디스크에 남지 않기 때문이다.

`file_import`는 디스크의 절대 경로를 받는다. main(`src/main/model-files.ts`)이 모델 파일과 거기 적힌 `.bin`·`.mtl`·그림만 읽고,
페이지(`Documents.mcpArgs`)가 엔진 FS에 두고 그 자리로 같은 `file.import`를 부른다. 네이티브 엔진은 디스크를 바로 보므로 경로를 그대로 넘긴다.
브라우저 판은 디스크를 못 읽어 막힌다.

## 검사

```sh
npm run check                        # tsc + vitest (경로 규칙, 변경 토픽, 열기·저장 거울, 배치 저장, 단축키)
npm run build
xvfb-run -a npx playwright test      # 리눅스. 맥·윈도는 npx playwright test
PRISM_E2E_TARGET=browser xvfb-run -a npx playwright test   # 같은 검사 묶음을 브라우저 판(Chromium WebGPU)으로
```

창 검사(`e2e/editor.spec.ts`)는 실제 Electron 창을 띄워 1단계 통과 기준을 본다: 기본 배치 비율, 엔진이 3D 뷰를 그림,
노드를 만들면 아웃라이너에 보임(변경 토픽), 다른 이름으로 저장, Ctrl+Z·Ctrl+Shift+Z, 탭을 끌어 옮긴 배치가 다시 켜도 남음,
저장한 파일 열기와 같은 경로에 다시 저장. CI(`web.yml`)는 소프트웨어 WebGPU(SwiftShader)로 돌리고 화면 사진을 남긴다.

## 게임 저장소에서 쓸 때

이 저장소는 게임 저장소에 서브모듈로 들어가 게임의 `tsc`가 함께 컴파일한다. `editor-app/`은 Electron·dockview를
쓰는 별도 앱이라 게임 빌드에 들어가면 안 된다. 게임 `tsconfig.json`의 `exclude`에 `editor-app`(서브모듈 경로 기준)을 넣는다.
