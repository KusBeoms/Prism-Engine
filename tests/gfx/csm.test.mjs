import * as THREE from 'three';
import * as THREE128 from 'three-r128';
import {describe, expect, it} from 'vitest';
import {useThree} from '../../gfx/three-compat.ts';
import {boundingSphere, cascadeSplits, fitCascade, lightBasis, sliceCorners, transformPoint} from '../../gfx/shadows/csm-math.ts';
import {csmState, csmUniforms, sunDirection, updateCascades} from '../../gfx/shadows/csm.ts';
import {createPrismMaterial} from '../../gfx/prism-material.ts';
import {buildProvingGround} from '../../kit/proving-ground.ts';
import {createEngine} from '../../kernel/index.ts';
import {builtinPlugins} from '../../plugins/index.ts';

const camAt = (T, pos, look) => {
  const c = new T.PerspectiveCamera(60, 16 / 9, 0.3, 2000);
  c.position.set(...pos); c.lookAt(...look); c.updateMatrixWorld(true);
  return c;
};

describe('캐스케이드 분할과 맞춤', () => {
  it('분할은 늘어나고 마지막이 최대 거리다', () => {
    for (const lambda of [0, 0.5, 1]) {
      const s = cascadeSplits(0.3, 250, 4, lambda);
      expect(s).toHaveLength(4);
      for (let i = 1; i < 4; i++) expect(s[i]).toBeGreaterThan(s[i - 1]);
      expect(s[3]).toBeCloseTo(250, 6);
    }
    expect(cascadeSplits(0.3, 250, 4, 1)[0]).toBeLessThan(cascadeSplits(0.3, 250, 4, 0)[0]);
  });
  it('빛 공간 축은 직교하고 z가 해 쪽이다', () => {
    for (const sun of [[0.3, 0.8, 0.2], [0, 1, 0], [0.99, 0.05, 0]]) {
      const {x, y, z} = lightBasis(sun);
      const d = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
      expect(Math.abs(d(x, y)) + Math.abs(d(y, z)) + Math.abs(d(x, z))).toBeLessThan(1e-9);
      expect(d(z, sun) / Math.hypot(...sun)).toBeCloseTo(1, 9);
    }
  });
  it('조각 꼭짓점이 모두 그림자 지도 [0,1] 안에 들어간다', () => {
    useThree(THREE);
    const cam = camAt(THREE, [10, 20, 40], [0, 0, 0]);
    const sun = [0.4, 0.8, 0.3].map(v => v / Math.hypot(0.4, 0.8, 0.3));
    const splits = cascadeSplits(0.3, 250, 4, 0.8);
    splits.forEach((f, i) => {
      const corners = sliceCorners(cam.matrixWorld.elements, cam.fov, cam.aspect, i ? splits[i - 1] : 0.3, f);
      const c = fitCascade(corners, sun, 2048, 150);
      for (const p of corners) {
        const q = transformPoint(c.shadowMatrix, p);
        for (const v of q) {expect(v).toBeGreaterThanOrEqual(-1e-6); expect(v).toBeLessThanOrEqual(1 + 1e-6);}
      }
      // 해 쪽으로 pad만큼 떨어진 가림막도 깊이 0 위에 있다
      const above = transformPoint(c.shadowMatrix, [c.center[0] + sun[0] * 140, c.center[1] + sun[1] * 140, c.center[2] + sun[2] * 140]);
      expect(above[2]).toBeGreaterThan(0);
    });
  });
  it('카메라가 텍셀보다 조금 움직이면 지도는 텍셀 단위로만 옮겨 간다(반짝임 없음)', () => {
    useThree(THREE);
    const sun = [0.4, 0.8, 0.3].map(v => v / Math.hypot(0.4, 0.8, 0.3));
    const fit = x => {
      const cam = camAt(THREE, [x, 20, 40], [x, 0, 0]);
      return fitCascade(sliceCorners(cam.matrixWorld.elements, cam.fov, cam.aspect, 0.3, 30), sun, 1024, 100);
    };
    const a = fit(0), b = fit(0.013);
    expect(a.radius).toBe(b.radius);
    // 같은 월드 점이 지도에서 정확히 정수 텍셀만큼 옮겨 간다
    const p = [3, 1, 2], pa = transformPoint(a.shadowMatrix, p), pb = transformPoint(b.shadowMatrix, p);
    for (const k of [0, 1]) {
      const shift = (pb[k] - pa[k]) * 1024;
      expect(Math.abs(shift - Math.round(shift))).toBeLessThan(1e-3);
    }
  });
  it('경계 구 크기는 카메라 방향과 상관없다', () => {
    useThree(THREE);
    const r = look => {
      const cam = camAt(THREE, [0, 10, 0], look);
      return boundingSphere(sliceCorners(cam.matrixWorld.elements, cam.fov, cam.aspect, 5, 40)).radius;
    };
    expect(r([10, 0, 3])).toBe(r([-4, 12, -9]));
  });
});

describe('prism.shadows 플러그인', () => {
  for (const [name, T] of [['latest', THREE], ['r128', THREE128]]) {
    it(`${name}: 켜면 PrismMaterial이 같은 uniform을 보고, 해 방향으로 조각을 맞추고, 되돌린다`, () => {
      useThree(T);
      const scene = new T.Scene(), pg = buildProvingGround(1);
      scene.add(pg.root);
      pg.setTime('day', {}, scene);
      const engine = createEngine({plugins: builtinPlugins, host: {scene}});
      const ex = (n, i) => engine.commands.execute(n, i);
      const handle = createPrismMaterial();
      const u = handle.material.uniforms;
      expect(u.uCsmInfo.value.w).toBe(0);
      expect(ex('shadows.set', {on: true, cascades: 3, size: 1024}).ok).toBe(true);
      expect(u.uCsmInfo).toBe(csmUniforms().uCsmInfo);
      expect(u.uCsmInfo.value.w).toBe(1);
      const sun = sunDirection(scene);
      expect(sun[1]).toBeGreaterThan(0);
      const cam = camAt(T, [0, 30, 120], [0, 0, 0]);
      const cs = updateCascades(cam, sun);
      expect(cs).toHaveLength(3);
      expect(u.uCsmSplits.value.z).toBeCloseTo(csmState().splits[2], 4);
      expect(u.uCsmMatrix.value[2].elements[0]).toBeCloseTo(cs[2].shadowMatrix[0], 6);
      const st = ex('shadows.get').result;
      expect(st.splits).toHaveLength(3);
      expect(st.megabytes).toBeCloseTo(1024 * 1024 * 3 * 5 / 2 ** 20, 1);
      ex('history.undo');
      expect(ex('shadows.get').result.on).toBe(false);
      expect(u.uCsmInfo.value.w).toBe(0);
    });
  }
});
