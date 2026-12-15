// 환경광(IBL) 상태: 하늘 → SH 조도 계수 + 사전 필터 아틀라스. 엔진 하나에 하나(모듈 상태).
// prism.env 플러그인이 매 프레임 장면에서 하늘을 읽어 바뀌었을 때만 다시 굽고, PrismMaterial·하늘 돔은 version을 보고 따라간다.
import {toHalf} from '../dfg-lut.js';
import {three} from '../three-compat.js';
import {buildPrefilteredAtlas, ENV_LEVELS, ENV_SIZE} from './prefilter.js';
import {irradianceSH, projectSH} from './sh.js';
import {sameSky, skyRadiance, type SkyParams} from './sky-model.js';

export interface EnvState {
  on: boolean;
  /** 환경 조명 세기 배율(디퓨즈·스펙큘러 같이) */
  intensity: number;
  sky: SkyParams | null;
  /** 조도 SH 27개(9 × rgb) */
  sh: Float64Array;
  atlas: Float32Array | null;
  version: number;
  buildMs: number;
  builds: number;
}

const state: EnvState = {on: false, intensity: 1, sky: null, sh: new Float64Array(27), atlas: null, version: 0, buildMs: 0, builds: 0};
let texture: any = null;

export const envState = (): Readonly<EnvState> => state;

export function setEnvOptions(o: {on?: boolean; intensity?: number}): void {
  if (o.on !== undefined && o.on !== state.on) {state.on = o.on; state.version++;}
  if (o.intensity !== undefined && o.intensity !== state.intensity) {state.intensity = Math.max(0, o.intensity); state.version++;}
}

/** 하늘이 바뀌었으면 다시 굽는다. 다시 구웠으면 true. */
export function updateEnvironment(sky: SkyParams | null, force = false): boolean {
  if (!force && sameSky(sky, state.sky)) return false;
  state.sky = sky ? structuredClone(sky) : null;
  const t0 = typeof performance !== 'undefined' ? performance.now() : Date.now();
  if (sky) {
    const L = (d: [number, number, number]) => skyRadiance(sky, d);
    state.sh = irradianceSH(projectSH(L, 2048));
    state.atlas = buildPrefilteredAtlas(L, ENV_SIZE, ENV_LEVELS, 64);
  } else {
    state.sh = new Float64Array(27);
    state.atlas = null;
  }
  state.buildMs = (typeof performance !== 'undefined' ? performance.now() : Date.now()) - t0;
  state.builds++;
  state.version++;
  if (texture) fillTexture(texture);
  return true;
}

/** 아틀라스 텍스처(HalfFloat RGBA). 하나를 모두가 같이 쓰고, 다시 구우면 내용만 바꾼다. */
export function envTexture(): any {
  if (texture) return texture;
  const T = three();
  texture = new T.DataTexture(new Uint16Array(ENV_SIZE * ENV_SIZE * ENV_LEVELS * 4), ENV_SIZE, ENV_SIZE * ENV_LEVELS, T.RGBAFormat, T.HalfFloatType);
  texture.minFilter = texture.magFilter = T.LinearFilter;
  texture.wrapS = texture.wrapT = T.ClampToEdgeWrapping;
  texture.generateMipmaps = false;
  texture.name = 'PrismEnvAtlas';
  fillTexture(texture);
  return texture;
}

function fillTexture(tex: any): void {
  const data: Uint16Array = tex.image.data, src = state.atlas;
  for (let i = 0; i < data.length; i++) data[i] = src ? toHalf(src[i]) : 0;
  tex.needsUpdate = true;
}

/** 테스트용: 처음 상태로. */
export function resetEnvironment(): void {
  Object.assign(state, {on: false, intensity: 1, sky: null, sh: new Float64Array(27), atlas: null, buildMs: 0, builds: 0});
  state.version++;
  if (texture) fillTexture(texture);
}

export {ENV_LEVELS, ENV_SIZE};
