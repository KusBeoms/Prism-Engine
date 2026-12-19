// 빌드한 앱의 2D 화면에서 쓰는 엔진 API (prism_app이 문서보다 먼저 넣는다).
export interface PrismFrame {
  frame: number;
  frame_ms: number;
  fps: number;
  width: number;
  height: number;
}
export interface PrismTopics {
  frame: PrismFrame;
}
export interface PrismApi {
  /** 엔진 명령을 부른다(에디터·MCP와 같은 명령). 실패하면 Error로 거부된다 */
  call<T = unknown>(name: string, args?: Record<string, unknown>): Promise<T>;
  /** 토픽을 구독한다. 엔진은 값이 바뀌었을 때만, 1초에 몇 번 보낸다. 끊는 함수를 돌려준다 */
  on<K extends keyof PrismTopics>(topic: K, fn: (data: PrismTopics[K]) => void): () => void;
}
declare global {
  interface Window {
    prism: PrismApi;
  }
}
