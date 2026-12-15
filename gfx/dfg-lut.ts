// DFG LUT 텍스처(32×32, RG). 처음 부를 때 CPU에서 한 번 적분해 만들고 재사용한다(약 25만 번 계산, 수 ms).
// 셰이더 규약: texture(uDfgLut, vec2(NoV, roughness)).xy = (x, y). gfx/brdf.ts의 integrateDFG 참고.
import {buildDfgLut} from './brdf.js';
import {three} from './three-compat.js';

export const DFG_LUT_SIZE = 32;
let data: Float32Array | null = null;
let texture: any = null;

export function dfgLutData(): Float32Array {
  return data ??= buildDfgLut(DFG_LUT_SIZE, 256);
}

/** RG 부동소수 DataTexture. WebGL2에서 FloatType 선형 필터가 안 되는 기기도 있어 HalfFloat로 올린다. */
export function dfgLutTexture(): any {
  if (texture) return texture;
  const T = three(), src = dfgLutData();
  // RGFormat이 없는 r128에서도 돌도록 RGBA로 채운다.
  const rgba = new Float32Array(DFG_LUT_SIZE * DFG_LUT_SIZE * 4);
  for (let i = 0; i < DFG_LUT_SIZE * DFG_LUT_SIZE; i++) {rgba[i * 4] = src[i * 2]; rgba[i * 4 + 1] = src[i * 2 + 1]; rgba[i * 4 + 3] = 1;}
  const half = new Uint16Array(rgba.length);
  for (let i = 0; i < rgba.length; i++) half[i] = toHalf(rgba[i]);
  texture = new T.DataTexture(half, DFG_LUT_SIZE, DFG_LUT_SIZE, T.RGBAFormat, T.HalfFloatType);
  texture.minFilter = texture.magFilter = T.LinearFilter;
  texture.wrapS = texture.wrapT = T.ClampToEdgeWrapping;
  texture.generateMipmaps = false;
  texture.needsUpdate = true;
  return texture;
}

const f32 = new Float32Array(1), u32 = new Uint32Array(f32.buffer);
/** float32 → float16 비트(반올림, 0..65504 범위만 쓴다). */
export function toHalf(v: number): number {
  f32[0] = v;
  const x = u32[0], sign = (x >>> 16) & 0x8000;
  let e = ((x >>> 23) & 0xff) - 127 + 15, m = x & 0x7fffff;
  if (e <= 0) {
    if (e < -10) return sign;
    m = (m | 0x800000) >>> (1 - e);
    return sign | ((m + 0x1000) >>> 13);
  }
  if (e >= 31) return sign | 0x7c00;
  const r = sign | (e << 10) | (m >>> 13);
  return r + ((m >>> 12) & 1);
}
