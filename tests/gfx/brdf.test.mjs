// BRDF 수치 검사: 에너지 보존(백색로), 상반성, LUT 일관성, half 변환.
import {describe, it, expect} from 'vitest';
import {
  D_GGX, V_SmithGGXCorrelated, F_Schlick, evalBrdf, integrateDFG, buildDfgLut, sampleDfgLut,
  whiteFurnace, hammersley, energyCompensation, MIN_ROUGHNESS,
} from '../../gfx/brdf.ts';
import {toHalf, dfgLutData, DFG_LUT_SIZE} from '../../gfx/dfg-lut.ts';

const ROUGH = [0.2, 0.35, 0.5, 0.75, 1];
const NOV = [0.2, 0.5, 0.9];

describe('BRDF', () => {
  it('GGX D를 투영 반구에서 적분하면 1이다', () => {
    for (const r of [0.1, 0.4, 0.8]) {
      const a = r * r, n = 200000;
      let s = 0;
      for (let i = 0; i < n; i++) {
        const [u1] = hammersley(i, n);
        const cos = Math.sqrt(1 - u1); // 코사인 가중 cosθ 표집: pdf = cos/π
        s += D_GGX(cos, a) * Math.PI;
      }
      expect(s / n).toBeCloseTo(1, 1);
    }
  });

  it('F=1 스펙큘러만의 백색로 값은 1을 넘지 않고, 거칠수록 줄어든다', () => {
    for (const NoV of NOV) {
      let prev = Infinity;
      for (const roughness of ROUGH) {
        const e = whiteFurnace({NoV, roughness, lobe: 'specular', samples: 4096});
        expect(e).toBeLessThanOrEqual(1.01);
        expect(e).toBeGreaterThan(0.25); // 거칠고 스치는 각에서는 단일 산란이 에너지를 많이 잃는다
        expect(e).toBeLessThanOrEqual(prev + 0.005);
        prev = e;
      }
    }
  });

  it('다중 산란 보정을 켜면 F=1 스펙큘러가 1에 가깝다', () => {
    for (const NoV of NOV) for (const roughness of ROUGH) {
      const e = whiteFurnace({NoV, roughness, compensate: true, lobe: 'specular', samples: 4096});
      expect(Math.abs(e - 1)).toBeLessThan(0.04);
    }
  });

  it('흰 Lambert 디퓨즈는 1이다', () => {
    expect(whiteFurnace({NoV: 0.6, roughness: 0.5, f0: 0, diffuse: 1, lobe: 'diffuse', samples: 1024})).toBeCloseTo(1, 3);
  });

  it('비금속(f0 0.04) + 흰 디퓨즈의 합은 1을 크게 넘지 않는다', () => {
    // 디퓨즈를 (1-F)로 깎지 않는 근사라 조금 넘는 것은 받아들인다(Filament와 같은 선택).
    for (const roughness of ROUGH) expect(whiteFurnace({NoV: 0.7, roughness, f0: 0.04, diffuse: 1, sampling: 'cosine', samples: 16384})).toBeLessThan(1.08);
  });

  it('l과 v를 바꿔도 값이 같다(상반성)', () => {
    const n = [0, 0, 1], v = [0.3, 0.2, 0.9], l = [-0.5, 0.1, 0.6];
    for (const roughness of [0.1, 0.5, 1]) {
      const a = evalBrdf({n, v, l, roughness, f0: 0.04, diffuse: 0.5});
      const b = evalBrdf({n, v: l, l: v, roughness, f0: 0.04, diffuse: 0.5});
      expect(a.specular).toBeCloseTo(b.specular, 10);
    }
  });

  it('값은 음수가 아니고 유한하며, 거칠기 0도 터지지 않는다', () => {
    for (const roughness of [0, MIN_ROUGHNESS, 0.5, 1]) for (const NoV of [0.001, 0.5, 1]) {
      const f = evalBrdf({n: [0, 0, 1], v: [Math.sqrt(1 - NoV * NoV), 0, NoV], l: [0, 0, 1], roughness, f0: 0.04, diffuse: 1});
      expect(Number.isFinite(f.specular) && f.specular >= 0).toBe(true);
    }
  });

  it('Schlick은 수직에서 f0, 스치는 각에서 f90', () => {
    expect(F_Schlick(0.04, 1, 1)).toBeCloseTo(0.04, 10);
    expect(F_Schlick(0.04, 1, 0)).toBeCloseTo(1, 10);
  });

  it('V는 매끈한 면 수직 입사에서 1/(4·NoV·NoL)이다', () => {
    expect(V_SmithGGXCorrelated(1, 1, 1e-4)).toBeCloseTo(0.25, 3);
  });
});

describe('DFG LUT', () => {
  it('x ≤ y, 둘 다 0..1, 매끈하면 y≈1', () => {
    for (const NoV of NOV) for (const r of ROUGH) {
      const [x, y] = integrateDFG(NoV, r, 1024);
      expect(x).toBeGreaterThanOrEqual(0);
      expect(x).toBeLessThanOrEqual(y + 1e-6);
      expect(y).toBeLessThanOrEqual(1.001);
    }
    expect(integrateDFG(0.8, 0.05, 1024)[1]).toBeGreaterThan(0.97);
  });

  it('중요도 표집(LUT)과 균등 표집(백색로)이 같은 반사율을 준다', () => {
    for (const r of [0.3, 0.6, 0.9]) {
      const y = integrateDFG(0.6, r, 2048)[1];
      expect(Math.abs(whiteFurnace({NoV: 0.6, roughness: r, lobe: 'specular', sampling: 'cosine', samples: 16384}) - y)).toBeLessThan(0.02);
    }
  });

  it('작은 LUT를 쌍선형으로 읽어도 직접 적분과 가깝다', () => {
    const size = 16, lut = buildDfgLut(size, 128);
    const [x, y] = sampleDfgLut(lut, size, 0.55, 0.45), [ex, ey] = integrateDFG(0.55, 0.45, 1024);
    expect(Math.abs(x - ex)).toBeLessThan(0.02);
    expect(Math.abs(y - ey)).toBeLessThan(0.02);
  });

  it('엔진 LUT는 32×32 RG이고 보정 계수는 1 이상이다', () => {
    const lut = dfgLutData();
    expect(lut.length).toBe(DFG_LUT_SIZE * DFG_LUT_SIZE * 2);
    for (let i = 1; i < lut.length; i += 2) expect(energyCompensation(1, lut[i])).toBeGreaterThanOrEqual(1);
  });
});

describe('half float', () => {
  it('대표 값을 올바른 비트로 바꾼다', () => {
    expect(toHalf(0)).toBe(0);
    expect(toHalf(1)).toBe(0x3c00);
    expect(toHalf(0.5)).toBe(0x3800);
    expect(toHalf(-2)).toBe(0xc000);
    expect(toHalf(65504)).toBe(0x7bff);
    expect(toHalf(1e9)).toBe(0x7c00);
  });
});

describe('gfx.furnace 명령', async () => {
  const {createEngine} = await import('../../kernel/index.ts');
  const {plugin} = await import('../../plugins/prism.gfx/index.ts');
  it('거칠기마다 반사율 표를 돌려준다', () => {
    const engine = createEngine({plugins: [plugin], host: {}, log() {}});
    const r = engine.commands.execute('gfx.furnace', {steps: 3});
    expect(r.ok).toBe(true);
    expect(r.result.rows).toHaveLength(3);
    for (const row of r.result.rows) {
      expect(row.specular).toBeLessThanOrEqual(1.01);
      expect(Math.abs(row.compensated - 1)).toBeLessThan(0.05);
      expect(row.lambert).toBeCloseTo(1, 2);
    }
  });
});
