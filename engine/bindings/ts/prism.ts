// Prism Engine 게임 코드용 TS 클라이언트. 게임 코드는 이 파일 하나만 import한다.
//
// 엔진의 공개 API는 명령이다: 에디터(사람), MCP(AI 에이전트), 게임 코드가 같은 명령을 같은 JSON 인자로 부른다.
// 명령 이름·인자·결과 타입은 prism-api.d.ts에 있고(엔진에서 만든 파일), 이 파일은 그걸 타입 있는 함수로 감싼다.
//
//   import {prismFromWasm} from '<prism-engine>/engine/bindings/ts/prism.js';
//   const prism = prismFromWasm(module);              // createPrismViewer()가 돌려준 WASM 모듈
//   prism.render.setMode('raytracing');               // 'raster' | 'raytracing' | 'path_tracing'
//   prism.call('scene.create', {shape: 'box'});        // 아무 명령이나: 이름·인자가 자동완성된다
//
// 자세한 설명은 docs/api/README.md, 명령 목록은 docs/api/commands.md.
import {wasmCommandApi, type NativeCallResult, type PrismWasmModule} from '../../../editor/native-bridge.js';
import type {PrismArgs, PrismCommandName, PrismCommands, PrismResult} from './prism-api.js';

export type {PrismArgs, PrismCommandName, PrismCommands, PrismResult} from './prism-api.js';

/** 명령을 실제로 부르는 쪽. WASM 모듈(wasmCommandApi), 네이티브 다리, 테스트용 가짜가 모두 이 모양이다. */
export interface PrismTransport {
  /** origin: "script"(게임 코드), "editor"(사람), "mcp"(에이전트). 엔진이 MCP 규칙과 되돌리기 기록에 쓴다. */
  call(name: string, args: unknown, origin?: string): NativeCallResult;
}

/** 명령이 실패했을 때 던진다. 엔진이 돌려준 이유가 message에 들어간다. */
export class PrismError extends Error {
  constructor(readonly command: string, readonly reason: string) {
    super(`${command}: ${reason}`);
    this.name = 'PrismError';
  }
}

/** 그리기 방식 세 가지 */
export type RenderMode = 'raster' | 'raytracing' | 'path_tracing';
/** 그리기 방식 이름 목록 (UI에서 고를 때) */
export const RENDER_MODES: readonly RenderMode[] = ['raster', 'raytracing', 'path_tracing'];
/** render.mode의 결과 */
export type RenderModeState = PrismResult<'render.mode'>;

type ArgList<K extends PrismCommandName> =
  PrismCommands[K]['argsRequired'] extends true ? [args: PrismArgs<K>] : [args?: PrismArgs<K>];

/** 게임 코드가 쓰는 엔진 손잡이 */
export interface Prism {
  /** 명령을 부른다. 실패하면 PrismError를 던진다. */
  call<K extends PrismCommandName>(name: K, ...args: ArgList<K>): PrismResult<K>;
  /** 명령을 부르고 성공·실패를 값으로 돌려준다 (던지지 않는다). */
  tryCall<K extends PrismCommandName>(name: K, ...args: ArgList<K>):
    {ok: true; result: PrismResult<K>} | {ok: false; error: string};
  /** 그리기 */
  readonly render: {
    /** 지금 그리기 방식 (고른 것과 실제로 그리는 것) */
    mode(): RenderModeState;
    /**
     * 그리기 방식을 고른다. 씬에 저장되고 되돌리기 기록 하나가 된다.
     * - 'raster': 래스터만 (가장 빠름, 모든 품질 단계)
     * - 'raytracing': 레이트레이싱 (화소마다 간접광, 광선 그림자·반사·가림). 품질 high·medium에서만 실제로 켜진다
     * - 'path_tracing': 경로 추적 레퍼런스 (정답 비교용. 카메라가 멈춰 있으면 표본이 쌓인다)
     * 품질 단계(web·low)나 classic 경로가 막으면 결과의 active가 'raster'이고 reason에 이유가 있다.
     */
    setMode(mode: RenderMode): RenderModeState;
    /** 품질 단계를 바꾼다: 'low' | 'medium' | 'high' | 'web' */
    setQuality(profile: NonNullable<PrismArgs<'render.quality'>['profile']>): unknown;
  };
}

/** 부르는 쪽(transport)으로 Prism을 만든다. origin 기본값은 "script"(게임 코드). */
export function createPrism(transport: PrismTransport, origin = 'script'): Prism {
  const tryCall = (name: string, args?: unknown) => transport.call(name, args ?? {}, origin);
  const call = (name: string, args?: unknown) => {
    const r = tryCall(name, args);
    if (!r.ok) throw new PrismError(name, r.error);
    return r.result;
  };
  return {
    call: call as Prism['call'],
    tryCall: tryCall as Prism['tryCall'],
    render: {
      mode: () => call('render.mode') as RenderModeState,
      setMode: (mode) => call('render.mode', {mode}) as RenderModeState,
      setQuality: (profile) => call('render.quality', {profile}),
    },
  };
}

/** WASM 엔진 모듈(createPrismViewer가 돌려준 것)로 Prism을 만든다. */
export function prismFromWasm(module: PrismWasmModule, origin = 'script'): Prism {
  return createPrism(wasmCommandApi(module), origin);
}
