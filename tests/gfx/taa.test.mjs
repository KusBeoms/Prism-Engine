import * as THREE from 'three';
import {describe, expect, it} from 'vitest';
import {halton, jitterProjection, restoreProjection, taaJitter, TAA_FRAG} from '../../gfx/post/taa.ts';

describe('TAA 흔들림', () => {
  it('Halton(2,3)은 잘 알려진 값이다', () => {
    expect([1, 2, 3, 4].map(i => halton(i, 2))).toEqual([0.5, 0.25, 0.75, 0.125]);
    expect(halton(1, 3)).toBeCloseTo(1 / 3, 12);
    expect(halton(2, 3)).toBeCloseTo(2 / 3, 12);
  });
  it('한 주기의 흔들림은 −0.5..0.5 안이고 평균이 0 가까이다', () => {
    let sx = 0, sy = 0;
    for (let k = 0; k < 8; k++) {
      const [x, y] = taaJitter(k, 8);
      expect(Math.abs(x)).toBeLessThanOrEqual(0.5);
      expect(Math.abs(y)).toBeLessThanOrEqual(0.5);
      sx += x; sy += y;
    }
    expect(Math.abs(sx / 8)).toBeLessThan(0.1);
    expect(Math.abs(sy / 8)).toBeLessThan(0.1);
  });
  it('투영을 흔들면 화면 위 점이 정확히 그만큼(화소) 움직이고, 되돌리면 원래대로', () => {
    for (const cam of [new THREE.PerspectiveCamera(60, 16 / 9, 0.5, 500), new THREE.OrthographicCamera(-10, 10, 6, -6, 0.1, 100)]) {
      cam.position.set(3, 4, 20); cam.lookAt(0, 0, 0); cam.updateMatrixWorld(); cam.updateProjectionMatrix();
      const before = cam.projectionMatrix.clone();
      const p = new THREE.Vector3(1, 2, -3).applyMatrix4(cam.matrixWorldInverse);
      const a = p.clone().applyMatrix4(cam.projectionMatrix);
      const saved = jitterProjection(cam.projectionMatrix, 0.25, -0.5, 1600, 900);
      const b = p.clone().applyMatrix4(cam.projectionMatrix);
      expect((b.x - a.x) * 800).toBeCloseTo(0.25, 6);
      expect((b.y - a.y) * 450).toBeCloseTo(-0.5, 6);
      expect(b.z).toBeCloseTo(a.z, 9);
      restoreProjection(cam.projectionMatrix, saved);
      expect(cam.projectionMatrix.equals(before)).toBe(true);
    }
  });
  it('셰이더에 분산 상자와 Catmull-Rom 기록 읽기가 있다', () => {
    expect(TAA_FRAG).toContain('sampleHistory');
    expect(TAA_FRAG).toContain('clipGamma');
  });
});
