import {describe, expect, it} from 'vitest';
import {toneMap, TONEMAPS, TONEMAP_GLSL} from '../../gfx/post/tonemap.ts';

const grey = x => [x, x, x];

describe('톤매핑', () => {
  it('검정은 거의 검정, 출력은 0..1', () => {
    for (const op of TONEMAPS) {
      const k = toneMap(op, grey(0));
      expect(Math.max(...k), op).toBeLessThan(0.01);
      for (const x of [0.01, 0.18, 1, 10, 1000]) for (const v of toneMap(op, [x, x * 0.5, x * 0.1])) {
        expect(v).toBeGreaterThanOrEqual(0); expect(v).toBeLessThanOrEqual(1);
      }
    }
  });
  it('회색 밝기가 오르면 출력도 오른다(단조)', () => {
    for (const op of TONEMAPS) {
      let prev = -1;
      for (let e = -8; e <= 8; e += 0.25) {
        const y = toneMap(op, grey(2 ** e))[1];
        expect(y, `${op} @ ${e}`).toBeGreaterThanOrEqual(prev - 1e-6);
        prev = y;
      }
    }
  });
  it('필름 계열은 아주 밝은 값을 하양 가까이로 모은다', () => {
    for (const op of ['aces', 'agx', 'neutral']) expect(toneMap(op, grey(1000))[0], op).toBeGreaterThan(0.9);
  });
  it('ACES는 three의 ACESFilmic과 같은 값을 낸다(중간 회색 0.18 → 0.2131)', () => {
    // 회색이면 두 행렬의 행 합이 1이라 RRTAndODTFit(0.18 / 0.6)만 남는다.
    const x = 0.3, want = (x * (x + 0.0245786) - 0.000090537) / (x * (0.983729 * x + 0.4329510) + 0.238081);
    expect(toneMap('aces', grey(0.18))[0]).toBeCloseTo(want, 3);
    expect(want).toBeCloseTo(0.2131, 3);
  });
  it('GLSL에 모든 연산자가 있다', () => {
    for (const f of ['prismAces', 'prismAgx', 'prismNeutral', 'prismToneMap', 'prismLinearToSrgb']) expect(TONEMAP_GLSL).toContain(f);
  });
});
