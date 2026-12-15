// 스펙큘러 IBL용 사전 필터 환경 지도(split-sum의 앞쪽 항).
// 방향은 팔면체(octahedral) 사상으로 2D에 펴고, 거칠기 단계마다 한 칸씩 세로로 쌓은 아틀라스 하나에 담는다.
// 큐브맵·PMREM을 쓰지 않아 r128과 최신 three에서 똑같이 돌고, CPU에서 만들어 테스트로 값을 확인할 수 있다.
// 단계 i의 거칠기 = i / (단계 수 − 1). 0단계는 필터 없는 휘도(거울).
import {clampRoughness, hammersley} from '../brdf.js';
import type {Vec3} from './sky-model.js';

export const ENV_SIZE = 32;
export const ENV_LEVELS = 6;

/** 단위 방향 → 팔면체 uv [0,1]². */
export function octEncode(d: Vec3): [number, number] {
  const s = Math.abs(d[0]) + Math.abs(d[1]) + Math.abs(d[2]) || 1;
  let x = d[0] / s, z = d[2] / s;
  if (d[1] < 0) {
    const ox = x;
    x = (1 - Math.abs(z)) * (ox >= 0 ? 1 : -1);
    z = (1 - Math.abs(ox)) * (z >= 0 ? 1 : -1);
  }
  return [x * 0.5 + 0.5, z * 0.5 + 0.5];
}

/** 팔면체 uv → 단위 방향. */
export function octDecode(u: number, v: number): Vec3 {
  let x = u * 2 - 1, z = v * 2 - 1;
  const y = 1 - Math.abs(x) - Math.abs(z);
  if (y < 0) {
    const ox = x;
    x = (1 - Math.abs(z)) * (ox >= 0 ? 1 : -1);
    z = (1 - Math.abs(ox)) * (z >= 0 ? 1 : -1);
  }
  const l = Math.hypot(x, y, z) || 1;
  return [x / l, y / l, z / l];
}

/** 법선 n 둘레의 GGX 하프 벡터 표본으로 n=v=r을 가정해 사전 필터한다. */
export function prefilterDirection(radiance: (d: Vec3) => Vec3, n: Vec3, roughness: number, samples: number): Vec3 {
  if (roughness <= 0) return radiance(n);
  const a = clampRoughness(roughness) ** 2, a2 = a * a;
  // n을 z축으로 보는 직교 기저
  const up: Vec3 = Math.abs(n[1]) < 0.999 ? [0, 1, 0] : [1, 0, 0];
  const tx = norm(cross(up, n)), ty = cross(n, tx);
  const o: Vec3 = [0, 0, 0];
  let w = 0;
  for (let i = 0; i < samples; i++) {
    const [u1, u2] = hammersley(i, samples);
    const phi = 2 * Math.PI * u1;
    const cosT = Math.sqrt((1 - u2) / (1 + (a2 - 1) * u2)), sinT = Math.sqrt(1 - cosT * cosT);
    const hx = sinT * Math.cos(phi), hy = sinT * Math.sin(phi), hz = cosT;
    const h: Vec3 = [tx[0] * hx + ty[0] * hy + n[0] * hz, tx[1] * hx + ty[1] * hy + n[1] * hz, tx[2] * hx + ty[2] * hy + n[2] * hz];
    const NoH = hz;
    const l: Vec3 = [2 * NoH * h[0] - n[0], 2 * NoH * h[1] - n[1], 2 * NoH * h[2] - n[2]];
    const NoL = l[0] * n[0] + l[1] * n[1] + l[2] * n[2];
    if (NoL <= 0) continue;
    const L = radiance(l);
    o[0] += L[0] * NoL; o[1] += L[1] * NoL; o[2] += L[2] * NoL;
    w += NoL;
  }
  return w > 0 ? [o[0] / w, o[1] / w, o[2] / w] : radiance(n);
}

/**
 * 아틀라스(RGBA float, 가로 size, 세로 size·levels)를 만든다. 0단계가 맨 아래 줄(v=0)부터다.
 * samples는 가장 거친 단계의 표본 수. 매끈한 단계는 적게 쓴다.
 */
export function buildPrefilteredAtlas(radiance: (d: Vec3) => Vec3, size = ENV_SIZE, levels = ENV_LEVELS, samples = 96): Float32Array<ArrayBuffer> {
  const out = new Float32Array(size * size * levels * 4);
  for (let lv = 0; lv < levels; lv++) {
    const rough = levels > 1 ? lv / (levels - 1) : 0;
    const ns = lv === 0 ? 1 : Math.max(16, Math.round(samples * rough));
    for (let j = 0; j < size; j++) for (let i = 0; i < size; i++) {
      const d = octDecode((i + 0.5) / size, (j + 0.5) / size);
      const c = prefilterDirection(radiance, d, rough, ns);
      const o = ((lv * size + j) * size + i) * 4;
      out[o] = c[0]; out[o + 1] = c[1]; out[o + 2] = c[2]; out[o + 3] = 1;
    }
  }
  return out;
}

/** CPU에서 아틀라스를 읽는다(셰이더와 같은 방식: 칸 안 쌍선형, 단계 사이 선형). 검사용. */
export function sampleAtlas(atlas: Float32Array, d: Vec3, roughness: number, size = ENV_SIZE, levels = ENV_LEVELS): Vec3 {
  const lod = Math.min(levels - 1, Math.max(0, roughness * (levels - 1)));
  const l0 = Math.floor(lod), l1 = Math.min(levels - 1, l0 + 1), t = lod - l0;
  const a = sampleTile(atlas, d, l0, size), b = sampleTile(atlas, d, l1, size);
  return [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];
}

function sampleTile(atlas: Float32Array, d: Vec3, lv: number, size: number): Vec3 {
  const [u, v] = octEncode(d);
  const x = Math.min(size - 1, Math.max(0, u * size - 0.5)), y = Math.min(size - 1, Math.max(0, v * size - 0.5));
  const x0 = Math.floor(x), y0 = Math.floor(y), x1 = Math.min(size - 1, x0 + 1), y1 = Math.min(size - 1, y0 + 1);
  const fx = x - x0, fy = y - y0;
  const px = (i: number, j: number, c: number) => atlas[((lv * size + j) * size + i) * 4 + c];
  const o: Vec3 = [0, 0, 0];
  for (let c = 0; c < 3; c++) {
    const top = px(x0, y0, c) * (1 - fx) + px(x1, y0, c) * fx, bot = px(x0, y1, c) * (1 - fx) + px(x1, y1, c) * fx;
    o[c] = top * (1 - fy) + bot * fy;
  }
  return o;
}

const cross = (a: Vec3, b: Vec3): Vec3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const norm = (a: Vec3): Vec3 => {const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l];};

/** 셰이더 쪽: uPrismEnvMap(아틀라스)에서 방향 d, 거칠기 r의 사전 필터 휘도. ENV_SIZE·ENV_LEVELS를 define으로 받는다. */
export const ENV_GLSL = /* glsl */ `
uniform sampler2D uPrismEnvMap;
vec2 prismOctEncode(vec3 d) {
  d /= (abs(d.x) + abs(d.y) + abs(d.z));
  vec2 p = d.xz;
  if (d.y < 0.0) p = (1.0 - abs(p.yx)) * vec2(p.x >= 0.0 ? 1.0 : -1.0, p.y >= 0.0 ? 1.0 : -1.0);
  return p * 0.5 + 0.5;
}
vec3 prismEnvTile(vec2 uv, float lv) {
  // 칸 안에서 반 텍셀 안쪽으로 묶어 옆 칸이 번지지 않게 한다.
  vec2 t = clamp(uv * PRISM_ENV_SIZE, vec2(0.5), vec2(PRISM_ENV_SIZE - 0.5)) / PRISM_ENV_SIZE;
  return texture2D(uPrismEnvMap, vec2(t.x, (t.y + lv) / PRISM_ENV_LEVELS)).rgb;
}
vec3 prismEnvRadiance(vec3 d, float roughness) {
  vec2 uv = prismOctEncode(d);
  float lod = clamp(roughness, 0.0, 1.0) * (PRISM_ENV_LEVELS - 1.0);
  float l0 = floor(lod);
  return mix(prismEnvTile(uv, l0), prismEnvTile(uv, min(l0 + 1.0, PRISM_ENV_LEVELS - 1.0)), lod - l0);
}
`;
