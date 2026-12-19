// 빌드한 앱의 2D 화면에서 쓰는 엔진 API (prism_app이 문서보다 먼저 window.prism을 넣는다).
// 명령 이름·인자·결과 타입은 엔진 명령 정의에서 만든 engine/bindings/ts/prism-api.d.ts를 그대로 쓴다.
// 그래서 에디터·MCP·게임 코드와 같은 명령이 같은 타입으로 자동완성된다.
//   /// <reference path="<prism-engine>/engine/apps/app/ui/prism.d.ts" />
import type {PrismArgs, PrismCommandName, PrismCommands, PrismResult} from '../../../bindings/ts/prism-api.js';

export interface PrismFrame {
  frame: number;
  frame_ms: number;
  fps: number;
  width: number;
  height: number;
}
export interface PrismTopics {
  /** 프레임 정보. 값이 바뀌었을 때만, 1초에 네 번까지 */
  frame: PrismFrame;
  /** 게임 상태 값(ui.state.set). 구독하면 지금 값 전부, 그다음은 바뀐 키만 프레임마다 한 번 */
  state: Record<string, unknown>;
}
type ArgList<K extends PrismCommandName> =
  PrismCommands[K]['argsRequired'] extends true ? [args: PrismArgs<K>] : [args?: PrismArgs<K>];

export interface PrismApi {
  /** 엔진 명령을 부른다(에디터·MCP와 같은 명령, origin "ui"). 실패하면 Error로 거부된다 */
  call<K extends PrismCommandName>(name: K, ...args: ArgList<K>): Promise<PrismResult<K>>;
  /** 토픽을 구독한다. 끊는 함수를 돌려준다 */
  on<K extends keyof PrismTopics>(topic: K, fn: (data: PrismTopics[K]) => void): () => void;
}
declare global {
  interface Window {
    prism: PrismApi;
  }
  const prism: PrismApi;
}
