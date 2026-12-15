// three.js 버전 차이를 한 곳에서 흡수한다. 엔진은 r128(전역 THREE)과 최신(r15x 이후, ES 모듈) 둘 다에서 돈다.
//
// 게임이 최신 three로 올릴 때:
//   import * as THREE from 'three';
//   import {useThree} from './engine/gfx/three-compat.js';
//   useThree(THREE);   // 엔진의 다른 모듈을 import하기 전에, 가장 먼저
// useThree는 globalThis.THREE도 채워서, 아직 전역 THREE를 쓰는 엔진 파일도 그대로 돈다.
//
// 버전별 차이(r128 → 최신):
// - outputEncoding/sRGBEncoding/LinearEncoding → outputColorSpace/SRGBColorSpace/LinearSRGBColorSpace (r152, r162에 제거)
// - PlaneBufferGeometry 등 *BufferGeometry 별칭 제거 (r144)
// - ColorManagement가 기본으로 켜짐: setHex/new Color(hex)가 sRGB→선형으로 바꿈 (r152)
// - 광원 세기: 물리 단위가 기본, 예전 모양을 내려면 세기에 π를 곱함 (r155, r165에 legacy 제거)

import {getColorMode, type ColorMode} from '../kit/color-space.js';

let injected: any = null;

/** 최신 three의 모듈 네임스페이스를 넘긴다. 전역 THREE가 비어 있으면 같이 채운다. */
export function useThree(ns: any): void {
  if (!ns || typeof ns.REVISION !== 'string') throw new Error('useThree: three 모듈이 아니다(REVISION 없음)');
  injected = ns;
  const g = globalThis as any;
  if (!g.THREE) g.THREE = ns;
  applyColorManagement(getColorMode());
}

/** 지금 쓰는 three 네임스페이스. useThree로 넘긴 것이 먼저, 없으면 전역 THREE. */
export function three(): any {
  const t = injected ?? (globalThis as any).THREE;
  if (!t) throw new Error('three.js가 없다: useThree(THREE)를 먼저 부르거나 전역 THREE를 불러 둔다');
  return t;
}

/** 예: 128, 187 */
export function threeRevision(): number {return parseInt(three().REVISION, 10);}

/** three.js가 불려 있는지(에디터·MCP 명령이 three 없이도 답하게). */
export const hasThree = (): boolean => !!(injected ?? (globalThis as any).THREE);

/** 출력 색 공간을 정한다. srgb=false면 선형 그대로 내보낸다. */
export function setOutputSRGB(renderer: any, srgb: boolean): void {
  const T = three();
  if ('outputColorSpace' in renderer && T.SRGBColorSpace !== undefined) {
    renderer.outputColorSpace = srgb ? T.SRGBColorSpace : T.LinearSRGBColorSpace;
  } else {
    renderer.outputEncoding = srgb ? T.sRGBEncoding : T.LinearEncoding;
  }
}

/** 렌더 타깃 텍스처처럼 선형 값을 담는 텍스처로 표시한다. */
export function markLinear(texture: any): void {
  const T = three();
  if (T.LinearSRGBColorSpace !== undefined && 'colorSpace' in texture) texture.colorSpace = T.LinearSRGBColorSpace;
  else texture.encoding = T.LinearEncoding;
}

/** r144에서 PlaneBufferGeometry가 없어졌다. */
export function planeGeometry(w: number, h: number): any {
  const T = three();
  return new (T.PlaneGeometry ?? T.PlaneBufferGeometry)(w, h);
}

/**
 * three의 ColorManagement를 색 모드에 맞춘다.
 * legacy 모드에서는 꺼서 setHex 등이 hex를 그대로 쓰게 한다(r128과 같은 화면).
 * srgb 모드에서는 켜서 hex를 sRGB로 읽는다.
 */
export function applyColorManagement(mode: ColorMode = getColorMode()): void {
  const CM = three().ColorManagement;
  if (!CM) return; // r138 이전
  if ('enabled' in CM) CM.enabled = mode === 'srgb';
  else if ('legacyMode' in CM) CM.legacyMode = mode !== 'srgb'; // r139~r151
}

/**
 * 예전 광원 세기 값을 지금 버전에 맞게 바꾸는 배율.
 * r155부터 물리 단위가 기본이고 r165에 예전 방식이 없어졌다. 같은 모양을 내려면 π를 곱한다.
 * renderer.useLegacyLights가 있으면(r155~r164) 켜서 배율 1로 둔다.
 */
export function lightScale(renderer?: any): number {
  if (threeRevision() < 155) return 1;
  if (renderer && 'useLegacyLights' in renderer) {
    renderer.useLegacyLights = true;
    return 1;
  }
  return Math.PI;
}
