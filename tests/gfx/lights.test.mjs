import * as THREE from 'three';
import * as THREE128 from 'three-r128';
import {describe, expect, it} from 'vitest';
import {useThree} from '../../gfx/three-compat.ts';
import {attenuation, buildLightGrid, gridIrradiance, LIGHTS_PER_CELL, MAX_LIGHTS} from '../../gfx/lights/light-grid.ts';
import {lightsFromGlow} from '../../gfx/lights/from-glow.ts';
import {lightsState} from '../../gfx/lights/lights-state.ts';
import {createPrismMaterial} from '../../gfx/prism-material.ts';
import {buildProvingGround} from '../../kit/proving-ground.ts';
import {createEngine} from '../../kernel/index.ts';
import {builtinPlugins} from '../../plugins/index.ts';
import {autoNightScale} from '../../plugins/prism.lights/index.ts';

const rnd = (seed => () => (seed = (seed * 16807) % 2147483647) / 2147483647)(7);

/** 격자 없이 모든 광원을 더한 값 */
function bruteIrradiance(lights, p) {
  const o = [0, 0, 0];
  for (const L of lights) {
    const a = attenuation(Math.hypot(L.position[0] - p[0], L.position[1] - p[1], L.position[2] - p[2]), L.radius);
    for (let k = 0; k < 3; k++) o[k] += L.color[k] * a;
  }
  return o;
}

describe('광원 격자', () => {
  it('감쇠는 반경에서 0이고 가까울수록 크다', () => {
    expect(attenuation(10, 10)).toBe(0);
    expect(attenuation(12, 10)).toBe(0);
    expect(attenuation(1, 10)).toBeGreaterThan(attenuation(5, 10));
  });
  it('칸이 넘치지 않으면 격자 합이 전체 합과 같다', () => {
    const lights = Array.from({length: 300}, () => ({position: [rnd() * 400 - 200, 4, rnd() * 400 - 200], color: [rnd(), rnd(), rnd()], radius: 6 + rnd() * 10}));
    const grid = buildLightGrid(lights, 16);
    expect(grid.count).toBe(300);
    expect(grid.dropped).toBe(0);
    for (let i = 0; i < 200; i++) {
      const p = [rnd() * 400 - 200, rnd() * 3, rnd() * 400 - 200];
      const g = gridIrradiance(grid, lights, p), b = bruteIrradiance(lights, p);
      for (let k = 0; k < 3; k++) expect(Math.abs(g[k] - b[k])).toBeLessThan(1e-9);
    }
  });
  it('칸이 넘치면 가깝고 밝은 것부터 남기고 빠진 수를 센다', () => {
    const lights = Array.from({length: 40}, (_, i) => ({position: [8, 4, 8], color: [i === 0 ? 100 : 1, 1, 1], radius: 10}));
    const grid = buildLightGrid(lights, 16);
    expect(grid.dropped).toBeGreaterThanOrEqual(40 - LIGHTS_PER_CELL);
    const kept = new Set(); for (const id of grid.cells) if (id) kept.add(id - 1);
    expect(kept.has(0)).toBe(true);
  });
  it(`광원은 ${MAX_LIGHTS}개에서 자르고, 격자는 128칸을 넘지 않는다`, () => {
    const lights = Array.from({length: MAX_LIGHTS + 50}, () => ({position: [rnd() * 8000 - 4000, 3, rnd() * 8000 - 4000], color: [1, 1, 1], radius: 8}));
    const grid = buildLightGrid(lights, 4);
    expect(grid.count).toBe(MAX_LIGHTS);
    expect(grid.nx).toBeLessThanOrEqual(128);
    expect(grid.nz).toBeLessThanOrEqual(128);
  });
});

describe('밤 배율', () => {
  it('밝은 하늘이면 0, 어두운 하늘이면 1', () => {
    expect(autoNightScale(0.95)).toBe(0);
    expect(autoNightScale(0.02)).toBe(1);
    expect(autoNightScale(0.4)).toBeGreaterThan(autoNightScale(0.6));
  });
});

describe('prism.lights 플러그인', () => {
  for (const [name, T] of [['latest', THREE], ['r128', THREE128]]) {
    it(`${name}: 빛나는 메시에서 뽑고, 밤에만 켜지고, 되돌린다`, () => {
      useThree(T);
      const scene = new T.Scene(), pg = buildProvingGround(1);
      scene.add(pg.root);
      pg.setTime('night', {}, scene);
      const engine = createEngine({plugins: builtinPlugins, host: {scene}});
      const ex = (n, i) => engine.commands.execute(n, i);
      expect(lightsFromGlow(scene).length).toBeGreaterThan(5);
      const handle = createPrismMaterial();
      const got = ex('lights.fromGlow', {intensity: 3, maxLights: 200});
      expect(got.ok).toBe(true);
      const n = got.result.count;
      expect(n).toBeGreaterThan(5);
      engine.frame(16);
      expect(ex('lights.status').result.night.scale).toBeGreaterThan(0.5);
      handle.sync();
      const u = handle.material.uniforms;
      expect(u.uPrismLightCount.value).toBe(n);
      expect(u.uPrismLightScale.value).toBeGreaterThan(0.5);
      // 낮에는 꺼진다
      pg.setTime('day', {}, scene);
      engine.frame(32);
      expect(lightsState().scale).toBe(0);
      // 손으로 정하기 + 되돌리기
      ex('lights.setNight', {mode: 'manual', scale: 2});
      expect(lightsState().scale).toBe(2);
      ex('history.undo');
      expect(ex('lights.status').result.night.mode).toBe('auto');
      ex('lights.add', {position: [0, 5, 0], intensity: 4});
      expect(ex('lights.status').result.count).toBe(n + 1);
      expect(ex('lights.list', {offset: n}).result.lights[0].color[0]).toBeCloseTo(4);
      ex('lights.clear');
      expect(lightsState().lights.length).toBe(0);
      ex('history.undo'); ex('history.undo'); ex('history.undo');
      expect(lightsState().lights.length).toBe(0);
      handle.sync();
      expect(u.uPrismLightCount.value).toBe(0);
    });
  }
});
