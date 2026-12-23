// 게임 실행기: 에디터의 플레이 단추와 내보낸 앱이 같이 쓴다. 에디터 UI에는 기대지 않는다.
// 입력: 엔진 손잡이, 3D 캔버스, 2D 화면을 올릴 자리, 푼 프로젝트. 출력: 끝내는 함수.
import type {Engine} from '../app/engine.js';

/** 푼 .prism: project.json과 그 안의 파일을 읽는 함수 */
export interface GameProject {
  /** project.json을 읽은 값 */
  manifest: Record<string, unknown>;
  /** 프로젝트 안 경로(예: scripts/player.ts)의 내용. 없으면 null */
  read(path: string): Uint8Array | null | Promise<Uint8Array | null>;
}

export interface GameError {
  message: string;
  /** 오류가 난 스크립트 파일과 줄 */
  file?: string;
  line?: number;
  /** 오류가 난 노드 */
  node?: number;
}

export interface GameOptions {
  engine: Engine;
  canvas: HTMLCanvasElement;
  /** 게임 2D 화면(iframe)을 올릴 자리. 캔버스 위에 겹쳐 둔 요소 */
  uiRoot: HTMLElement;
  project: GameProject;
  onError(e: GameError): void;
}

export interface GameHandle {stop(): void}

/** 프로젝트를 게임으로 돌린다. engine에는 씬이 이미 열려 있어야 한다. */
export function startGame(opts: GameOptions): GameHandle {
  void opts;
  return {stop() {}};
}
