# 게임 코드용 Prism Engine API

게임 코드가 엔진을 다루는 길은 **명령** 하나다. 에디터(사람), MCP(AI 에이전트), 게임 코드가 같은 명령을 같은 JSON 인자로 부른다.
그래서 에디터에서 할 수 있는 일은 게임 코드에서도 할 수 있고, 되돌리기 기록과 인자 검사도 똑같이 지난다.

| 파일 | 무엇 | 누가 만드나 |
|---|---|---|
| [commands.md](commands.md) | 모든 명령의 설명·인자·결과 (사람이 읽는 목록) | `tools/gen-api.mjs`가 만든다 |
| [prism-api.json](prism-api.json) | 같은 내용을 기계가 읽는 꼴로: 명령 이름, MCP 도구 이름, 설명, 입력 JSON Schema, 결과 스키마(`x-result`) | `tools/gen-api.mjs`가 만든다 |
| [`engine/bindings/ts/prism-api.d.ts`](../../engine/bindings/ts/prism-api.d.ts) | TS 타입: 명령 이름 → 인자·결과. 코드 편집기 자동완성이 이걸 읽는다 | `tools/gen-api.mjs`가 만든다 |
| [`engine/bindings/ts/prism.ts`](../../engine/bindings/ts/prism.ts) | 게임 코드용 TS 클라이언트 | 손으로 쓴다 |
| [`engine/include/prism/gfx/render_settings.hpp`](../../engine/include/prism/gfx/render_settings.hpp) | C++ 그리기 설정과 `RenderMode` | 손으로 쓴다 (문서 주석) |

만든 파일은 손으로 고치지 않는다. 명령의 설명과 스키마(C++ 코드 안)를 고치고 다시 만든다.

## 부르는 법

### TypeScript (웹, Electron)

```ts
import {prismFromWasm} from '<prism-engine>/engine/bindings/ts/prism.js';

const module = await createPrismViewer({canvas, arguments: ['--host']}); // WASM 엔진
const prism = prismFromWasm(module);

prism.call('scene.create', {shape: 'box'});   // 이름과 인자가 자동완성되고 타입 검사된다
const r = prism.tryCall('scene.list');        // 던지지 않고 {ok, result | error}
```

- `call`은 실패하면 `PrismError`를 던진다(`command`, `reason`). `tryCall`은 값으로 돌려준다.
- 게임 코드가 부른 명령은 `origin: "script"`로 기록된다. 에디터에서 한 일과 같은 되돌리기 기록에 들어간다.
- 읽는 명령은 모두 스키마에 `x-result`가 있어 결과 타입이 정해져 있다. 바꾸는 명령은 `x-result`가 있는 것만 정해져 있고, 나머지는 `unknown`이다.

### C++ (네이티브)

```cpp
#include "prism/editor/editor.hpp"

// 앱이 만든 커널과 에디터 코어 (prism_viewer와 같은 구성)
prism::Kernel kernel;
prism::editor::Editor editor(kernel);

std::string error;
prism::editor::Json r = editor.run("render.mode", prism::editor::Json::parse(R"({"mode":"raytracing"})"), "script", &error);
if (!error.empty()) { /* 인자가 틀렸거나 명령이 실패함 */ }
```

C ABI(`engine/include/prism/plugin_abi.h`)로도 같은 명령을 부른다. 돌려준 문자열은 `{"ok":true,"result":...}` 또는 `{"ok":false,"error":"..."}`이다.

```c
char* r = prism_command_call_as("render.mode", "{\"mode\":\"raytracing\"}", "script");
/* ... */
prism_string_free(r);
```

### MCP

도구 이름은 명령 이름의 `.`을 `_`로 바꾼 것이다: `render.mode` → `render_mode`. 인자는 같다.

## 그리기 방식: 래스터 · 레이트레이싱 · 경로 추적

그리기 방식은 하나의 값 `mode`로 고른다.

| `mode` | 뜻 | 쓰는 곳 |
|---|---|---|
| `"raster"` | 래스터만. 그림자 지도, 프로브 GI, 환경 지도 | 기본값. 가장 빠르고 모든 품질 단계에서 돈다 |
| `"raytracing"` | 레이트레이싱. 화소마다 간접광 광선(픽셀 GI)과 광선 그림자·반사·가림 | 게임의 고품질 그래픽 설정 |
| `"path_tracing"` | 경로 추적 레퍼런스. 카메라가 멈춰 있으면 표본이 쌓여 정답 그림에 다가간다 | 사진 모드, 비교용. 실시간 게임용이 아니다 |

```ts
prism.render.setMode('raster');        // 끔
prism.render.setMode('raytracing');    // 레이트레이싱
prism.render.setMode('path_tracing');  // 경로 추적

const s = prism.render.mode();         // {mode, active, quality, reason?}
if (s.active !== s.mode) console.log(s.reason);
```

```cpp
// C++: 설정 값을 직접 다룰 때 (명령 render.mode와 같은 일)
prism::gfx::RenderSettings s = editor.render_settings();
s.mode = prism::gfx::RenderMode::RayTraced;  // Raster, RayTraced, PathTraced
```

- `mode`는 씬에 저장되고, 바꾸면 되돌리기 기록 하나가 된다.
- **품질 단계가 막을 수 있다.** 품질 `web`·`low`에서는 레이트레이싱을 쓰지 않는다. 그때 `active`는 `"raster"`이고 `reason`에 이유가 있다. 브라우저 기본 품질은 `web`이라, 웹에서 레이트레이싱을 쓰려면 `prism.render.setQuality('high')`(또는 `medium`)를 먼저 부른다.
- `classic` 그리기 경로에서도 `active`는 `"raster"`다.
- 레이트레이싱 세부 값(`rt_sun_angle`, `rt_reflections`, `rt_ao`, `rt_ao_rays`, `rt_gi_resolution` 등)과 경로 추적 튕김 수(`path_bounces`)는 `render.settings`로 바꾼다. 이 값들은 방식을 고르지 않고, 고른 방식을 조절만 한다.
- 예전 첫 레이트레이싱 방식(화소마다 간접광 없이 프로브만 쓰던 것)은 고를 수 없다. 레이트레이싱은 늘 픽셀 GI를 쓴다.

## 자동완성과 다른 도구

- **TS 코드 편집기:** `engine/bindings/ts/prism-api.d.ts`를 편집기(예: Monaco의 `addExtraLib`)에 넣으면 `prism.call('` 뒤에 명령 이름이, 인자 객체 안에 칸 이름·설명·범위가 뜬다.
- **다른 언어·도구:** `prism-api.json`의 `commands[].schema`는 JSON Schema(draft 7 꼴)다. `x-`로 시작하는 칸은 엔진 표시다(`x-readonly`, `x-undo`, `x-result` 등, 뜻은 `engine/include/prism/editor/editor.hpp` 머리 주석).
- **엔진 안에서:** 명령 `kernel.commands`가 같은 목록을, `help.docs`가 마크다운 문서를 돌려준다.

## 문서 다시 만들기

```sh
cmake --preset native && cmake --build --preset native
node tools/gen-api.mjs            # docs/api/commands.md, docs/api/prism-api.json, engine/bindings/ts/prism-api.d.ts
node tools/gen-api.mjs --check    # 바뀐 것이 있으면 실패 (CI clang 작업이 돌린다)
```

`tools/gen-api.mjs`는 `prism_api_dump`(3D 뷰 앱과 같은 명령을 등록하고 정의만 찍는 실행 파일)의 출력을 읽는다.

## 명령을 더할 때

- 설명(`description`)에는 무엇을 하는지와 결과를, 인자마다 `title`과 범위(`minimum`·`maximum`·`enum`)를 적는다. 그대로 문서와 자동완성 도움말이 된다.
- 게임 코드가 결과를 읽는 명령이면 스키마에 `"x-result"`(결과의 JSON Schema)를 단다. TS 결과 타입이 생긴다.
- 그 뒤 `node tools/gen-api.mjs`로 세 파일을 다시 만들어 같은 PR에 넣는다.
