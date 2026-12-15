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

주소 옵션: `?editor=1` 에디터, `?bench=1` 벤치 바로 시작, `?color=srgb` 올바른 색 관리(팔레트 hex를 sRGB로 읽음).

## MCP로 에이전트 붙이기

1. `npm run mcp` (또는 `node mcp/server.mjs --read-only`). stderr에 토큰과 게임 주소에 붙일 값이 찍힌다.
2. 게임을 `?editor=1&mcpToken=<토큰>`으로 연다. 에디터가 `ws://127.0.0.1:7357`로 붙는다.
3. 에이전트 설정 예(Claude Code): `claude mcp add prism -- node /경로/mcp/server.mjs --token <고정 토큰>`

서버는 127.0.0.1에서만 열고, 토큰과 Origin(localhost만)을 확인한다. 도구는 엔진 명령 그대로이고, 상태를 바꾼 도구는 `history_undo`로 되돌린다.

## 검사

`npm install && npm run check` (타입 검사, 테스트, plugin.json 일치).
