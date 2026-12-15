// 빛나는 정점색 메시(가로등 머리, 창문, 네온)에서 점광원을 뽑는다.
// 정점을 월드 3D 칸(기본 3m)으로 묶어 칸마다 광원 하나(무게중심, 평균 색)를 둔다.
import type {PointLight} from './light-grid.js';

export interface GlowOptions {bucket?: number; intensity?: number; radius?: number; maxLights?: number}

/** 빛나는 재질인지: 조명을 안 받는 정점색 Basic 재질(불투명). */
export const isGlowMaterial = (m: any) => !!m && !Array.isArray(m) && m.isMeshBasicMaterial && m.vertexColors && !m.transparent;

export function lightsFromGlow(root: any, opts: GlowOptions = {}): PointLight[] {
  const bucket = opts.bucket ?? 3, intensity = opts.intensity ?? 2, radius = opts.radius ?? 14, max = opts.maxLights ?? 1024;
  const acc = new Map<string, {x: number; y: number; z: number; r: number; g: number; b: number; n: number}>();
  root.updateMatrixWorld?.(true);
  root.traverse((o: any) => {
    if (!o.isMesh || !o.visible || !isGlowMaterial(o.material)) return;
    const pos = o.geometry?.attributes?.position, col = o.geometry?.attributes?.color;
    if (!pos) return;
    const e = o.matrixWorld.elements;
    for (let i = 0; i < pos.count; i++) {
      const lx = pos.getX(i), ly = pos.getY(i), lz = pos.getZ(i);
      const x = e[0] * lx + e[4] * ly + e[8] * lz + e[12], y = e[1] * lx + e[5] * ly + e[9] * lz + e[13], z = e[2] * lx + e[6] * ly + e[10] * lz + e[14];
      const k = `${Math.floor(x / bucket)},${Math.floor(y / bucket)},${Math.floor(z / bucket)}`;
      let a = acc.get(k);
      if (!a) acc.set(k, a = {x: 0, y: 0, z: 0, r: 0, g: 0, b: 0, n: 0});
      a.x += x; a.y += y; a.z += z; a.n++;
      if (col) {a.r += col.getX(i); a.g += col.getY(i); a.b += col.getZ(i);} else {a.r += 1; a.g += 1; a.b += 1;}
    }
  });
  const out = [...acc.values()].map(a => {
    // 정점색은 그대로 쓴다(셰이더가 정점색을 받는 방식과 같다)
    const c = [a.r / a.n, a.g / a.n, a.b / a.n];
    return {light: {position: [a.x / a.n, a.y / a.n, a.z / a.n], color: c.map(v => v * intensity), radius} as PointLight, weight: (c[0] + c[1] + c[2]) * a.n};
  });
  out.sort((p, q) => q.weight - p.weight);
  return out.slice(0, max).map(o => o.light);
}
