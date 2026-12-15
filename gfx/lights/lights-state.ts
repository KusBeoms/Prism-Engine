// 밤 조명 상태(엔진 하나에 하나): 광원 목록, 격자, 텍스처, 밤 배율. prism.lights가 고치고 PrismMaterial이 version을 보고 따라간다.
import {buildLightGrid, makeLightTextures, type LightGrid, type LightTextures, type PointLight} from './light-grid.js';

interface State {
  lights: PointLight[];
  grid: LightGrid;
  /** 밤 배율(0 = 꺼짐). 플러그인이 시간대에서 정하거나 손으로 정한다 */
  scale: number;
  cell: number;
  version: number;
  /** 광원 목록이 바뀔 때만 오른다(밤 배율은 안 올린다) */
  listVersion: number;
  buildMs: number;
}

const state: State = {lights: [], grid: buildLightGrid([]), scale: 0, cell: 16, version: 0, listVersion: 0, buildMs: 0};
let textures: LightTextures | null = null, texturesFor = -1;

export const lightsState = (): Readonly<State> => state;

export function setLights(lights: PointLight[], cell = state.cell): void {
  const t0 = typeof performance !== 'undefined' ? performance.now() : Date.now();
  state.lights = lights.map(l => ({position: [...l.position], color: [...l.color], radius: l.radius}) as PointLight);
  state.cell = cell;
  state.grid = buildLightGrid(state.lights, cell);
  state.buildMs = (typeof performance !== 'undefined' ? performance.now() : Date.now()) - t0;
  state.version++;
  state.listVersion++;
}

export function setLightScale(k: number): void {
  if (Math.abs(k - state.scale) < 1e-4) return;
  state.scale = Math.max(0, k);
  state.version++;
}

/** 지금 목록의 텍스처(필요할 때만 다시 채운다). */
export function lightTextures(): LightTextures {
  if (!textures || texturesFor !== state.listVersion) {
    textures = makeLightTextures(state.lights, state.grid, textures ?? undefined);
    texturesFor = state.listVersion;
  }
  return textures;
}

export function resetLights(): void {
  textures?.lights.dispose(); textures?.grid.dispose(); textures = null; texturesFor = -1;
  state.lights = []; state.grid = buildLightGrid([]); state.scale = 0; state.cell = 16; state.version++; state.listVersion++;
}
