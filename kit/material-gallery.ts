// 재질 구 갤러리: 거칠기(가로) × 금속도(줄) 구를 늘어놓는다. 렌더 회귀 테스트와 눈 검사용.
// 구마다 표 대신 고정 값을 쓰는 PrismMaterial을 받는다(makeMaterial).
import {three} from '../gfx/three-compat.js';
import {rgb, CITY, NEUTRAL, ACCENT} from './palette.js';
import type {SurfaceParams} from '../gfx/material-table.js';

export const GALLERY_ROUGHNESS = [0.05, 0.2, 0.35, 0.5, 0.65, 0.8, 1];
/** 줄마다 기반색과 금속도 */
export const GALLERY_ROWS = [
  {name: '비금속 흰색', color: NEUTRAL.white, metallic: 0},
  {name: '비금속 빨강', color: ACCENT.red, metallic: 0},
  {name: '금속 강철', color: NEUTRAL.ash, metallic: 1},
  {name: '금속 금빛', color: ACCENT.amber, metallic: 1},
  {name: '유리색 비금속', color: CITY.glass, metallic: 0},
];

export function buildMaterialGallery(makeMaterial: (p: SurfaceParams) => any, spacing = 3): any {
  const T = three();
  const root = new T.Group();
  root.name = 'material-gallery';
  const geo = new T.SphereGeometry(1, 48, 24);
  GALLERY_ROWS.forEach((row, j) => GALLERY_ROUGHNESS.forEach((roughness, i) => {
    const g = geo.clone();
    const [r, gg, b] = rgb(row.color), n = g.attributes.position.count, col = new Float32Array(n * 3);
    for (let k = 0; k < n; k++) {col[k * 3] = r; col[k * 3 + 1] = gg; col[k * 3 + 2] = b;}
    g.setAttribute('color', new T.BufferAttribute(col, 3));
    const m = new T.Mesh(g, makeMaterial({roughness, metallic: row.metallic, reflectance: 0.5, emissive: 0}));
    m.name = `sphere:${row.name}:${roughness}`;
    m.position.set((i - (GALLERY_ROUGHNESS.length - 1) / 2) * spacing, 1.2 + (GALLERY_ROWS.length - 1 - j) * spacing, 0);
    m.castShadow = m.receiveShadow = true;
    root.add(m);
  }));
  return root;
}
