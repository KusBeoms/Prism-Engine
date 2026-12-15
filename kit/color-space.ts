// 색 공간 정책. 팔레트 hex를 어떻게 정점색으로 굽는지 정한다.
//
// - legacy(기본): 지금 화면 그대로. hex를 0..1로 나눈 값을 선형 값처럼 쓴다(r128 시절 방식).
//   출력은 sRGB 인코딩이라 결과가 밝게 떠서, 게임 쪽 노출을 낮춰 맞춰 왔다.
// - srgb: 올바른 색 관리. hex를 sRGB로 보고 선형으로 바꿔 굽는다. 조명은 선형에서 계산하고
//   출력할 때만 sRGB로 바꾼다. 화면이 달라지므로 노출·틴트를 다시 맞춘 뒤 기본값으로 바꾼다.
//
// 모드는 지오메트리를 굽기 전에 정해야 한다. URL ?color=srgb 또는 setColorMode('srgb').
// DOM·THREE 없이 순수하다.

export type ColorMode = 'legacy' | 'srgb';

function urlMode(): ColorMode | null {
  try {
    const v = new URLSearchParams(typeof location === 'undefined' ? '' : location.search).get('color');
    return v === 'srgb' || v === 'legacy' ? v : null;
  } catch { return null; }
}

let mode: ColorMode = urlMode() ?? 'legacy';
const listeners = new Set<(m: ColorMode) => void>();

export const getColorMode = (): ColorMode => mode;
/** 이미 구운 지오메트리는 바뀌지 않는다. 도시를 다시 만들거나 페이지를 새로 열어야 화면 전체에 적용된다. */
export function setColorMode(next: ColorMode): void {
  if (next === mode) return;
  mode = next;
  listeners.forEach(fn => fn(mode));
}
export function onColorMode(fn: (m: ColorMode) => void): () => void {
  listeners.add(fn);
  return () => listeners.delete(fn);
}

/** IEC 61966-2-1 sRGB 전달 함수(구간식). */
export const srgbToLinear = (c: number) => (c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4));
export const linearToSrgb = (c: number) => (c <= 0.0031308 ? c * 12.92 : 1.055 * Math.pow(c, 1 / 2.4) - 0.055);

// 8비트 채널 256개를 미리 바꿔 둔다(정점마다 pow를 부르지 않게).
const LUT = new Float32Array(256);
for (let i = 0; i < 256; i++) LUT[i] = srgbToLinear(i / 255);

/** 0xRRGGBB → 정점색으로 구울 [r,g,b]. 지금 색 모드를 따른다. */
export function paletteLinear(c: number): [number, number, number] {
  const r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
  return mode === 'srgb' ? [LUT[r], LUT[g], LUT[b]] : [r / 255, g / 255, b / 255];
}
