// BRDF의 CPU 판. gfx/glsl/brdf.ts의 GLSL과 식이 한 줄씩 같아야 한다(브라우저 테스트가 둘을 비교한다).
// 쓰는 모델(Filament, UE4와 같은 계열):
//   스펙큘러 = D_GGX · V_SmithGGX(높이 상관) · F_Schlick, 다중 산란 에너지 보정 곱
//   디퓨즈  = Lambert(기본) 또는 Burley
// 거칠기는 지각 거칠기(perceptual, 0..1)를 받아 a = r²로 쓴다. 0에 가까우면 수치가 터지므로 MIN_ROUGHNESS로 막는다.
// 여기 함수는 테스트·DFG LUT 만들기·도구용이다. 프레임마다 도는 코드에서 부르지 않는다.

export const MIN_ROUGHNESS = 0.045;
const PI = Math.PI;

export const clampRoughness = (r: number) => Math.min(1, Math.max(MIN_ROUGHNESS, r));

/** 법선 분포 D(GGX/Trowbridge-Reitz). a = 거칠기². */
export function D_GGX(NoH: number, a: number): number {
  const a2 = a * a, d = NoH * NoH * (a2 - 1) + 1;
  return a2 / (PI * d * d);
}

/** 가시성 V = G / (4·NoV·NoL), 높이 상관 Smith-GGX(Heitz 2014). */
export function V_SmithGGXCorrelated(NoV: number, NoL: number, a: number): number {
  const a2 = a * a;
  const gv = NoL * Math.sqrt(NoV * NoV * (1 - a2) + a2);
  const gl = NoV * Math.sqrt(NoL * NoL * (1 - a2) + a2);
  return 0.5 / (gv + gl);
}

/** Schlick 프레넬, 한 채널. */
export function F_Schlick(f0: number, f90: number, VoH: number): number {
  const m = 1 - VoH, m2 = m * m;
  return f0 + (f90 - f0) * m2 * m2 * m;
}

export const Fd_Lambert = () => 1 / PI;

/** Burley(Disney) 디퓨즈. 에너지를 보존하지 않는다(가장자리에서 1을 조금 넘는다). */
export function Fd_Burley(NoV: number, NoL: number, LoH: number, a: number): number {
  const f90 = 0.5 + 2 * a * LoH * LoH;
  return F_Schlick(1, f90, NoL) * F_Schlick(1, f90, NoV) / PI;
}

/** 다중 산란 보정 계수(Fdez-Agüera 2019, Filament). dfgY = F=1일 때 단일 산란 반사율(LUT의 y). */
export const energyCompensation = (f0: number, dfgY: number) => 1 + f0 * (1 / Math.max(dfgY, 1e-4) - 1);

export type Vec3 = [number, number, number];
const dot = (a: Vec3, b: Vec3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const norm = (a: Vec3): Vec3 => {const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l];};

export interface BrdfInput {
  n: Vec3; v: Vec3; l: Vec3;
  /** 지각 거칠기 0..1 */
  roughness: number;
  /** 수직 입사 반사율(한 채널) */
  f0: number;
  /** 디퓨즈 반사율(한 채널), 금속이면 0 */
  diffuse: number;
  /** 다중 산란 보정에 쓰는 LUT y. 없으면 보정하지 않는다. */
  dfgY?: number;
  burley?: boolean;
}

/** f(l, v)·NoL이 아니라 f(l, v) 자체. 한 채널. GLSL의 prismBrdf와 같은 값. */
export function evalBrdf(i: BrdfInput): {specular: number; diffuse: number} {
  const n = norm(i.n), v = norm(i.v), l = norm(i.l);
  const NoV = Math.max(dot(n, v), 1e-4), NoL = Math.max(dot(n, l), 0);
  if (NoL <= 0) return {specular: 0, diffuse: 0};
  const h = norm([v[0] + l[0], v[1] + l[1], v[2] + l[2]]);
  const NoH = Math.max(dot(n, h), 0), LoH = Math.max(dot(l, h), 0);
  const r = clampRoughness(i.roughness), a = r * r;
  const comp = i.dfgY === undefined ? 1 : energyCompensation(i.f0, i.dfgY);
  const spec = D_GGX(NoH, a) * V_SmithGGXCorrelated(NoV, NoL, a) * F_Schlick(i.f0, 1, LoH) * comp;
  const diff = i.diffuse * (i.burley ? Fd_Burley(NoV, NoL, LoH, a) : Fd_Lambert());
  return {specular: spec, diffuse: diff};
}

/** 반 해머슬리 점(0..1)² — 결정적인 저불일치 표본. */
export function hammersley(i: number, n: number): [number, number] {
  let b = i >>> 0;
  b = ((b << 16) | (b >>> 16)) >>> 0;
  b = (((b & 0x55555555) << 1) | ((b & 0xAAAAAAAA) >>> 1)) >>> 0;
  b = (((b & 0x33333333) << 2) | ((b & 0xCCCCCCCC) >>> 2)) >>> 0;
  b = (((b & 0x0F0F0F0F) << 4) | ((b & 0xF0F0F0F0) >>> 4)) >>> 0;
  b = (((b & 0x00FF00FF) << 8) | ((b & 0xFF00FF00) >>> 8)) >>> 0;
  return [i / n, b / 4294967296];
}

/**
 * DFG 적분 (Filament 방식). 법선 (0,0,1) 기준, F=1·f90=1일 때
 *   x = ∫ D·V·Fc·NoL dω   (Fc = (1-VoH)^5)
 *   y = ∫ D·V·NoL dω       (단일 산란 반사율, energyCompensation에 쓴다)
 * 스펙큘러 IBL = mix(x, y, f0)·사전 필터 환경. GGX 중요도 표집으로 적분한다.
 */
export function integrateDFG(NoV: number, roughness: number, samples = 512): [number, number] {
  const v: Vec3 = [Math.sqrt(1 - NoV * NoV), 0, NoV];
  const a = clampRoughness(roughness) ** 2, a2 = a * a;
  let x = 0, y = 0;
  for (let i = 0; i < samples; i++) {
    const [u1, u2] = hammersley(i, samples);
    const phi = 2 * PI * u1;
    const cosT = Math.sqrt((1 - u2) / (1 + (a2 - 1) * u2)), sinT = Math.sqrt(1 - cosT * cosT);
    const h: Vec3 = [sinT * Math.cos(phi), sinT * Math.sin(phi), cosT];
    const VoH = dot(v, h);
    const l: Vec3 = [2 * VoH * h[0] - v[0], 2 * VoH * h[1] - v[1], 2 * VoH * h[2] - v[2]];
    const NoL = l[2], NoH = h[2];
    if (NoL <= 0 || VoH <= 0) continue;
    // pdf(l) = D·NoH/(4·VoH) 이므로 D·V·NoL/pdf = V·NoL·4·VoH/NoH
    const w = V_SmithGGXCorrelated(NoV, NoL, a) * NoL * 4 * VoH / NoH;
    const fc = (1 - VoH) ** 5;
    x += w * fc;
    y += w;
  }
  return [x / samples, y / samples];
}

/** size×size RG LUT. u = NoV(0..1), v = 지각 거칠기(0..1), 텍셀 중심에서 잰다. */
export function buildDfgLut(size = 32, samples = 256): Float32Array {
  const out = new Float32Array(size * size * 2);
  for (let j = 0; j < size; j++) for (let i = 0; i < size; i++) {
    const NoV = Math.max((i + 0.5) / size, 1e-3), r = (j + 0.5) / size;
    const [x, y] = integrateDFG(NoV, r, samples);
    // 표집 오차로 1을 조금 넘는 칸을 막는다(보정 계수가 1보다 작아지지 않게).
    out[(j * size + i) * 2] = Math.min(x, 1);
    out[(j * size + i) * 2 + 1] = Math.min(y, 1);
  }
  return out;
}

/** LUT를 쌍선형으로 읽는다(GLSL의 texture()와 같은 규칙, 가장자리 고정). */
export function sampleDfgLut(lut: Float32Array, size: number, NoV: number, roughness: number): [number, number] {
  const fx = Math.min(size - 1, Math.max(0, NoV * size - 0.5)), fy = Math.min(size - 1, Math.max(0, roughness * size - 0.5));
  const x0 = Math.floor(fx), y0 = Math.floor(fy), x1 = Math.min(size - 1, x0 + 1), y1 = Math.min(size - 1, y0 + 1);
  const tx = fx - x0, ty = fy - y0;
  const at = (x: number, y: number, c: number) => lut[(y * size + x) * 2 + c];
  const lerp = (c: number) =>
    (at(x0, y0, c) * (1 - tx) + at(x1, y0, c) * tx) * (1 - ty) + (at(x0, y1, c) * (1 - tx) + at(x1, y1, c) * tx) * ty;
  return [lerp(0), lerp(1)];
}

/**
 * 백색로(white furnace) 검사: 사방에서 세기 1인 빛이 올 때 나가는 빛의 양(반사율).
 * 에너지 보존이면 1 이하, 다중 산란 보정을 켠 F=1 스펙큘러와 흰 Lambert는 1에 가까워야 한다.
 * lobe로 스펙큘러·디퓨즈 중 하나만 잴 수 있다. sampling 'cosine'은 코사인 가중 표집이라
 * DFG LUT(GGX 중요도 표집)와 독립된 추정이 된다. 매끈할수록 분산이 커서 표본이 많이 필요하다.
 */
export function whiteFurnace(opts: {
  NoV: number; roughness: number; f0?: number; diffuse?: number; compensate?: boolean; burley?: boolean;
  samples?: number; lobe?: 'both' | 'specular' | 'diffuse'; sampling?: 'ggx' | 'cosine';
}): number {
  const {NoV, roughness, f0 = 1, diffuse = 0, compensate = false, burley = false, samples = 4096, lobe = 'both', sampling = 'ggx'} = opts;
  const n: Vec3 = [0, 0, 1], v: Vec3 = [Math.sqrt(1 - NoV * NoV), 0, NoV];
  const dfgY = compensate ? integrateDFG(NoV, roughness, 1024)[1] : undefined;
  const a = clampRoughness(roughness) ** 2, a2 = a * a;
  const pick = (f: {specular: number; diffuse: number}) =>
    lobe === 'specular' ? f.specular : lobe === 'diffuse' ? f.diffuse : f.specular + f.diffuse;
  let sum = 0;
  for (let i = 0; i < samples; i++) {
    const [u1, u2] = hammersley(i, samples);
    const phi = 2 * PI * u1;
    if (sampling === 'cosine' || lobe === 'diffuse') {
      // pdf = NoL/π → f·NoL/pdf = f·π
      const r = Math.sqrt(u2);
      const l: Vec3 = [r * Math.cos(phi), r * Math.sin(phi), Math.sqrt(1 - u2)];
      sum += pick(evalBrdf({n, v, l, roughness, f0, diffuse, dfgY, burley})) * PI;
    } else {
      // GGX 하프벡터 표집: pdf(l) = D·NoH/(4·VoH)
      const cosT = Math.sqrt((1 - u2) / (1 + (a2 - 1) * u2)), sinT = Math.sqrt(1 - cosT * cosT);
      const h: Vec3 = [sinT * Math.cos(phi), sinT * Math.sin(phi), cosT];
      const VoH = dot(v, h);
      if (VoH <= 0) continue;
      const l: Vec3 = [2 * VoH * h[0] - v[0], 2 * VoH * h[1] - v[1], 2 * VoH * h[2] - v[2]];
      if (l[2] <= 0) continue;
      const pdf = D_GGX(h[2], a) * h[2] / (4 * VoH);
      sum += pick(evalBrdf({n, v, l, roughness, f0, diffuse, dfgY, burley})) * l[2] / pdf;
    }
  }
  return sum / samples;
}
