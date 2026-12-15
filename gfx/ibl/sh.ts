// 구면 조화(SH) 3차(9계수): 환경 휘도를 투영하고, 코사인 합성곱으로 조도를 낸다(Ramamoorthi·Hanrahan 2001).
// 셰이더는 조도 계수(이미 코사인 합성곱을 곱한 값)를 받아 법선 방향으로 계산만 한다.
import type {Vec3} from './sky-model.js';

/** 실수 SH 기저 9개(l ≤ 2). d는 단위 벡터. */
export function shBasis(d: Vec3, out = new Float64Array(9)): Float64Array {
  const [x, y, z] = d;
  out[0] = 0.282095;
  out[1] = 0.488603 * y;
  out[2] = 0.488603 * z;
  out[3] = 0.488603 * x;
  out[4] = 1.092548 * x * y;
  out[5] = 1.092548 * y * z;
  out[6] = 0.315392 * (3 * z * z - 1);
  out[7] = 1.092548 * x * z;
  out[8] = 0.546274 * (x * x - y * y);
  return out;
}

/** 코사인 합성곱 계수 Â_l: l=0 π, l=1 2π/3, l=2 π/4 */
export const SH_COSINE = [Math.PI, (2 * Math.PI) / 3, (2 * Math.PI) / 3, (2 * Math.PI) / 3, Math.PI / 4, Math.PI / 4, Math.PI / 4, Math.PI / 4, Math.PI / 4];

/** 구 전체를 고르게 표본해 휘도 함수를 SH 9계수(색마다)로 투영한다. 결과는 [c0.rgb, c1.rgb, …] 27개. */
export function projectSH(radiance: (d: Vec3) => Vec3, samples = 4096): Float64Array {
  const sh = new Float64Array(27), b = new Float64Array(9);
  const n = Math.max(64, samples), golden = Math.PI * (3 - Math.sqrt(5));
  for (let i = 0; i < n; i++) {
    // 피보나치 구: 고르게 퍼진 결정적 표본
    const y = 1 - (2 * (i + 0.5)) / n, r = Math.sqrt(1 - y * y), phi = golden * i;
    const d: Vec3 = [r * Math.cos(phi), y, r * Math.sin(phi)];
    const L = radiance(d);
    shBasis(d, b);
    for (let k = 0; k < 9; k++) {sh[k * 3] += L[0] * b[k]; sh[k * 3 + 1] += L[1] * b[k]; sh[k * 3 + 2] += L[2] * b[k];}
  }
  const w = (4 * Math.PI) / n;
  for (let i = 0; i < 27; i++) sh[i] *= w;
  return sh;
}

/** 휘도 SH를 조도 SH로(코사인 합성곱). */
export function irradianceSH(radianceSH: Float64Array): Float64Array {
  const out = new Float64Array(27);
  for (let k = 0; k < 9; k++) for (let c = 0; c < 3; c++) out[k * 3 + c] = radianceSH[k * 3 + c] * SH_COSINE[k];
  return out;
}

/** SH 값을 방향 d에서 계산한다. */
export function evalSH(sh: Float64Array, d: Vec3): Vec3 {
  const b = shBasis(d), o: Vec3 = [0, 0, 0];
  for (let k = 0; k < 9; k++) for (let c = 0; c < 3; c++) o[c] += sh[k * 3 + c] * b[k];
  return o;
}

/** 무차별 대입 조도(검사용): E(n) = ∫ L(ω) max(0, n·ω) dω */
export function bruteIrradiance(radiance: (d: Vec3) => Vec3, n: Vec3, samples = 20000): Vec3 {
  const o: Vec3 = [0, 0, 0], golden = Math.PI * (3 - Math.sqrt(5));
  for (let i = 0; i < samples; i++) {
    const y = 1 - (2 * (i + 0.5)) / samples, r = Math.sqrt(1 - y * y), phi = golden * i;
    const d: Vec3 = [r * Math.cos(phi), y, r * Math.sin(phi)];
    const c = Math.max(0, d[0] * n[0] + d[1] * n[1] + d[2] * n[2]);
    if (!c) continue;
    const L = radiance(d);
    o[0] += L[0] * c; o[1] += L[1] * c; o[2] += L[2] * c;
  }
  const w = (4 * Math.PI) / samples;
  return [o[0] * w, o[1] * w, o[2] * w];
}

/** 셰이더 쪽: 조도 계수 9개(vec3)로 E(n). */
export const SH_GLSL = /* glsl */ `
uniform vec3 uPrismSH[9];
vec3 prismShIrradiance(vec3 n) {
  return uPrismSH[0] * 0.282095
    + uPrismSH[1] * (0.488603 * n.y) + uPrismSH[2] * (0.488603 * n.z) + uPrismSH[3] * (0.488603 * n.x)
    + uPrismSH[4] * (1.092548 * n.x * n.y) + uPrismSH[5] * (1.092548 * n.y * n.z)
    + uPrismSH[6] * (0.315392 * (3.0 * n.z * n.z - 1.0)) + uPrismSH[7] * (1.092548 * n.x * n.z)
    + uPrismSH[8] * (0.546274 * (n.x * n.x - n.y * n.y));
}
`;
