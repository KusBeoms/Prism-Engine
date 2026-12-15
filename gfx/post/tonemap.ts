// 톤매핑 연산자. GLSL 판(TONEMAP_GLSL)과 CPU 판이 같은 식이다(테스트와 도구용 CPU 판).
// 입력은 노출을 곱한 선형 장면 휘도, 출력은 선형 디스플레이 값(0..1). sRGB 인코딩은 따로 한다.
//   aces : ACES 근사(Stephen Hill의 RRT+ODT 맞춤). three의 ACESFilmicToneMapping과 같은 식이라 지금 화면과 비슷하다.
//   agx  : AgX(Troy Sobotka, Blender 4 기본). 밝은 색이 하얗게 자연스럽게 빠진다. 다항식 근사판.
//   neutral: Khronos PBR Neutral. 색상을 거의 바꾸지 않아 재질 확인용으로 좋다.
//   reinhard: x/(1+x)
//   none : 자르기만

export const TONEMAPS = ['aces', 'agx', 'neutral', 'reinhard', 'none'] as const;
export type ToneMap = typeof TONEMAPS[number];
type V3 = [number, number, number];

const mul = (m: number[], v: V3): V3 => [
  m[0] * v[0] + m[3] * v[1] + m[6] * v[2],
  m[1] * v[0] + m[4] * v[1] + m[7] * v[2],
  m[2] * v[0] + m[5] * v[1] + m[8] * v[2],
];
// GLSL mat3 생성자와 같은 열 우선 순서
const ACES_IN = [0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777];
const ACES_OUT = [1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602];
const AGX_IN = [0.856627153315983, 0.137318972929847, 0.11189821299995, 0.0951212405381588, 0.761241990602591, 0.0767994186031903, 0.0482516061458583, 0.101439036467562, 0.811302368396859];
const AGX_OUT = [1.1271005818144368, -0.1413297634984383, -0.14132976349843826, -0.11060664309660323, 1.157823702216272, -0.11060664309660294, -0.016493938717834573, -0.016493938717834257, 1.2519364065950405];
const SRGB_TO_2020 = [0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0113, 0.8956];
const R2020_TO_SRGB = [1.6605, -0.1246, -0.0182, -0.5876, 1.1329, -0.1006, -0.0728, -0.0083, 1.1187];
const AGX_MIN_EV = -12.47393, AGX_MAX_EV = 4.026069;

const rrtOdt = (x: number) => (x * (x + 0.0245786) - 0.000090537) / (x * (0.983729 * x + 0.4329510) + 0.238081);
const agxCurve = (x: number) => {
  const x2 = x * x, x4 = x2 * x2;
  return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
};
const sat = (x: number) => Math.min(1, Math.max(0, x));

export function toneMap(op: ToneMap, c: V3): V3 {
  switch (op) {
    case 'aces': {
      const v = mul(ACES_IN, [c[0] / 0.6, c[1] / 0.6, c[2] / 0.6]);
      const o = mul(ACES_OUT, [rrtOdt(v[0]), rrtOdt(v[1]), rrtOdt(v[2])]);
      return [sat(o[0]), sat(o[1]), sat(o[2])];
    }
    case 'agx': {
      const v = mul(AGX_IN, mul(SRGB_TO_2020, c)).map(x => {
        const l = Math.log2(Math.max(x, 1e-10));
        return agxCurve(sat((l - AGX_MIN_EV) / (AGX_MAX_EV - AGX_MIN_EV)));
      }) as V3;
      const o = mul(AGX_OUT, v);
      // AgX 곡선의 출력은 감마 2.2 공간이다 → 선형으로, Rec.2020 → sRGB
      const lin = mul(R2020_TO_SRGB, [Math.pow(Math.max(0, o[0]), 2.2), Math.pow(Math.max(0, o[1]), 2.2), Math.pow(Math.max(0, o[2]), 2.2)]);
      return lin.map(sat) as V3;
    }
    case 'neutral': {
      const x = Math.min(c[0], c[1], c[2]), offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
      let v = c.map(k => k - offset) as V3;
      const peak = Math.max(v[0], v[1], v[2]), start = 0.76;
      if (peak < start) return v.map(sat) as V3;
      const d = 1 - start, newPeak = 1 - d * d / (peak + d - start);
      v = v.map(k => k * newPeak / peak) as V3;
      const g = 1 - 1 / (0.15 * (peak - newPeak) + 1);
      return v.map(k => sat(k + (newPeak - k) * g)) as V3;
    }
    case 'reinhard': return [sat(c[0] / (1 + c[0])), sat(c[1] / (1 + c[1])), sat(c[2] / (1 + c[2]))];
    default: return [sat(c[0]), sat(c[1]), sat(c[2])];
  }
}

const f = (n: number) => n.toString().includes('.') || n.toString().includes('e') ? n.toString() : n.toFixed(1);
const mat = (m: number[]) => `mat3(${m.map(f).join(', ')})`;

export const TONEMAP_GLSL = /* glsl */ `
#ifndef PRISM_TONEMAP
#define PRISM_TONEMAP
vec3 prismRrtOdt(vec3 x) { return (x * (x + 0.0245786) - 0.000090537) / (x * (0.983729 * x + 0.4329510) + 0.238081); }
vec3 prismAces(vec3 c) {
  vec3 v = ${mat(ACES_IN)} * (c / 0.6);
  return clamp(${mat(ACES_OUT)} * prismRrtOdt(v), 0.0, 1.0);
}
vec3 prismAgxCurve(vec3 x) {
  vec3 x2 = x * x, x4 = x2 * x2;
  return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}
vec3 prismAgx(vec3 c) {
  vec3 v = ${mat(AGX_IN)} * (${mat(SRGB_TO_2020)} * c);
  v = clamp((log2(max(v, vec3(1e-10))) - ${f(AGX_MIN_EV)}) / (${f(AGX_MAX_EV)} - ${f(AGX_MIN_EV)}), 0.0, 1.0);
  v = ${mat(AGX_OUT)} * prismAgxCurve(v);
  return clamp(${mat(R2020_TO_SRGB)} * pow(max(v, vec3(0.0)), vec3(2.2)), 0.0, 1.0);
}
vec3 prismNeutral(vec3 c) {
  float x = min(c.r, min(c.g, c.b));
  float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
  c -= offset;
  float peak = max(c.r, max(c.g, c.b));
  if (peak < 0.76) return clamp(c, 0.0, 1.0);
  float d = 0.24;
  float newPeak = 1.0 - d * d / (peak + d - 0.76);
  c *= newPeak / peak;
  float g = 1.0 - 1.0 / (0.15 * (peak - newPeak) + 1.0);
  return clamp(mix(c, vec3(newPeak), g), 0.0, 1.0);
}
// op: 0 aces, 1 agx, 2 neutral, 3 reinhard, 4 none (TONEMAPS 순서)
vec3 prismToneMap(int op, vec3 c) {
  if (op == 0) return prismAces(c);
  if (op == 1) return prismAgx(c);
  if (op == 2) return prismNeutral(c);
  if (op == 3) return clamp(c / (1.0 + c), 0.0, 1.0);
  return clamp(c, 0.0, 1.0);
}
vec3 prismLinearToSrgb(vec3 c) {
  return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}
float prismLuminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
#endif
`;
