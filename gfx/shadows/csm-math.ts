// 캐스케이드 그림자 수학(three 없이): 분할 거리, 조각 경계 구, 빛 공간 행렬, 텍셀 맞춤.
// 행렬은 three와 같은 열 우선 16개 배열이다.
export type Vec3 = [number, number, number];
export type Mat4 = number[];

/** 실용 분할(로그와 균등을 lambda로 섞는다). 각 캐스케이드의 먼 끝 거리를 돌려준다. */
export function cascadeSplits(near: number, far: number, count: number, lambda: number): number[] {
  const n = Math.max(near, 0.05), out: number[] = [];
  for (let i = 1; i <= count; i++) {
    const t = i / count;
    out.push(lambda * n * Math.pow(far / n, t) + (1 - lambda) * (n + (far - n) * t));
  }
  return out;
}

const sub = (a: Vec3, b: Vec3): Vec3 => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const dot = (a: Vec3, b: Vec3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a: Vec3, b: Vec3): Vec3 => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const norm = (a: Vec3): Vec3 => {const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l];};

/** 원근 카메라 조각 [near, far]의 꼭짓점 8개(월드). world는 카메라 matrixWorld. */
export function sliceCorners(world: ArrayLike<number>, fovDeg: number, aspect: number, near: number, far: number): Vec3[] {
  const t = Math.tan((fovDeg * Math.PI) / 360), out: Vec3[] = [];
  for (const d of [near, far]) for (const sy of [-1, 1]) for (const sx of [-1, 1]) {
    const x = sx * d * t * aspect, y = sy * d * t, z = -d;
    out.push([
      world[0] * x + world[4] * y + world[8] * z + world[12],
      world[1] * x + world[5] * y + world[9] * z + world[13],
      world[2] * x + world[6] * y + world[10] * z + world[14],
    ]);
  }
  return out;
}

/** 경계 구: 꼭짓점 평균을 중심으로, 가장 먼 꼭짓점까지를 반지름으로(회전해도 크기가 같아 흔들리지 않는다). */
export function boundingSphere(points: Vec3[], quantum = 1 / 16): {center: Vec3; radius: number} {
  const c: Vec3 = [0, 0, 0];
  for (const p of points) {c[0] += p[0]; c[1] += p[1]; c[2] += p[2];}
  c[0] /= points.length; c[1] /= points.length; c[2] /= points.length;
  let r = 0;
  for (const p of points) r = Math.max(r, Math.hypot(p[0] - c[0], p[1] - c[1], p[2] - c[2]));
  return {center: c, radius: Math.ceil(r / quantum) * quantum};
}

/** 해 방향(표면에서 해 쪽)에서 빛 공간 축(x, y, z=해 쪽). */
export function lightBasis(sun: Vec3): {x: Vec3; y: Vec3; z: Vec3} {
  const z = norm(sun), up: Vec3 = Math.abs(z[1]) > 0.99 ? [1, 0, 0] : [0, 1, 0];
  const x = norm(cross(up, z)), y = cross(z, x);
  return {x, y, z};
}

export interface Cascade {
  /** 빛 카메라 → 월드(three Object3D.matrix로 쓴다) */
  lightToWorld: Mat4;
  /** 정사영 투영 */
  projection: Mat4;
  /** 월드 → 그림자 지도 [0,1]³ */
  shadowMatrix: Mat4;
  /** 월드 단위 텍셀 크기 */
  texel: number;
  radius: number;
  center: Vec3;
}

export function mul(a: Mat4, b: Mat4): Mat4 {
  const o = new Array(16).fill(0);
  for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) {
    let s = 0;
    for (let k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
    o[c * 4 + r] = s;
  }
  return o;
}

export function transformPoint(m: Mat4, p: Vec3): Vec3 {
  const w = m[3] * p[0] + m[7] * p[1] + m[11] * p[2] + m[15];
  return [
    (m[0] * p[0] + m[4] * p[1] + m[8] * p[2] + m[12]) / w,
    (m[1] * p[0] + m[5] * p[1] + m[9] * p[2] + m[13]) / w,
    (m[2] * p[0] + m[6] * p[1] + m[10] * p[2] + m[14]) / w,
  ];
}

/**
 * 조각 하나의 빛 카메라. 중심을 빛 공간 텍셀에 맞춰 카메라가 움직여도 그림자 가장자리가 반짝이지 않게 한다.
 * pad: 화면 밖(해 쪽)에 있는 가림막까지 담으려고 해 쪽으로 더 늘리는 거리.
 */
export function fitCascade(corners: Vec3[], sun: Vec3, size: number, pad: number): Cascade {
  const {center, radius} = boundingSphere(corners);
  const {x, y, z} = lightBasis(sun);
  const texel = (2 * radius) / size;
  const lx = Math.round(dot(center, x) / texel) * texel, ly = Math.round(dot(center, y) / texel) * texel, lz = dot(center, z);
  const back = radius + pad;
  const P: Vec3 = [
    x[0] * lx + y[0] * ly + z[0] * (lz + back),
    x[1] * lx + y[1] * ly + z[1] * (lz + back),
    x[2] * lx + y[2] * ly + z[2] * (lz + back),
  ];
  const lightToWorld = [x[0], x[1], x[2], 0, y[0], y[1], y[2], 0, z[0], z[1], z[2], 0, P[0], P[1], P[2], 1];
  const worldToLight = [x[0], y[0], z[0], 0, x[1], y[1], z[1], 0, x[2], y[2], z[2], 0, -dot(x, P), -dot(y, P), -dot(z, P), 1];
  const near = 0.05, far = back + radius;
  const projection = [1 / radius, 0, 0, 0, 0, 1 / radius, 0, 0, 0, 0, -2 / (far - near), 0, 0, 0, -(far + near) / (far - near), 1];
  const bias = [0.5, 0, 0, 0, 0, 0.5, 0, 0, 0, 0, 0.5, 0, 0.5, 0.5, 0.5, 1];
  return {lightToWorld, projection, shadowMatrix: mul(bias, mul(projection, worldToLight)), texel, radius, center: sub(center, [0, 0, 0])};
}
