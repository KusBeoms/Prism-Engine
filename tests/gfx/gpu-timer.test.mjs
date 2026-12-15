import {describe, expect, it} from 'vitest';
import {createGpuTimer} from '../../gfx/gpu-timer.ts';
import {createGraphicsMetrics} from '../../gfx/graphics-metrics.ts';

/** 타이머 쿼리를 흉내 내는 가짜 WebGL2. 결과는 lag 프레임 뒤에 나온다. */
function fakeGl({lag = 2, ms = {}, ext = true} = {}) {
  let frame = 0, current = null, id = 0;
  const queries = new Map();
  return {
    QUERY_RESULT_AVAILABLE: 0x8867, QUERY_RESULT: 0x8866,
    disjoint: false,
    getExtension: n => (ext && n === 'EXT_disjoint_timer_query_webgl2' ? {} : null),
    createQuery: () => ({id: ++id}),
    deleteQuery() {},
    beginQuery(_t, q) { current = q; },
    endQuery() { queries.set(current, {frame, pass: current.pass}); current = null; },
    getParameter() { return this.disjoint; },
    getQueryParameter(q, p) {
      const r = queries.get(q);
      if (p === this.QUERY_RESULT_AVAILABLE) return frame - r.frame >= lag;
      return (r.ms ?? 1) * 1e6;
    },
    tick() { frame++; },
    setMs(q, v) { queries.get(q).ms = v; },
    queries,
  };
}

describe('GPU 타이머', () => {
  it('확장이 없으면 null', () => {
    const t = createGpuTimer(fakeGl({ext: false}));
    expect(t.supported).toBe(false);
    expect(t.result()).toBeNull();
  });
  it('몇 프레임 뒤에 패스별 ms를 모은다', () => {
    const gl = fakeGl({lag: 2});
    const t = createGpuTimer(gl);
    for (let f = 0; f < 4; f++) {
      t.beginFrame();
      expect(t.begin('scene')).toBe(true);
      expect(t.begin('nested')).toBe(false); // 겹친 쿼리는 열지 않는다
      t.end();
      t.begin('postprocess'); t.end();
      gl.tick();
    }
    t.beginFrame();
    const r = t.result();
    expect(r).not.toBeNull();
    expect(r.passes).toEqual({scene: 1, postprocess: 1});
    expect(r.totalMs).toBe(2);
  });
  it('disjoint면 기다리던 결과를 버린다', () => {
    const gl = fakeGl({lag: 1});
    const t = createGpuTimer(gl);
    t.beginFrame(); t.begin('scene'); t.end(); gl.tick();
    gl.disjoint = true;
    t.beginFrame();
    expect(t.result()).toBeNull();
  });
});

describe('graphics-metrics와 GPU 시간', () => {
  it('바깥 패스만 재고 snapshot에 싣는다', () => {
    const gl = fakeGl({lag: 1});
    const info = {autoReset: true, render: {calls: 0, triangles: 0, lines: 0, points: 0}, memory: {geometries: 0, textures: 0}, reset() {}};
    const renderer = {info, shadowMap: {}, getContext: () => gl};
    const m = createGraphicsMetrics(renderer);
    for (let i = 0; i < 3; i++) {
      m.beginFrame();
      m.measure('scene', () => m.measure('shadow', () => {}));
      gl.tick();
    }
    m.beginFrame();
    const s = m.snapshot();
    expect(s.gpuTimerSupported).toBe(true);
    expect(s.gpuPassMs).toEqual({scene: 1});
    expect(s.gpuTimeMs).toBe(1);
  });
});
