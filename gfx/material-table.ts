// 팔레트 재질 표: 팔레트 색 이름마다 거칠기·금속도·반사율·발광을 정한다.
// 지오메트리는 지금처럼 팔레트 색을 정점색으로 굽고, PrismMaterial이 정점색에서 팔레트 칸(prismMat 속성)을 찾아
// 이 표를 uniform 배열로 읽는다. 표를 바꾸면 다시 굽지 않고 바로 화면이 바뀐다.
// DOM·THREE 없이 순수하다(테스트와 MCP가 three 없이 읽는다).
import {PAL, rgb, type PalName} from '../kit/palette.js';

export interface SurfaceParams {
  /** 지각 거칠기 0..1 */
  roughness: number;
  /** 금속도 0..1 */
  metallic: number;
  /** 비금속 반사율 0..1 (0.5 → f0 0.04) */
  reflectance: number;
  /** 정점색에 곱하는 발광 세기(0 = 발광 없음) */
  emissive: number;
}

export const PAL_NAMES = Object.keys(PAL) as PalName[];
/** 셰이더 표의 칸 수: 0번은 "팔레트에 없는 색"(기본값), 1..32가 팔레트 */
export const TABLE_SIZE = PAL_NAMES.length + 1;

const D: SurfaceParams = {roughness: 0.75, metallic: 0, reflectance: 0.5, emissive: 0};
// 처음 값. 계획서의 "팔레트 → 재질 표"를 따른다. 에디터·MCP의 material.set으로 바꾼다.
const DEFAULTS: Partial<Record<PalName, Partial<SurfaceParams>>> = {
  steel: {roughness: 0.38, metallic: 1},
  stone: {roughness: 0.85},
  ash: {roughness: 0.9},
  slate: {roughness: 0.7},
  asphalt: {roughness: 0.95, reflectance: 0.35},
  paving: {roughness: 0.88},
  glass: {roughness: 0.06, reflectance: 0.5},
  tileRed: {roughness: 0.55},
  tileBlue: {roughness: 0.55},
  plaster: {roughness: 0.92},
  brick: {roughness: 0.9},
  wood: {roughness: 0.7},
  white: {roughness: 0.6},
  awning: {roughness: 0.8},
};

const table = new Map<PalName | 'default', SurfaceParams>();
export function resetMaterialTable() {
  table.clear();
  table.set('default', {...D});
  for (const n of PAL_NAMES) table.set(n, {...D, ...DEFAULTS[n]});
  version++;
}
let version = 0;
resetMaterialTable();

/** 표가 바뀔 때마다 오른다(재질이 uniform을 다시 채울지 정할 때). */
export const tableVersion = () => version;

export function getSurface(name: PalName | 'default'): SurfaceParams {
  const s = table.get(name);
  if (!s) throw new Error(`팔레트에 없는 이름: ${name}`);
  return {...s};
}

export function setSurface(name: PalName | 'default', patch: Partial<SurfaceParams>): SurfaceParams {
  const s = table.get(name);
  if (!s) throw new Error(`팔레트에 없는 이름: ${name}`);
  for (const k of ['roughness', 'metallic', 'reflectance'] as const) if (patch[k] !== undefined) s[k] = Math.min(1, Math.max(0, patch[k]!));
  if (patch.emissive !== undefined) s.emissive = Math.max(0, patch.emissive);
  version++;
  return {...s};
}

export function listSurfaces(): Array<{name: string} & SurfaceParams> {
  return [...table].map(([name, s]) => ({name, ...s}));
}

/** 셰이더용: TABLE_SIZE×4 (roughness, metallic, reflectance, emissive). 0번이 기본값. */
export function packTable(out: Float32Array<ArrayBuffer> = new Float32Array(TABLE_SIZE * 4)): Float32Array<ArrayBuffer> {
  const put = (i: number, s: SurfaceParams) => {out[i * 4] = s.roughness; out[i * 4 + 1] = s.metallic; out[i * 4 + 2] = s.reflectance; out[i * 4 + 3] = s.emissive;};
  put(0, table.get('default')!);
  PAL_NAMES.forEach((n, i) => put(i + 1, table.get(n)!));
  return out;
}

/**
 * 정점색 → 팔레트 칸(1..32), 가까운 팔레트 색이 없으면 0.
 * 지금 색 모드로 구운 값과 비교한다. 두 색을 섞은 정점(mix)은 가장 가까운 칸으로 간다.
 */
export function paletteSlot(r: number, g: number, b: number, tolerance = 0.02): number {
  let best = 0, bestD = tolerance * tolerance * 3;
  for (let i = 0; i < PAL_NAMES.length; i++) {
    const [pr, pg, pb] = rgb(PAL[PAL_NAMES[i]]);
    const d = (pr - r) ** 2 + (pg - g) ** 2 + (pb - b) ** 2;
    if (d < bestD) {bestD = d; best = i + 1;}
  }
  return best;
}

/** 정점색 배열에서 prismMat 값(칸 번호) 배열을 만든다. 같은 색이 많아 캐시한다. */
export function slotsFromColors(colors: ArrayLike<number>, count: number): Float32Array<ArrayBuffer> {
  const out = new Float32Array(count), cache = new Map<number, number>();
  for (let i = 0; i < count; i++) {
    const r = colors[i * 3], g = colors[i * 3 + 1], b = colors[i * 3 + 2];
    const key = Math.round(r * 4095) * 16777216 + Math.round(g * 4095) * 4096 + Math.round(b * 4095);
    let s = cache.get(key);
    if (s === undefined) {s = paletteSlot(r, g, b); cache.set(key, s);}
    out[i] = s;
  }
  return out;
}
