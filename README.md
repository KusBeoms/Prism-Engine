# Prism Engine

3D 게임용 재사용 엔진 코드 (TypeScript, three.js). 게임 레포 `client/src/engine/` 에 submodule 로 마운트된다.
기능은 플러그인 단위로 나뉘고, 사람이 쓰는 웹 에디터와 AI 에이전트가 쓰는 MCP 서버가 같은 명령 층을 쓴다. 작업 규칙은 [CLAUDE.md](CLAUDE.md).

| 경로 | 내용 |
|---|---|
| `kernel/` | 플러그인 로더, ECS, 스케줄러, 잡, 메시지 버스, 서비스, 명령·되돌리기, 프로파일러 |
| `plugins/` | 기능 플러그인(prism.kit, collision, city, gfx, world, bench, scene). `_template/`이 새 플러그인의 틀 |
| `editor/` | 웹 에디터 셸, 스키마로 만드는 입력 칸, MCP 브라우저 다리 |
| `mcp/` | MCP 서버(`npm run mcp`) |
| `world/` | 셀 좌표, 원점 이동 |
| `city/` | 도시 JSON 계약(schema·compiled·validate·terrain-codec), `gen/` 빌더, `editor/` 도시 에디터 |
| `kit/` | 로우폴리 팔레트·프리미티브·rng·merge, 색 공간 |
| `collision/` | 정적/동적 충돌체·데크 |
| `gfx/` | 품질 프로필, 그림자·반사·블룸·계측·GPU 타이머, three 호환 층, 벤치, `pipeline.ts` |

규칙: 이 디렉터리는 게임 코드(`core/ game/ systems/ data/ render/ …`)를 import 하지 않는다. 게임 데이터는 인자로 주입받는다.
검사는 게임 레포의 `client/tools/check-boundaries.mjs`.

## 게임에서 쓰기

지금까지의 코드는 그대로 동작한다. 아래는 고를 때만 켜진다.

```ts
import {createEngine} from './engine/kernel/index.js';
import {builtinPlugins} from './engine/plugins/index.js';
import {maybeOpenEditor} from './engine/editor/shell.js';

const engine = createEngine({plugins: builtinPlugins, host: {
  renderer, scene, camera: () => activeCamera,
  pipeline,                 // createGraphicsPipeline(...)의 반환값(측정·벤치용)
  bench,                    // {shots(), apply(shotId, 'day'|'dusk'|'night')} 벤치 카메라 자리
  floatingOrigin: false,    // true면 카메라를 따라 원점을 옮긴다(카메라가 scene 자식이어야 함)
}});
maybeOpenEditor(engine);    // 주소에 ?editor=1이 있을 때만 에디터를 연다(F2로 숨기기)
// requestAnimationFrame 안에서: engine.frame(now)
```

주소 옵션: `?editor=1` 에디터, `?bench=1` 벤치 바로 시작, `?color=srgb` 올바른 색 관리(팔레트 hex를 sRGB로 읽음), `?mat=prism` 엔진 BRDF(PrismMaterial)로 그리기, `?gallery=materials` 재질 구 갤러리, `?hdr=1` HDR 후처리(반정밀 렌더 타깃, 블룸, 톤매핑, 자동 노출, FXAA), `?tonemap=agx|aces|neutral|reinhard|none`, `?ev=1.5` 노출 보정, `?autoexp=1` 자동 노출, `?postview=hdr|bloom|luminance` 후처리 디버그 화면, `?ibl=1` 환경광(IBL), `?sky=1` 하늘 돔, `?taa=1` TAA(HDR 켰을 때), `?path=pbr` 엔진 렌더 경로 한꺼번에 켜기, `?lights=glow` 빛나는 메시에서 밤 조명 뽑기(`?mat=prism`과 함께), `?csm=1` 캐스케이드 그림자(`?mat=prism`과 함께).

## MCP로 에이전트 붙이기

1. `npm run mcp` (또는 `node mcp/server.mjs --read-only`). stderr에 토큰과 게임 주소에 붙일 값이 찍힌다.
2. 게임을 `?editor=1&mcpToken=<토큰>`으로 연다. 에디터가 `ws://127.0.0.1:7357`로 붙는다.
3. 에이전트 설정 예(Claude Code): `claude mcp add prism -- node /경로/mcp/server.mjs --token <고정 토큰>`

서버는 127.0.0.1에서만 열고, 토큰과 Origin(localhost만)을 확인한다. 도구는 엔진 명령 그대로이고, 상태를 바꾼 도구는 `history_undo`로 되돌린다.

### 도구 목록

| 플러그인 | 도구 |
|---|---|
| 커널 | `history_undo`, `history_redo`, `history_list`, `profiler_get` 등 커널 명령 |
| prism.gfx | `gfx_getEffects`, `gfx_setEffects`, `gfx_setQuality`, `gfx_setColorMode`, `gfx_metrics`, `gfx_furnace`(BRDF 백색로 검사), `gfx_getPost`, `gfx_setPost`(톤매핑·노출·블룸·FXAA·TAA) |
| prism.material | `material_list`, `material_get`, `material_set`, `material_reset`, `material_apply`, `material_debugView`, `material_status` |
| prism.render | `render_getPath`, `render_setPath`(classic, pbr: 품질 프로필에 맞춰 효과를 한꺼번에 켜고 끈다) |
| prism.lights | `lights_status`, `lights_list`, `lights_add`, `lights_clear`, `lights_fromGlow`(빛나는 메시에서 광원 뽑기), `lights_setNight`(밤 배율 자동·수동) |
| prism.shadows | `shadows_get`, `shadows_set`(캐스케이드 그림자: 조각 수, 지도 크기, 거리, 분할, 여유 값, 먼 조각 캐시) |
| prism.env | `env_get`, `env_set`, `env_rebuild`, `env_probe`(한 방향의 조도·사전 필터 휘도) |
| prism.scene | `scene_list`, `scene_get`, `object_create`, `object_transform`, `object_setVisible`, `object_delete`, `camera_get`, `camera_set`, `render_screenshot` |
| prism.world | `world_origin`, `world_toCell`, `world_setRebaseThreshold` |
| prism.bench | `bench_run`, `bench_status`, `bench_result`, `bench_compare` |

정확한 목록과 입력 스키마는 MCP `tools/list`가 돌려준다(명령에서 자동으로 만든다). 각 플러그인의 `plugin.json`에도 적혀 있다.

## 렌더링: BRDF와 재질

- `gfx/glsl/brdf.ts`(GLSL)와 `gfx/brdf.ts`(CPU)는 같은 식이다: GGX 분포, 높이 상관 Smith 가시성, Schlick 프레넬, Lambert 디퓨즈, DFG LUT를 쓴 다중 산란 에너지 보정. 브라우저 테스트가 둘의 값을 비교한다.
- 재질은 팔레트 색마다 거칠기·금속도·반사율·발광을 정하는 표(`gfx/material-table.ts`)로 정한다. 지오메트리는 지금처럼 정점색으로 굽고, PrismMaterial이 정점색에서 팔레트 칸을 찾는다.
- 에디터의 "재질" 탭이나 `material_set`으로 값을 바꾸면 다시 굽지 않고 바로 화면이 바뀐다.

## 렌더링: HDR 후처리

`?hdr=1`이나 `gfx_setEffects {hdr: true}`로 켠다. 장면을 반정밀(HalfFloat) 타깃에 선형으로 그리고, 13탭 다운샘플과 텐트 업샘플 블룸 사슬(최대 6단), 로그 휘도 64→1 축소와 시간 적응 자동 노출, 톤매핑(ACES, AgX, Khronos PBR Neutral, Reinhard), sRGB 변환, FXAA 순서로 마친다. 톤매핑 함수는 `gfx/post/tonemap.ts`에 GLSL과 CPU 두 벌이 있고, 브라우저 테스트가 둘의 값을 맞춘다. 설정은 `gfx_setPost`로 바꾸고 되돌릴 수 있다. 기본은 꺼져 있어 기존 화면은 그대로다.

## 렌더링: TAA

HDR 경로에서 `?taa=1`이나 `gfx_setPost {taa: true}`로 켠다. 매 프레임 투영 행렬을 할턴(2,3) 8점으로 반 픽셀 안쪽만큼 흔들어 그리고, 깊이로 이전 프레임 위치를 되짚어 기록 버퍼(반정밀, 핑퐁)에서 캐트멀롬 5탭으로 읽는다. 3×3 이웃의 YCoCg 평균·분산 상자로 기록을 잘라 유령 자국을 줄이고, 움직임이 크면 기록 비중(`taaFeedback`, 기본 0.9)을 낮춘다. 크기가 바뀌거나 카메라가 순간 이동하면 기록을 버린다. 블룸·노출·톤매핑은 TAA가 끝난 버퍼에서 한다. 물체 움직임 벡터는 아직 없어서 움직이는 물체에는 약간 번짐이 남는다.

## 렌더링: 렌더 경로

`render_setPath {path: "pbr"}`나 `?path=pbr`로 엔진 BRDF, HDR 후처리, 환경광, 밤 조명, 캐스케이드 그림자, TAA를 한꺼번에 켠다. 품질 프로필에 따라 묶음이 다르다: desktop은 TAA, 밤 조명 1024개, 그림자 조각 4개(2048, 250m), mobile은 TAA 대신 FXAA, 밤 조명 256개, 그림자 조각 2개(1024, 120m), power는 classic과 같다. 프로필이 바뀌면 같은 경로로 다시 맞춘다. 묶음 전체가 되돌리기 한 번에 돌아간다(명령 안에서 부른 명령의 되돌리기를 커널이 하나로 묶는다). 기본 경로는 classic이라 게임 화면은 그대로다.

## 렌더링: 밤 조명

가로등 머리, 창문, 네온처럼 빛나는 정점색 메시를 3m 칸으로 묶어 칸마다 점광원 하나(무게중심, 평균 색)를 둔다(`lights_fromGlow`). 손으로 더할 수도 있다(`lights_add`). 광원은 최대 1024개이고, 월드 XZ 격자(기본 16m 칸, 한 축 최대 128칸)에 칸마다 16개까지 담아 텍스처 두 장으로 PrismMaterial에 넘긴다. 픽셀은 자기 칸의 광원만 돌아서 광원 수가 늘어도 비용이 칸당 16개로 묶인다. 칸이 넘치면 칸 중심에서 가깝고 밝은 것부터 남기고 빠진 수를 `lights_status`가 알려 준다. 감쇠는 반경에서 0이 되는 창 함수(UE4와 같은 꼴)다. 밤 배율은 자동이면 하늘·안개 밝기에서 정해서 낮에는 꺼지고 밤에는 켜진다(`lights_setNight`로 고정 가능). 그림자는 아직 없다.

## 렌더링: 캐스케이드 그림자

`?csm=1`이나 `shadows_set {on: true}`로 켠다. 카메라 앞을 2~4 조각으로 나누고(로그와 균등 분할을 `lambda`로 섞는다), 조각마다 해 방향 정사영 깊이 지도를 아틀라스 한 장에 그린다. 조각 크기는 꼭짓점 경계 구로 정해서 카메라가 돌아도 바뀌지 않고, 중심을 빛 공간 텍셀에 맞춰 걸을 때 그림자 가장자리가 반짝이지 않는다. PrismMaterial은 시점 깊이로 조각을 고르고, 법선 쪽으로 텍셀만큼 밀어 여드름을 줄인 뒤 4×4 쌍선형 PCF로 읽는다. 조각 경계는 섞고 마지막 조각 끝은 서서히 뺀다. 먼 조각은 덜 자주 다시 그린다(`cache`, 조각 i는 2^i 프레임마다, 해가 돌거나 조각 반지름의 1/4 넘게 움직이면 바로): 멈춰 있으면 프레임마다 평균 1.9조각만 그리고, 셰이더는 각 조각을 그린 때의 행렬로 읽으며 조각 밖으로 나간 점은 다음 조각에서 읽는다. 그릴 때는 그 조각의 깊이만 지운다. 그림자를 드리우지 않는 것은 투명, 빛나는 재질, 하늘 돔이다. three 재질(classic 경로)은 예전 그림자 지도를 그대로 쓴다. `material_debugView {view: "cascade"}`로 조각을 색으로 본다. 메모리는 조각 4개·2048이면 80MB(색 1바이트 + 깊이 4바이트)다.

## 렌더링: 환경광(IBL)

`?ibl=1`이나 `env_set {on: true}`로 켠다. 장면의 반구광·방향광·안개에서 해석적 하늘(`gfx/ibl/sky-model.ts`)을 만들고, 위·아래 반구 조도가 반구광 색과 같도록 크기를 맞춘다. 그래서 켜도 전체 밝기는 그대로고 방향에 따른 분포만 바뀐다. 해 원반은 방향광이 맡으므로 하늘에는 달무리만 넣는다.

- 디퓨즈: 하늘을 SH 9계수로 투영하고 코사인 합성곱한 조도(`gfx/ibl/sh.ts`).
- 스펙큘러: 팔면체 사상 아틀라스에 거칠기 6단계로 GGX 사전 필터(`gfx/ibl/prefilter.ts`)하고, DFG LUT와 곱한다(split-sum). 큐브맵·PMREM을 쓰지 않아 r128과 최신 three에서 같게 돈다.
- 광원이 바뀔 때만 CPU에서 다시 굽는다(시간은 `env_get`의 buildMs). `?sky=1`은 같은 하늘을 배경 돔으로 그려 반사와 배경이 맞는다.

## 검사

`npm install && npm run check` (타입 검사, 테스트, plugin.json 일치).
