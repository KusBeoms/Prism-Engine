// GPU 시간 측정: WebGL2의 EXT_disjoint_timer_query_webgl2.
// 쿼리 결과는 몇 프레임 늦게 나온다. 끝난 프레임의 결과만 모아 "마지막으로 다 잰 프레임"의 값을 돌려준다.
// TIME_ELAPSED 쿼리는 겹칠 수 없어서, 바깥(맨 위) 패스만 잰다. 안쪽 패스 시간은 바깥 패스에 포함된다.
// 확장이 없으면(Safari, Firefox 일부, 소프트웨어 렌더러) 모든 값이 null이다.

const TIME_ELAPSED_EXT = 0x88bf;
const GPU_DISJOINT_EXT = 0x8fbb;

interface Pending {pass: string; query: WebGLQuery; frame: number}

export interface GpuTimer {
  readonly supported: boolean;
  begin(pass: string): boolean;
  end(): void;
  /** 프레임 시작마다 부른다. 끝난 쿼리를 거둔다. */
  beginFrame(): void;
  /** 마지막으로 결과가 다 모인 프레임의 패스별 ms. 없으면 null. */
  result(): {frame: number; totalMs: number; passes: Record<string, number>} | null;
  dispose(): void;
}

export function createGpuTimer(gl: WebGL2RenderingContext | null | undefined): GpuTimer {
  const ext = gl && typeof (gl as any).createQuery === 'function' ? gl.getExtension('EXT_disjoint_timer_query_webgl2') : null;
  if (!gl || !ext) {
    return {supported: false, begin: () => false, end() {}, beginFrame() {}, result: () => null, dispose() {}};
  }
  const pool: WebGLQuery[] = [];
  const pending: Pending[] = [];
  const open = new Map<number, {passes: Record<string, number>; waiting: number}>();
  let frame = 0, active: Pending | null = null;
  let done: {frame: number; totalMs: number; passes: Record<string, number>} | null = null;

  const take = () => pool.pop() ?? gl.createQuery()!;

  function collect() {
    if (gl!.getParameter(GPU_DISJOINT_EXT)) {
      // 결과를 믿을 수 없다(전원 상태 변화 등). 기다리던 것을 모두 버린다.
      for (const p of pending) pool.push(p.query);
      pending.length = 0;
      open.clear();
      return;
    }
    while (pending.length) {
      const p = pending[0];
      if (!gl!.getQueryParameter(p.query, gl!.QUERY_RESULT_AVAILABLE)) break;
      pending.shift();
      const ns = gl!.getQueryParameter(p.query, gl!.QUERY_RESULT) as number;
      pool.push(p.query);
      const f = open.get(p.frame);
      if (!f) continue;
      f.passes[p.pass] = (f.passes[p.pass] ?? 0) + ns / 1e6;
      if (--f.waiting === 0) {
        open.delete(p.frame);
        let total = 0;
        for (const k in f.passes) total += f.passes[k];
        done = {frame: p.frame, totalMs: total, passes: f.passes};
      }
    }
  }

  return {
    supported: true,
    beginFrame() {
      collect();
      frame++;
    },
    begin(pass) {
      if (active) return false;
      const query = take();
      gl.beginQuery(TIME_ELAPSED_EXT, query);
      active = {pass, query, frame};
      const f = open.get(frame) ?? {passes: {}, waiting: 0};
      f.waiting++;
      open.set(frame, f);
      return true;
    },
    end() {
      if (!active) return;
      gl.endQuery(TIME_ELAPSED_EXT);
      pending.push(active);
      active = null;
    },
    result: () => done,
    dispose() {
      if (active) gl.endQuery(TIME_ELAPSED_EXT);
      for (const p of pending) gl.deleteQuery(p.query);
      for (const q of pool) gl.deleteQuery(q);
      pending.length = 0; pool.length = 0; open.clear(); active = null;
    },
  };
}
