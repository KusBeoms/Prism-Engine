// 잡 시스템. 큰 배열을 나눠 처리하는 parallelFor와, worker에 보내는 무거운 작업을 다룬다.
// 지금은 메인 스레드 구현(InlineJobs)과 브라우저 worker 풀(WorkerJobs)이 있다.
// 군중·스트리밍처럼 무거운 플러그인은 WorkerJobs를 쓰고, 결과는 다음 프레임에 버스로 받는다.

export interface JobSystem {
  /** [0, count)를 grain 크기로 잘라 fn(start, end)을 부른다. 끝날 때까지 기다린다. */
  parallelFor(count: number, grain: number, fn: (start: number, end: number) => void): void;
  /** worker에서 돌릴 작업. 메인 스레드 구현에서는 그냥 바로 부른다. */
  submit<T, R>(kind: string, payload: T, transfer?: Transferable[]): Promise<R>;
  readonly workers: number;
}

type Handler = (payload: any) => any;

export class InlineJobs implements JobSystem {
  readonly workers = 0;
  private handlers = new Map<string, Handler>();

  /** worker가 없을 때 같은 이름의 작업을 메인 스레드에서 처리할 함수 */
  handle(kind: string, fn: Handler): void {this.handlers.set(kind, fn);}

  parallelFor(count: number, grain: number, fn: (start: number, end: number) => void): void {
    const g = Math.max(1, Math.floor(grain));
    for (let s = 0; s < count; s += g) fn(s, Math.min(count, s + g));
  }

  async submit<T, R>(kind: string, payload: T): Promise<R> {
    const h = this.handlers.get(kind);
    if (!h) throw new Error(`작업 ${kind}를 처리할 함수가 없다`);
    return h(payload) as R;
  }
}

/**
 * 브라우저 worker 풀. worker 스크립트는 {id, kind, payload}를 받아 {id, result} 또는 {id, error}를 돌려준다.
 * parallelFor는 메인 스레드에서 돈다(동기 API라서). 비동기로 나눌 일은 submit을 쓴다.
 */
export class WorkerJobs implements JobSystem {
  private pool: Worker[] = [];
  private next = 0;
  private seq = 0;
  private pending = new Map<number, {resolve: (v: any) => void; reject: (e: Error) => void}>();
  readonly workers: number;

  constructor(url: string | URL, count = Math.max(1, Math.min(4, (globalThis.navigator?.hardwareConcurrency ?? 2) - 1))) {
    this.workers = count;
    for (let i = 0; i < count; i++) {
      const w = new Worker(url, {type: 'module'});
      w.onmessage = (ev: MessageEvent) => {
        const {id, result, error} = ev.data ?? {};
        const p = this.pending.get(id);
        if (!p) return;
        this.pending.delete(id);
        if (error) p.reject(new Error(String(error))); else p.resolve(result);
      };
      this.pool.push(w);
    }
  }

  parallelFor(count: number, grain: number, fn: (start: number, end: number) => void): void {
    InlineJobs.prototype.parallelFor.call(this, count, grain, fn);
  }

  submit<T, R>(kind: string, payload: T, transfer: Transferable[] = []): Promise<R> {
    const id = ++this.seq;
    const w = this.pool[this.next++ % this.pool.length];
    return new Promise<R>((resolve, reject) => {
      this.pending.set(id, {resolve, reject});
      w.postMessage({id, kind, payload}, transfer);
    });
  }

  dispose(): void {
    this.pool.forEach(w => w.terminate());
    this.pending.forEach(p => p.reject(new Error('잡 시스템이 닫혔다')));
    this.pending.clear();
  }
}
