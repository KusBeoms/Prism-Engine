# CLAUDE.md

Prism Engine에서 일하는 AI 에이전트와 사람이 함께 지킬 규칙이다.
기여 절차는 [CONTRIBUTING.md](CONTRIBUTING.md)를 따르고, 라이선스는 MIT([LICENSE](LICENSE))다.
엔진 코드는 C++23 한 벌이다. 네이티브는 Vulkan(macOS는 Metal)으로, 웹은 같은 코드를 Emscripten(WebAssembly)과 WebGPU로 빌드한다.
TypeScript(three.js WebGL2) 판은 멈췄다. 지금 게임이 쓰는 동안 고장만 고치고 새 기능은 C++에만 더한다.
TS 판에서 만들다 멈춘 기능은 [docs/ts-reference/](docs/ts-reference/)에 패치로 남겨 두었다. C++로 옮길 때 참고만 한다.

이 엔진이 있는 이유는 넓은 오픈월드와, 자세하면서도 아주 넓은 도심을 효율적으로 처리하는 것이다.
기능을 고르거나 설계를 정할 때 규모(스트리밍, 컬링, LOD, 메모리)를 막지 않는 쪽을 먼저 고른다.

## 엔진은 기능 단위 플러그인으로 나뉜다

모든 기능은 플러그인 하나로 만든다. ROS의 노드처럼 플러그인끼리는 토픽(발행·구독)과 서비스(요청·응답)로만 대화한다.
다만 모두 같은 프로세스 안에서 돌기 때문에, 나누어도 느려지지 않아야 한다.

- 커널(`engine/src/kernel/`)은 작게 둔다: 플러그인 로더, ECS, 잡 시스템, 메시지 버스, 명령 층, 리소스 핸들, 로그와 계측만.
- 플러그인끼리 다른 플러그인의 내부 파일을 import하지 않는다. 공개된 컴포넌트, 토픽, 서비스, 명령만 쓴다.
- 에디터 화면도 같다: 기능은 UI API(`@prism/editor`)와 자기 폴더만 가져다 쓰고, 다른 기능과는 명령과 토픽으로만 이어진다(`editor-app/tests/features.test.ts`가 막는다). 배치에 남는 창 id는 바꾸지 않는다.
- 데이터는 ECS 컴포넌트로 복사 없이 함께 쓴다. 시스템은 읽는 컴포넌트와 쓰는 컴포넌트를 선언하고, 잡 시스템이 그걸 보고 병렬로 돌린다.
- 매 프레임 도는 코드(핫 패스)에는 네트워크, 프로세스 간 통신, JSON 직렬화, 문자열 조회, 엔티티마다 가상 호출, 메시지마다 메모리 할당을 넣지 않는다.
- 플러그인 경계를 넘는 호출은 엔티티마다가 아니라 시스템마다 프레임당 한 번 묶어서 한다.
- 프로세스 밖으로 나가는 건 도구뿐이다: MCP 서버, 원격 에디터, 에셋 쿠커, 프로파일러 뷰어.
- 플러그인은 C ABI(`engine/include/prism/plugin_abi.h`, `prism_plugin_v1`)로 경계를 잡는다. 네이티브 개발 빌드는 dlopen과 핫 리로드, 출시 빌드와 웹 빌드는 정적 링크로 묶는다. WASM 동적 링크는 쓰지 않는다.
- 플러그인은 CMake에서 `prism_add_plugin()`으로 만들고 실행 파일에 `prism_link_plugins()`로 넣는다.
- 엔진 코드에는 Vulkan이나 WebGPU 타입을 쓰지 않는다. GPU는 `prism::gpu`(RHI)로만 다루고, 백엔드 코드는 `engine/src/gpu/<백엔드>/` 안에만 둔다.

## 가장 중요한 규칙: 기능, 에디터, MCP는 한 변경에서 같이 바뀐다

엔진 기능을 추가하거나 바꾸면 같은 PR 안에서 에디터 UI와 MCP 도구도 함께 고친다.
셋 중 일부만 바뀐 PR은 합치지 않는다.

이 규칙을 지키기 쉽도록 모든 편집은 명령 층을 거친다.

- 엔진 상태를 바꾸는 일은 명령(Command)으로만 한다. 명령은 이름, 입력 스키마(JSON Schema), 실행, 되돌리기를 가진다.
- 에디터 UI(사람)와 MCP 도구(AI 에이전트)는 같은 명령을 부른다. 에디터나 MCP 쪽에 엔진 로직을 따로 쓰지 않는다.
- 에디터의 속성 입력 칸과 MCP 도구의 입력 스키마는 같은 명령 스키마에서 만든다.
- 되돌리기·다시 하기 기록은 하나이고, 에디터와 MCP가 같이 쓴다.
- MCP 도구 이름과 스키마는 웹 판과 네이티브 판이 같다. 에디터(Electron 창과 그 브라우저 판)는 `mcp/server.mjs` 웹소켓 다리로 엔진의 `prism_command_call(name, json)`을 부르고, 창 없는 네이티브는 stdio MCP 서버(`prism_mcp`)가 같은 함수를 부른다.

### 에디터는 어느 화면인가

이 문서에서 "에디터"는 Electron 창(`editor-app/`)이다. 같은 코드를 브라우저 판으로도 낸다(`npm run build:web`, 파일은 고르기·내려받기).
C++ Dear ImGui 화면(`engine/src/ui/`, `prism_viewer`)은 성능·알림 같은 런타임 디버그 화면으로 줄였다. 예전 편집 패널은 `prism_viewer --edit-panels`로만 켠다.

| 바꾸는 것 | 고칠 곳 |
|---|---|
| 새 창(패널)이나 새 기능의 창 | 기능 폴더 하나: `editor-app/src/features/<이름>/index.ts`, C++ 플러그인이면 `engine/plugins/<이름>/editor/index.ts`. 창·메뉴·작업 공간을 거기서 선언하면 빌드가 찾아 붙인다([쓰는 법](docs/guide/editor-features.md)). ImGui 쪽 자리는 스키마 `x-panel`로 저절로 생기는 플러그인 패널이면 된다(`tools/check-ui-coverage.mjs`) |
| 예전 ImGui 편집 패널의 고장 | 같은 기능이 `editor-app/`에 있으면 그쪽을 고친다. ImGui에만 남은 창은 고장만 고친다 |
| 3D 뷰 안 손잡이·오버레이 | 엔진(`engine/src/ui/viewport*.cpp`). 두 화면이 같이 쓴다(`EditorUi::host_mode`) |
| 런타임 디버그 화면(성능·알림) | ImGui(`EditorUi::draw_debug`). 게임 빌드(`prism_app`)에는 들어가지 않는다 |
| 명령·스키마 | 엔진. 에디터, 디버그 화면, MCP가 같은 명령을 부른다 |

### 기능을 추가하거나 바꿀 때 체크리스트

- [ ] 엔진 기능을 맞는 플러그인에 구현했다. 새 기능이면 새 플러그인을 만들고 `prism_add_plugin()`으로 빌드에 넣었다
- [ ] 플러그인 기술(`PrismPluginV1`)에 이름, 버전, 엔진 API 버전, 의존 플러그인을 적었고, 명령마다 설명과 입력 스키마를 달았다
- [ ] 네이티브(Vulkan)와 웹(WebGPU) 둘 다 빌드되고 테스트가 돈다. 한쪽에서 못 하는 기능은 계획서의 대체 경로를 따로 만들었다
- [ ] 에디터 패널과 MCP 도구는 그 플러그인 폴더 안(`editor/`, `mcp/`)에 두었다
- [ ] 핫 패스에 프로세스 간 통신, 직렬화, 프레임마다 할당이 없고, 플러그인별 CPU·GPU 시간이 프로파일러에 보인다
- [ ] 상태를 바꾸는 부분을 명령으로 만들었다 (실행, 되돌리기, 입력 스키마)
- [ ] 에디터: 사람이 쓸 수 있는 UI(패널, 인스펙터 칸, 단축키, 도움말)를 추가하거나 고쳤다
- [ ] MCP: 같은 명령을 부르는 도구를 추가하거나 고쳤고, 도구 설명과 결과 형식을 적었다
- [ ] 씬 JSON 저장·불러오기에 새 값이 들어가고, 예전 파일도 읽힌다 (형식 버전을 올림)
- [ ] 되돌리기·다시 하기가 에디터와 MCP 양쪽에서 된다
- [ ] 셰이더·재질을 바꿨다면 핫 리로드로 실행 중에 다시 불러와진다. 셰이더는 WGSL 한 벌이고 SPIR-V 변환과 검사(naga, spirv-val)를 통과한다
- [ ] 새 렌더 패스에는 GPU 시간 측정 구간과 이름을 달아 프로파일러 오버레이에 보인다
- [ ] 화면이 바뀌었다면 렌더 회귀 테스트의 기준 이미지를 갱신하고 이유를 PR에 적었다
- [ ] 새 에셋 종류라면 가져오기 경로(glTF, KTX2)와 에디터 미리보기, MCP 가져오기 도구를 같이 두었다
- [ ] 월드 데이터는 셀 단위로 저장하고 불러온다. 한 셀만 바뀌면 그 셀만 다시 만든다
- [ ] 위치는 셀 원점 기준 좌표로 다루고, 렌더링은 카메라 중심 좌표로 한다 (먼 곳에서 떨림 방지)
- [ ] 큰 도시 벤치마크에서 프레임 시간과 메모리가 예산 안에 있다
- [ ] 물리·애니메이션·오디오 값이라면 에디터에서 재생·정지·편집되고 MCP로도 읽고 바꿀 수 있다
- [ ] 명령을 더하거나 바꿨다면 `node tools/gen-api.mjs`로 API 문서(`docs/api/`)와 TS 타입(`engine/bindings/ts/prism-api.d.ts`)을 다시 만들었다. 결과가 정해진 명령은 스키마에 `x-result`를 달았다
- [ ] CONTRIBUTING.md의 PR 확인 항목을 채웠다 (콘솔 에러 없음, 전후 스크린샷, 전후 프레임 시간, 새 의존성 이유)

## 폴더 역할

| 경로 | 역할 |
|---|---|
| `engine/include/prism/` | 공개 헤더. `plugin_abi.h`(플러그인 C ABI), `kernel/`, `gpu/`(RHI), `math.hpp`, `world/`(카메라, 셀 좌표) |
| `engine/src/kernel/` | 로그, 명령 층, 메시지 버스, 플러그인 로더 |
| `engine/src/gpu/` | RHI 백엔드. `vulkan/`(네이티브), `metal/`(macOS), `webgpu/`(웹) |
| `engine/plugins/` | 기능 플러그인 하나당 폴더 하나. `ui/`는 게임 2D 화면(HTML·CSS·TS) 목록과 상태 값. 엔진 앱에 기본으로 붙는 플러그인은 `PRISM_ENGINE_PLUGINS` |
| `engine/apps/` | 실행 파일. `triangle/`과 `scene/`은 두 백엔드가 같은 그림을 그리는지 보는 검사 장면, `compute/`는 계산 셰이더·3D 텍스처 검사, `app/`은 내보낸 게임의 플레이어 `prism_app`(3D 창 + 투명 웹뷰 2D 화면, 맥은 Metal, 윈도우·리눅스는 Vulkan), `host/`는 Electron 에디터가 띄우는 네이티브 엔진 호스트, `common/`은 검사 앱 공용 도구(PNG, 웹 페이지) |
| `engine/tests/` | C++ 테스트(ctest). GPU 테스트는 `gpu` 라벨을 단다 |
| `shaders/` | 공용 WGSL 셰이더. 네이티브 빌드가 SPIR-V로 바꾼다. 네이티브 전용 패스(광선 질의, 메시 셰이더)만 GLSL 4.60을 쓴다 |
| `cmake/` | `prism_add_plugin`, `prism_add_shaders` 같은 빌드 함수 |
| `editor-app/` | 에디터(Electron, HTML·CSS·TS). Unity식 화면 구조, WASM 엔진이나 네이티브 엔진 호스트를 3D 뷰에 띄움. 브라우저 판(`dist/web`)도 같은 코드 |
| `net/` | 온라인 게임의 중계 서버 `relay.mjs`. 의존성 없는 파일 하나라 그대로 서버에 올린다 |
| `docs/guide/` | 기술 문서(빌드, 에디터 쓰는 법, MCP, 렌더링, TS 판). 상위 README는 여기로 잇는다 |
| `docs/media/` | README 그림·움직이는 그림(GIF·SVG). 파일 하나 수 MB 안 |
| `docs/api/` | 게임 코드용 공개 API 문서. `README.md`는 손으로 쓰고, `commands.md`·`prism-api.json`은 `tools/gen-api.mjs`가 명령 정의에서 만든다 |
| `engine/bindings/ts/` | 게임 코드용 TS 클라이언트 `prism.ts`와 만든 타입 `prism-api.d.ts` |
| `docs/ts-reference/` | 멈춘 TS 판의 미완성 기능 패치. 참고용이고 빌드하지 않는다 |
| `gfx/ collision/ city/ kit/ kernel/ plugins/ editor/ mcp/ world/` | TS 판. 게임이 C++(WASM) 판으로 넘어갈 때까지 유지만 한다. `editor/`와 `mcp/`는 웹에서 계속 쓴다 |

## 검사와 테스트

- C++: `cmake --preset native && cmake --build --preset native && ctest --preset native`. 경고는 CI에서 오류로 본다.
- C++ 빌드에는 CMake 3.25 이상, Ninja, clang 18 이상(또는 gcc 13 이상), Vulkan 헤더, `naga`(cargo install naga-cli), `spirv-val`이 필요하다. GPU 테스트는 GPU가 없으면 lavapipe(Mesa 소프트웨어 Vulkan)로 돌고, Vulkan 장치가 아예 없으면 건너뛴다.
- 웹 빌드는 Emscripten(emdawnwebgpu)으로 CI에서 하고, 헤드리스 Chrome의 WebGPU로 같은 그림 검사(삼각형, 장면)를 돈다. 새 검사 앱은 `prism_web_check_app`으로 만들고 `engine/tests/web/run_web_check.mjs`로 돌린다.
- GPU 테스트는 Vulkan 검증 레이어 오류가 0개여야 통과한다.
- 새 에디터: `cd editor-app && npm install && npm run check`. 창 검사는 웹 엔진 빌드 뒤 `npm run build && xvfb-run -a npx playwright test`. 같은 검사 묶음을 브라우저 판으로도 돈다: `PRISM_E2E_TARGET=browser xvfb-run -a npx playwright test`.
- TS 판: `npm install` 후 `npm run check`(타입 검사, vitest, 플러그인 매니페스트 검사). TS 파일을 고쳤을 때만 필요하다.
- 실제 GPU가 필요한 측정(프레임 시간, 스크린샷)은 CI에서 못 돈다. 못 잰 값은 PR에 "측정 안 함"으로 적는다.
- MCP 도구 이름은 명령 이름의 점을 `_`로 바꾼 것이다(`scene.list` ⇄ `scene_list`). 명령 이름에는 `_`를 쓰지 않는다.
- API 문서: 네이티브 빌드 뒤 `node tools/gen-api.mjs`. CI(clang)는 `--check`로 문서가 명령 정의와 맞는지 본다.
- 위의 내용을 3~4번 반복해서 테스트한다

## 그 밖의 규칙

- 이 저장소는 게임 코드(`core/ game/ systems/ data/ render/ …`)를 import하지 않는다. 게임 데이터는 인자로 받는다.
- 상위 README.md에는 쓰는 사람이 느끼는 것(화면, 경험, 다른 엔진과의 차이, 사양)만 150줄 안팎으로 쓴다. 빌드법, 명령·도구 목록, 기능 세부 같은 기술 내용은 `docs/guide/`에 쓴다.
- 브랜치는 main에서 새로 만들고(예: `feat/ggx-brdf`), 커밋 메시지는 `종류: 요약` 형식으로 쓴다. 한 PR에는 한 가지 목적만 담는다.
- 셰이더는 `shaders/` 아래 WGSL 파일로 두고 맨 위에 입력과 출력을 주석으로 적는다. 정점 진입점은 `vs_main`, 조각 진입점은 `fs_main`으로 이름 붙인다.
- 좌표: 오른손, y 위쪽, 앞면은 반시계(CCW). 깊이는 reverse-Z(가까울수록 1, Greater 비교). 월드 위치는 double로 들고 GPU에는 카메라 상대 위치만 보낸다.
- C++: 헤더(`#include`)를 쓰고 C++20 모듈과 `import std`는 쓰지 않는다(Emscripten 지원이 고르지 않다). 예외는 플러그인 경계를 넘기지 않는다.
- 색은 선형 색공간에서 계산하고 출력할 때만 sRGB로 바꾼다.
- 매 프레임 새 객체를 만들지 말고 재사용한다.
- MCP 서버는 기본으로 localhost에서만 열고, 읽기 전용 모드로 시작할 수 있게 한다. 파일을 지우는 도구는 두지 않는다.
- 다른 프로젝트의 코드를 가져오면 출처와 라이선스를 PR 설명에 적는다. MIT와 함께 쓸 수 없는 라이선스(GPL 등)의 코드는 받지 않는다.
- vkLuauRunner 코드는 저장소에 LICENSE가 생기거나 작성자의 서면 확인을 받은 뒤에 가져온다.
