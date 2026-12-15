// 밤 조명: 가로등·창문·간판 같은 작은 점광원 수백~천 개를 한 번에 그린다.
// three의 광원은 셰이더를 광원 수만큼 늘리고 매 프레임 uniform을 다시 올리므로 수십 개가 한계다.
// 여기서는 광원을 텍스처 하나에 담고, 월드 XZ 격자(칸마다 광원 번호 최대 16개)를 또 하나의 텍스처에 담아
// 조각 셰이더가 자기 칸의 광원만 돈다(클러스터 셰이딩의 도시용 2D 판). 비용은 화소당 최대 16개로 묶인다.
// 감쇠는 UE4 방식(역제곱 × 반경에서 0이 되는 창). 그림자는 없다.
import {three} from '../three-compat.js';

export interface PointLight {
  position: [number, number, number];
  /** 선형 색 × 세기(광원 단위는 three 광원과 같다) */
  color: [number, number, number];
  /** 이 거리에서 빛이 0이 된다(m) */
  radius: number;
}

export const MAX_LIGHTS = 1024;
export const LIGHTS_PER_CELL = 16;
const LIGHT_TEX_W = 1024; // 광원 하나에 2텍셀(위치·반경, 색) → 한 줄에 512개
const MAX_CELLS_PER_AXIS = 128;

export interface LightGrid {
  /** 격자 원점(x, z), 칸 크기, 칸 수 */
  minX: number; minZ: number; cell: number; nx: number; nz: number;
  /** 칸마다 광원 번호+1(0은 빈칸). 길이 nx·nz·16 */
  cells: Float32Array;
  /** 광원 수(MAX_LIGHTS로 자른 뒤) */
  count: number;
  /** 칸에 다 못 들어가 빠진 (칸, 광원) 쌍 수 */
  dropped: number;
}

/** 광원 목록에서 격자를 만든다. 칸이 넘치면 그 칸 중심에서 가깝고 밝은 것부터 남긴다. */
export function buildLightGrid(lights: readonly PointLight[], cell = 16): LightGrid {
  const n = Math.min(lights.length, MAX_LIGHTS);
  if (!n) return {minX: 0, minZ: 0, cell, nx: 1, nz: 1, cells: new Float32Array(LIGHTS_PER_CELL), count: 0, dropped: 0};
  let minX = Infinity, minZ = Infinity, maxX = -Infinity, maxZ = -Infinity;
  for (let i = 0; i < n; i++) {
    const {position: [x, , z], radius: r} = lights[i];
    minX = Math.min(minX, x - r); maxX = Math.max(maxX, x + r);
    minZ = Math.min(minZ, z - r); maxZ = Math.max(maxZ, z + r);
  }
  // 칸 수가 너무 많으면 칸을 키운다
  cell = Math.max(cell, (maxX - minX) / MAX_CELLS_PER_AXIS, (maxZ - minZ) / MAX_CELLS_PER_AXIS);
  const nx = Math.max(1, Math.ceil((maxX - minX) / cell)), nz = Math.max(1, Math.ceil((maxZ - minZ) / cell));
  const lists: number[][] = Array.from({length: nx * nz}, () => []);
  for (let i = 0; i < n; i++) {
    const {position: [x, , z], radius: r} = lights[i];
    const x0 = Math.max(0, Math.floor((x - r - minX) / cell)), x1 = Math.min(nx - 1, Math.floor((x + r - minX) / cell));
    const z0 = Math.max(0, Math.floor((z - r - minZ) / cell)), z1 = Math.min(nz - 1, Math.floor((z + r - minZ) / cell));
    for (let cz = z0; cz <= z1; cz++) for (let cx = x0; cx <= x1; cx++) {
      // 원과 칸(사각형)이 겹치는지
      const qx = Math.min(Math.max(x, minX + cx * cell), minX + (cx + 1) * cell);
      const qz = Math.min(Math.max(z, minZ + cz * cell), minZ + (cz + 1) * cell);
      if ((qx - x) ** 2 + (qz - z) ** 2 <= r * r) lists[cz * nx + cx].push(i);
    }
  }
  const cells = new Float32Array(nx * nz * LIGHTS_PER_CELL);
  let dropped = 0;
  lists.forEach((list, c) => {
    if (list.length > LIGHTS_PER_CELL) {
      const cx = minX + ((c % nx) + 0.5) * cell, cz = minZ + (Math.floor(c / nx) + 0.5) * cell;
      const score = (i: number) => {
        const L = lights[i], d2 = (L.position[0] - cx) ** 2 + (L.position[2] - cz) ** 2;
        return (L.color[0] + L.color[1] + L.color[2]) * L.radius * L.radius / (d2 + 1);
      };
      list.sort((a, b) => score(b) - score(a));
      dropped += list.length - LIGHTS_PER_CELL;
      list.length = LIGHTS_PER_CELL;
    }
    list.forEach((i, k) => {cells[c * LIGHTS_PER_CELL + k] = i + 1;});
  });
  return {minX, minZ, cell, nx, nz, cells, count: n, dropped};
}

/** CPU 쪽 감쇠(셰이더와 같은 식). */
export function attenuation(d: number, radius: number): number {
  const x = d / radius, w = Math.max(0, 1 - x * x * x * x);
  return (w * w) / (d * d + 1);
}

/** 한 점에서 받는 빛(법선 무시, 감쇠만)의 합: 격자로 구한 값. 검사용. */
export function gridIrradiance(grid: LightGrid, lights: readonly PointLight[], p: [number, number, number]): [number, number, number] {
  const o: [number, number, number] = [0, 0, 0];
  const cx = Math.floor((p[0] - grid.minX) / grid.cell), cz = Math.floor((p[2] - grid.minZ) / grid.cell);
  if (cx < 0 || cz < 0 || cx >= grid.nx || cz >= grid.nz) return o;
  const base = (cz * grid.nx + cx) * LIGHTS_PER_CELL;
  for (let k = 0; k < LIGHTS_PER_CELL; k++) {
    const id = grid.cells[base + k];
    if (!id) break;
    const L = lights[id - 1], d = Math.hypot(L.position[0] - p[0], L.position[1] - p[1], L.position[2] - p[2]);
    const a = attenuation(d, L.radius);
    o[0] += L.color[0] * a; o[1] += L.color[1] * a; o[2] += L.color[2] * a;
  }
  return o;
}

/** 텍스처 두 개(광원, 격자)와 uniform. 내용만 바꿔 다시 쓴다. */
export interface LightTextures {
  lights: any; grid: any;
  /** (minX, minZ, 1/cell, nx) */
  info: [number, number, number, number];
  /** 격자 텍스처 크기(가로 텍셀, 세로 텍셀) */
  gridSize: [number, number];
}

export function makeLightTextures(lights: readonly PointLight[], grid: LightGrid, prev?: LightTextures): LightTextures {
  const T = three();
  const rows = Math.ceil(MAX_LIGHTS / (LIGHT_TEX_W / 2)); // 2줄
  const lightData = prev?.lights.image.data as Float32Array ?? new Float32Array(LIGHT_TEX_W * rows * 4);
  lightData.fill(0);
  for (let i = 0; i < grid.count; i++) {
    const L = lights[i], col = (i % (LIGHT_TEX_W / 2)) * 2, row = Math.floor(i / (LIGHT_TEX_W / 2));
    const o = (row * LIGHT_TEX_W + col) * 4;
    lightData.set([L.position[0], L.position[1], L.position[2], L.radius, L.color[0], L.color[1], L.color[2], 0], o);
  }
  let lightTex = prev?.lights;
  if (!lightTex) {
    lightTex = new T.DataTexture(lightData, LIGHT_TEX_W, rows, T.RGBAFormat, T.FloatType);
    lightTex.minFilter = lightTex.magFilter = T.NearestFilter;
    lightTex.generateMipmaps = false;
    lightTex.name = 'PrismLights';
  }
  lightTex.needsUpdate = true;
  // 격자: 칸 하나 = 4텍셀(RGBA × 4 = 16개). 가로 nx·4, 세로 nz.
  const gw = grid.nx * 4, gh = grid.nz;
  let gridTex = prev?.grid;
  if (!gridTex || gridTex.image.width !== gw || gridTex.image.height !== gh) {
    gridTex?.dispose();
    gridTex = new T.DataTexture(new Float32Array(gw * gh * 4), gw, gh, T.RGBAFormat, T.FloatType);
    gridTex.minFilter = gridTex.magFilter = T.NearestFilter;
    gridTex.generateMipmaps = false;
    gridTex.name = 'PrismLightGrid';
  }
  (gridTex.image.data as Float32Array).set(grid.cells);
  gridTex.needsUpdate = true;
  return {lights: lightTex, grid: gridTex, info: [grid.minX, grid.minZ, 1 / grid.cell, grid.nx], gridSize: [gw, gh]};
}

/**
 * 셰이더 쪽. prismPointLights(s, n(view), v(view), worldPos, comp, diffuse, specular)를 부르면 격자 칸의 광원을 더한다.
 * BRDF_GLSL(prismDirectLightSplit) 뒤에 넣는다.
 */
export const LIGHT_GRID_GLSL = /* glsl */ `
uniform sampler2D uPrismLights;
uniform sampler2D uPrismLightGrid;
uniform vec4 uPrismGridInfo;   // minX, minZ, 1/cell, nx
uniform vec2 uPrismGridSize;   // 격자 텍스처 가로·세로 텍셀
uniform float uPrismLightCount;
uniform float uPrismLightScale; // 밤 배율(낮이면 0)
float prismAtten(float d, float r) {
  float x = d / r;
  float w = clamp(1.0 - x * x * x * x, 0.0, 1.0);
  return w * w / (d * d + 1.0);
}
void prismPointLights(PrismSurface s, vec3 n, vec3 v, vec3 wp, vec3 comp, float scale, inout vec3 diffuse, inout vec3 specular) {
  if (uPrismLightCount < 0.5 || uPrismLightScale <= 0.0) return;
  vec2 c = floor((wp.xz - uPrismGridInfo.xy) * uPrismGridInfo.z);
  float nz = uPrismGridSize.y;
  if (c.x < 0.0 || c.y < 0.0 || c.x >= uPrismGridInfo.w || c.y >= nz) return;
  for (int t = 0; t < 4; t++) {
    vec4 ids = texture2D(uPrismLightGrid, vec2((c.x * 4.0 + float(t) + 0.5) / uPrismGridSize.x, (c.y + 0.5) / nz));
    for (int k = 0; k < 4; k++) {
      float id = k == 0 ? ids.x : k == 1 ? ids.y : k == 2 ? ids.z : ids.w;
      if (id < 0.5) return;
      float i = id - 1.0;
      float col = mod(i, 512.0) * 2.0, row = floor(i / 512.0);
      vec4 pr = texture2D(uPrismLights, vec2((col + 0.5) / 1024.0, (row + 0.5) / 2.0));
      vec3 color = texture2D(uPrismLights, vec2((col + 1.5) / 1024.0, (row + 0.5) / 2.0)).rgb;
      vec3 L = pr.xyz - wp;
      float d = length(L);
      if (d >= pr.w) continue;
      vec3 lv = normalize((viewMatrix * vec4(L, 0.0)).xyz);
      prismDirectLightSplit(s, n, v, lv, color * (prismAtten(d, pr.w) * uPrismLightScale * scale), comp, diffuse, specular);
    }
  }
}
`;
