// 해석적 하늘 모델: 환경광(IBL)과 하늘 돔이 같은 식을 쓴다.
// 위 반구는 지평선 색에서 천정 색으로, 아래 반구는 지평선에서 땅 색으로 이어지고, 해 둘레에 부드러운 달무리를 더한다.
// 해 원반 자체는 넣지 않는다: 해의 직사광과 정반사는 방향광이 이미 맡으므로, 여기 넣으면 두 번 센다.
// 값은 선형 복사 휘도(radiance)다. 단위는 three 광원 색과 같아서, 하늘 전체가 반구광 색 C로 고르면 L = C / π이다.

export type Vec3 = [number, number, number];

export interface SkyParams {
  /** 해 쪽을 가리키는 단위 벡터(월드) */
  sunDir: Vec3;
  zenith: Vec3;
  horizon: Vec3;
  ground: Vec3;
  /** 달무리 색(선형 휘도)과 날카로움(코사인 거듭제곱) */
  halo: Vec3;
  haloPower: number;
  /** 지평선 띠의 두께(작을수록 좁다). 위 반구 섞임 비율 = pow(y, horizonSharpness) */
  horizonSharpness: number;
}

export const defaultSky = (): SkyParams => ({
  sunDir: normalize([0.5, 0.8, 0.3]),
  zenith: [0.12, 0.2, 0.32],
  horizon: [0.3, 0.32, 0.34],
  ground: [0.1, 0.1, 0.1],
  halo: [0.2, 0.18, 0.14],
  haloPower: 8,
  horizonSharpness: 0.45,
});

export function normalize(v: Vec3): Vec3 {
  const l = Math.hypot(v[0], v[1], v[2]) || 1;
  return [v[0] / l, v[1] / l, v[2] / l];
}

const mix = (a: Vec3, b: Vec3, t: number): Vec3 => [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t];

/** 방향 d(단위, 월드, y가 위)의 하늘 휘도. */
export function skyRadiance(p: SkyParams, d: Vec3): Vec3 {
  const y = d[1];
  let c: Vec3;
  if (y >= 0) c = mix(p.horizon, p.zenith, Math.pow(y, p.horizonSharpness));
  else c = mix(p.horizon, p.ground, Math.min(1, Math.pow(-y, 0.35) * 1.4));
  const s = Math.max(0, d[0] * p.sunDir[0] + d[1] * p.sunDir[1] + d[2] * p.sunDir[2]);
  // 달무리는 해가 지평선 아래면 같이 약해진다. 땅 쪽 방향에는 흐리게만.
  const k = Math.pow(s, p.haloPower) * smooth(-0.1, 0.15, p.sunDir[1]) * (y >= 0 ? 1 : 0.25);
  return [c[0] + p.halo[0] * k, c[1] + p.halo[1] * k, c[2] + p.halo[2] * k];
}

function smooth(a: number, b: number, x: number): number {
  const t = Math.min(1, Math.max(0, (x - a) / (b - a)));
  return t * t * (3 - 2 * t);
}

/** 같은 식의 GLSL. 함수: vec3 prismSkyRadiance(vec3 d) — uniform은 아래 이름을 쓴다. */
export const SKY_GLSL = /* glsl */ `
uniform vec3 uSkySun;
uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform vec3 uSkyGround;
uniform vec3 uSkyHalo;
uniform float uSkyHaloPower;
uniform float uSkyHorizonSharpness;
vec3 prismSkyRadiance(vec3 d) {
  float y = d.y;
  vec3 c = y >= 0.0 ? mix(uSkyHorizon, uSkyZenith, pow(y, uSkyHorizonSharpness))
                    : mix(uSkyHorizon, uSkyGround, min(1.0, pow(-y, 0.35) * 1.4));
  float s = max(0.0, dot(d, uSkySun));
  float k = pow(s, uSkyHaloPower) * smoothstep(-0.1, 0.15, uSkySun.y) * (y >= 0.0 ? 1.0 : 0.25);
  return c + uSkyHalo * k;
}
`;

/** SkyParams를 three uniform 값 객체로. T는 three 모듈. */
export function skyUniforms(T: any, p: SkyParams): Record<string, {value: any}> {
  const v = (a: Vec3) => new T.Vector3(a[0], a[1], a[2]);
  return {
    uSkySun: {value: v(p.sunDir)}, uSkyZenith: {value: v(p.zenith)}, uSkyHorizon: {value: v(p.horizon)},
    uSkyGround: {value: v(p.ground)}, uSkyHalo: {value: v(p.halo)},
    uSkyHaloPower: {value: p.haloPower}, uSkyHorizonSharpness: {value: p.horizonSharpness},
  };
}

export function writeSkyUniforms(u: Record<string, {value: any}>, p: SkyParams): void {
  u.uSkySun.value.set(...p.sunDir); u.uSkyZenith.value.set(...p.zenith); u.uSkyHorizon.value.set(...p.horizon);
  u.uSkyGround.value.set(...p.ground); u.uSkyHalo.value.set(...p.halo);
  u.uSkyHaloPower.value = p.haloPower; u.uSkyHorizonSharpness.value = p.horizonSharpness;
}

/** 위 반구가 바닥 법선(위)에 주는 조도와, 아래 반구가 천장 법선(아래)에 주는 조도. 각 반구만 본다. */
export function hemisphereIrradiance(p: SkyParams, samples = 4096): {up: Vec3; down: Vec3} {
  const up: Vec3 = [0, 0, 0], down: Vec3 = [0, 0, 0];
  // 코사인 가중 표본: E = π · 평균 L
  const n = Math.max(16, samples), g = Math.sqrt(n) | 0;
  for (let i = 0; i < g; i++) for (let j = 0; j < g; j++) {
    const u1 = (i + 0.5) / g, u2 = (j + 0.5) / g;
    const r = Math.sqrt(u1), phi = 2 * Math.PI * u2;
    const x = r * Math.cos(phi), z = r * Math.sin(phi), y = Math.sqrt(Math.max(0, 1 - u1));
    const a = skyRadiance(p, [x, y, z]), b = skyRadiance(p, [x, -y, z]);
    for (let k = 0; k < 3; k++) {up[k] += a[k]; down[k] += b[k];}
  }
  const s = Math.PI / (g * g);
  return {up: up.map(x => x * s) as Vec3, down: down.map(x => x * s) as Vec3};
}

/**
 * 장면의 광원에서 하늘을 만든다: 반구광의 하늘·땅 색, 방향광의 방향과 색, 안개(또는 배경) 색을 지평선으로.
 * 그리고 위·아래 반구 조도가 반구광과 같아지도록 크기를 맞춘다. 그래서 IBL을 켜도 전체 밝기는 예전 반구광과 같고 분포만 바뀐다.
 * scale은 광원 단위 보정(옛 방식 three면 π).
 */
export function skyFromScene(scene: any, scale = 1): SkyParams | null {
  let hemi: any = null, sun: any = null;
  scene.traverse((o: any) => {
    if (!o.visible) return;
    if (o.isHemisphereLight && !hemi) hemi = o;
    if (o.isDirectionalLight && (!sun || o.intensity > sun.intensity)) sun = o;
  });
  if (!hemi) return null;
  const col = (c: any, k: number): Vec3 => [c.r * k, c.g * k, c.b * k];
  const skyC = col(hemi.color, hemi.intensity * scale), groundC = col(hemi.groundColor, hemi.intensity * scale);
  const fogC = scene.fog?.color ?? (scene.background?.isColor ? scene.background : null);
  const p = defaultSky();
  if (sun) {
    const d = sun.position.clone().sub(sun.target.position);
    p.sunDir = normalize([d.x, d.y, d.z]);
    const sc = col(sun.color, sun.intensity * scale);
    p.halo = [sc[0] * 0.04, sc[1] * 0.04, sc[2] * 0.04];
  } else p.halo = [0, 0, 0];
  // 모양: 천정은 하늘색, 지평선은 하늘색과 안개색 사이, 땅은 땅색. 단위는 나중에 맞춘다.
  const lum = (c: Vec3) => 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
  const fog: Vec3 = fogC ? [fogC.r, fogC.g, fogC.b] : skyC;
  const fogN: Vec3 = fog.map(x => x * (lum(skyC) / Math.max(1e-4, lum(fog)))) as Vec3;
  p.zenith = skyC.map(x => x * 0.85) as Vec3;
  p.horizon = mix(skyC, fogN, 0.6);
  p.ground = groundC;
  // 크기 맞추기: 달무리를 뺀 모양으로 조도를 재고, 반구광 조도(색 그대로)에 맞춘다.
  const halo = p.halo;
  p.halo = [0, 0, 0];
  // 위 반구 조도는 천정·지평선 색에만 달렸다(크기를 같이 곱하면 조도도 같이 곱해진다).
  const kUp = fitScale(skyC, hemisphereIrradiance(p, 1024).up);
  p.zenith = p.zenith.map((x, k) => x * kUp[k]) as Vec3;
  p.horizon = p.horizon.map((x, k) => x * kUp[k]) as Vec3;
  // 아래 반구는 지평선 몫 + 땅 몫. 지평선은 위에서 정했으니 땅 몫만 풀어 맞춘다.
  const ground = p.ground;
  p.ground = [0, 0, 0];
  const fromHorizon = hemisphereIrradiance(p, 1024).down;
  p.ground = ground;
  const horizon = p.horizon;
  p.horizon = [0, 0, 0];
  const fromGround = hemisphereIrradiance(p, 1024).down;
  p.horizon = horizon;
  p.ground = ground.map((x, k) => x * (fromGround[k] > 1e-6 ? Math.max(0, groundC[k] - fromHorizon[k]) / fromGround[k] : 0)) as Vec3;
  p.halo = halo;
  return p;
}

const fitScale = (target: Vec3, got: Vec3) => target.map((t, k) => (got[k] > 1e-6 ? t / got[k] : 0)) as Vec3;

/** 두 하늘이 거의 같은지(다시 굽지 않아도 되는지). */
export function sameSky(a: SkyParams | null, b: SkyParams | null, eps = 1e-3): boolean {
  if (!a || !b) return a === b;
  const v = (x: Vec3, y: Vec3) => Math.abs(x[0] - y[0]) + Math.abs(x[1] - y[1]) + Math.abs(x[2] - y[2]) < eps;
  return v(a.sunDir, b.sunDir) && v(a.zenith, b.zenith) && v(a.horizon, b.horizon) && v(a.ground, b.ground) &&
    v(a.halo, b.halo) && Math.abs(a.haloPower - b.haloPower) < eps && Math.abs(a.horizonSharpness - b.horizonSharpness) < eps;
}
