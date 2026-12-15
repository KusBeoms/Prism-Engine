import {describe, expect, it} from 'vitest';
import {BenchRunner, compareBench, stat} from '../gfx/bench.ts';
import {createEngine} from '../kernel/index.ts';
import {plugin as bench} from '../plugins/prism.bench/index.ts';

const host = (n = 2) => {
  const applied = [];
  return {applied, shots: () => Array.from({length: n}, (_, i) => ({id: `cam${i}`})), apply: (s, t) => applied.push(`${s}/${t}`)};
};

describe('벤치 실행기', () => {
  it('자리 × 시간대마다 데운 뒤 잰다', () => {
    const h = host(2);
    const r = new BenchRunner(h, {warmup: 2, frames: 5, now: () => new Date(0)});
    let k = 0;
    while (!r.done) r.step({frameMs: 10 + (k++ % 5), gpuMs: null, calls: 100, triangles: 5000});
    expect(h.applied).toEqual(['cam0/day', 'cam0/dusk', 'cam0/night', 'cam1/day', 'cam1/dusk', 'cam1/night']);
    expect(r.result.shots).toHaveLength(6);
    expect(r.result.shots[0].frames).toBe(5);
    expect(r.result.shots[0].gpuMs).toBeNull();
    expect(k).toBe(6 * 7);
  });
  it('p95와 비교', () => {
    expect(stat([1, 2, 3, 4, 100]).p95).toBe(100);
    const mk = p95 => ({startedAt: '', userAgent: '', warmup: 0, frames: 1, shots: [{shot: 'a', time: 'day', frames: 1, frameMs: {avg: p95, p50: p95, p95, max: p95}, gpuMs: null, calls: 0, triangles: 0}]});
    expect(compareBench(mk(10), mk(10.5)).slower).toEqual([]);
    expect(compareBench(mk(10), mk(12)).slower).toEqual(['a/day']);
  });
});

describe('prism.bench 플러그인', () => {
  it('엔진 프레임마다 재고 bench.result로 돌려준다', () => {
    const h = host(1);
    const pipeline = {snapshot: () => ({gpuTimeMs: 4, passes: {scene: {calls: 50, triangles: 1000}}})};
    const engine = createEngine({plugins: [bench], host: {bench: h, pipeline}, log() {}});
    expect(engine.commands.execute('bench.run', {warmup: 1, frames: 10}).ok).toBe(true);
    for (let t = 0; t < 1000; t += 16) engine.frame(t);
    const r = engine.commands.execute('bench.result', {}).result;
    expect(r.shots).toHaveLength(3);
    expect(r.shots[0].gpuMs.p50).toBe(4);
    expect(r.shots[0].frameMs.p50).toBeCloseTo(16, 5);
    engine.dispose();
  });
  it('host.bench가 없으면 알려 준다', () => {
    const engine = createEngine({plugins: [bench], host: {}, log() {}});
    const r = engine.commands.execute('bench.run', {});
    expect(r.ok).toBe(false);
    expect(r.error).toContain('host.bench');
    engine.dispose();
  });
});
