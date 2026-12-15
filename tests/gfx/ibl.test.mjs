import * as THREE from 'three';
import * as THREE128 from 'three-r128';
import {afterEach, describe, expect, it} from 'vitest';
import {useThree} from '../../gfx/three-compat.ts';
import {defaultSky, hemisphereIrradiance, sameSky, skyFromScene, skyRadiance} from '../../gfx/ibl/sky-model.ts';
import {bruteIrradiance, evalSH, irradianceSH, projectSH} from '../../gfx/ibl/sh.ts';
import {buildPrefilteredAtlas, octDecode, octEncode, prefilterDirection, sampleAtlas} from '../../gfx/ibl/prefilter.ts';
import {envState, resetEnvironment} from '../../gfx/ibl/environment.ts';
import {createPrismMaterial} from '../../gfx/prism-material.ts';
import {buildProvingGround} from '../../kit/proving-ground.ts';
import {createEngine} from '../../kernel/index.ts';
import {builtinPlugins} from '../../plugins/index.ts';

afterEach(() => resetEnvironment());

const near = (a, b, tol) => a.forEach((x, k) => expect(Math.abs(x - b[k]), `${k}: ${x} vs ${b[k]}`).toBeLessThan(tol));

describe('팔면체 사상', () => {
  it('방향 → uv → 방향이 원래대로 돌아온다', () => {
    for (let i = 0; i < 200; i++) {
      const t = Math.acos(1 - 2 * ((i * 0.618) % 1)), p = i * 2.399;
      const d = [Math.sin(t) * Math.cos(p), Math.cos(t), Math.sin(t) * Math.sin(p)];
      const [u, v] = octEncode(d);
      expect(u).toBeGreaterThanOrEqual(0); expect(u).toBeLessThanOrEqual(1);
      near(octDecode(u, v), d, 1e-9);
    }
  });
});

describe('SH 조도', () => {
  it('고른 환경 L이면 모든 법선에서 E = πL', () => {
    const sh = irradianceSH(projectSH(() => [0.5, 1, 2], 4096));
    for (const n of [[0, 1, 0], [0, -1, 0], [1, 0, 0], [0.6, 0, 0.8]]) near(evalSH(sh, n), [0.5 * Math.PI, Math.PI, 2 * Math.PI], 2e-3);
  });
  it('하늘 모델에서 무차별 적분과 SH 조도가 가깝다(3차 SH의 이론 오차 안)', () => {
    const sky = defaultSky(), L = d => skyRadiance(sky, d);
    const sh = irradianceSH(projectSH(L, 8192));
    for (const n of [[0, 1, 0], [0, -1, 0], [1, 0, 0], [0, 0.7071, 0.7071], [-0.5, 0.1, 0.86]]) {
      const ref = bruteIrradiance(L, n, 40000), got = evalSH(sh, n);
      for (let k = 0; k < 3; k++) expect(Math.abs(got[k] - ref[k]) / ref[k], `${n} ${k}`).toBeLessThan(0.06);
    }
  });
});

describe('사전 필터 환경 지도', () => {
  it('고른 환경이면 모든 단계·방향이 같은 값', () => {
    const atlas = buildPrefilteredAtlas(() => [0.3, 0.6, 0.9], 8, 4, 32);
    for (const r of [0, 0.3, 0.7, 1]) near(sampleAtlas(atlas, [0.2, 0.9, -0.4], r, 8, 4), [0.3, 0.6, 0.9], 1e-6);
  });
  it('0단계는 휘도 그대로, 거칠수록 하늘과 땅이 섞인다', () => {
    const sky = defaultSky(), L = d => skyRadiance(sky, d);
    const atlas = buildPrefilteredAtlas(L, 32, 6, 64);
    const up = [0, 1, 0];
    near(sampleAtlas(atlas, up, 0), L(up), 0.02);
    // 아주 거친 위쪽 반사는 천정 휘도와 달라지고(지평선을 본다) 땅 휘도보다는 밝다
    const z = L(up), g = L([0, -1, 0]), s1 = sampleAtlas(atlas, up, 1);
    expect(Math.abs(s1[0] - z[0])).toBeGreaterThan(0.01);
    for (let k = 0; k < 3; k++) expect(s1[k]).toBeGreaterThan(g[k]);
  });
  it('거칠기 1의 필터는 코사인 가중 평균에 가깝다', () => {
    const sky = defaultSky(), L = d => skyRadiance(sky, d);
    const n = [0, 1, 0];
    const f = prefilterDirection(L, n, 1, 4096), e = bruteIrradiance(L, n, 40000);
    for (let k = 0; k < 3; k++) expect(Math.abs(f[k] - e[k] / Math.PI) / (e[k] / Math.PI)).toBeLessThan(0.25);
  });
});

describe('장면에서 하늘 만들기', () => {
  it('위·아래 반구 조도가 반구광 색과 같다(밝기는 그대로, 분포만 바뀐다)', () => {
    useThree(THREE);
    const scene = new THREE.Scene(), pg = buildProvingGround(1);
    scene.add(pg.root);
    for (const t of ['day', 'dusk', 'night']) {
      pg.setTime(t, {}, scene);
      let hemi; scene.traverse(o => {if (o.isHemisphereLight) hemi = o;});
      const sky = skyFromScene(scene, 1);
      const e = hemisphereIrradiance({...sky, halo: [0, 0, 0]}, 4096);
      near(e.up, [hemi.color.r, hemi.color.g, hemi.color.b].map(x => x * hemi.intensity), 0.02 * Math.max(hemi.color.r, hemi.color.g, hemi.color.b) + 1e-3);
      near(e.down, [hemi.groundColor.r, hemi.groundColor.g, hemi.groundColor.b].map(x => x * hemi.intensity), 0.02 + 1e-3);
      expect(sky.sunDir[1]).toBeGreaterThan(0);
    }
  });
  it('같은 하늘은 같다고 본다', () => {
    const a = defaultSky();
    expect(sameSky(a, {...a})).toBe(true);
    expect(sameSky(a, {...a, zenith: [1, 1, 1]})).toBe(false);
  });
});

describe('prism.env 플러그인', () => {
  for (const [name, T] of [['latest', THREE], ['r128', THREE128]]) {
    it(`${name}: 켜면 굽고, 하늘이 같으면 다시 굽지 않고, 되돌리면 꺼진다`, () => {
      useThree(T);
      const scene = new T.Scene(), pg = buildProvingGround(1);
      scene.add(pg.root);
      pg.setTime('day', {}, scene);
      const engine = createEngine({plugins: builtinPlugins, host: {scene}});
      const ex = (n, i) => engine.commands.execute(n, i);
      const handle = createPrismMaterial();
      expect(handle.material.uniforms.uPrismEnvOn.value).toBe(0);
      expect(ex('env.set', {on: true, dome: true}).ok).toBe(true);
      const b = envState().builds;
      expect(b).toBe(1);
      engine.frame(16); engine.frame(32);
      expect(envState().builds).toBe(b);
      handle.sync();
      expect(handle.material.uniforms.uPrismEnvOn.value).toBe(1);
      expect(handle.material.uniforms.uPrismSH.value[0].length()).toBeGreaterThan(0);
      let dome; scene.traverse(o => {if (o.userData?.prismSky) dome = o;});
      expect(dome?.visible).toBe(true);
      // 해가 지면 다시 굽는다
      pg.setTime('dusk', {}, scene);
      engine.frame(48);
      expect(envState().builds).toBe(b + 1);
      const probe = ex('env.probe', {dir: [0, 1, 0], roughness: 0.5}).result;
      expect(probe.irradiance[1]).toBeGreaterThan(0);
      expect(probe.radiance[2]).toBeGreaterThan(0);
      // 손으로 정한 하늘
      expect(ex('env.set', {zenith: [2, 2, 2]}).result.source).toBe('manual');
      expect(envState().sky.zenith).toEqual([2, 2, 2]);
      ex('history.undo');
      expect(ex('env.get').result).toMatchObject({on: false, dome: false, source: 'scene'});
      handle.sync();
      expect(handle.material.uniforms.uPrismEnvOn.value).toBe(0);
      expect(dome.visible).toBe(false);
    });
  }
});
