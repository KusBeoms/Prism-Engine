// 벤치·렌더 회귀용 시험장. 게임 없이 엔진만으로 띄우는 고정 시드 거리 장면과 카메라 8곳.
// 같은 시드 → 같은 장면이라 기준 스크린샷과 프레임 시간을 비교할 수 있다.
// 게임은 자기 도시로 BenchHost를 만들어도 되고, 엔진 저장소의 demo/와 브라우저 테스트는 이걸 쓴다.
import {CITY, NEUTRAL, PAL, TINT, type Tint} from './palette.js';
import {box, cyl} from './prim.js';
import {glowMat, lowMat, mergePlaced, type Placed} from './merge.js';
import {sampleBuilding, sampleLamp, sampleTree} from './samples.js';
import {mulberry32, pick} from './rng.js';
import {three, lightScale} from '../gfx/three-compat.js';

export type Shot = {id: string; label: string; position: [number, number, number]; target: [number, number, number]};

/** 카메라 8곳: 거리, 교차로, 정면, 공원, 낮은 각도, 비스듬한 위, 조감, 먼 지평선 */
export const SHOTS: Shot[] = [
  {id: 'street', label: '거리 눈높이', position: [0, 1.7, 70], target: [0, 4, 0]},
  {id: 'crossing', label: '교차로', position: [14, 2, 14], target: [-30, 3, -30]},
  {id: 'facade', label: '건물 정면', position: [-8, 6, 28], target: [-24, 8, 8]},
  {id: 'park', label: '공원 나무', position: [40, 3, -40], target: [70, 2, -70]},
  {id: 'low', label: '올려다보기', position: [-20, 1, -6], target: [-30, 30, -30]},
  {id: 'oblique', label: '비스듬한 위', position: [90, 45, 90], target: [0, 0, 0]},
  {id: 'aerial', label: '조감', position: [0, 220, 40], target: [0, 0, 0]},
  {id: 'horizon', label: '먼 지평선', position: [-160, 12, 160], target: [60, 10, -60]},
];

const BLOCK = 48, ROAD = 12, GRID = 4;

export interface ProvingGround {
  root: any;
  sun: any;
  hemi: any;
  /** 시간대에 맞춰 하늘색·안개·광원을 바꾼다 */
  setTime(time: keyof typeof TINT, renderer: any, scene: any): void;
  stats: {meshes: number; buildings: number};
}

export function buildProvingGround(seed = 1): ProvingGround {
  const T = three();
  const r = mulberry32(seed);
  const root = new T.Group();
  root.name = 'proving-ground';
  const solids: Placed[] = [], glows: Placed[] = [], props: Placed[] = [];
  const span = GRID * (BLOCK + ROAD);
  solids.push({g: box(span + 200, 0.5, span + 200, NEUTRAL.stone, 0, -0.5, 0)});
  let buildings = 0;
  for (let bx = 0; bx < GRID; bx++) for (let bz = 0; bz < GRID; bz++) {
    const cx = (bx - (GRID - 1) / 2) * (BLOCK + ROAD), cz = (bz - (GRID - 1) / 2) * (BLOCK + ROAD);
    const park = bx === GRID - 1 && bz === 0;
    solids.push({g: box(BLOCK, 0.3, BLOCK, park ? PAL.green : NEUTRAL.ash, cx, 0, cz)});
    if (park) {
      for (let i = 0; i < 18; i++) {
        const t = sampleTree((i % 3) as 0 | 1 | 2, seed + i);
        props.push({g: t.solid, x: cx + (r() - 0.5) * (BLOCK - 6), z: cz + (r() - 0.5) * (BLOCK - 6), ry: r() * 6.28});
      }
      continue;
    }
    // 블록 하나에 건물 4채(2×2). 가운데 한 블록은 높은 탑.
    for (let i = 0; i < 4; i++) {
      const ox = (i % 2 ? 1 : -1) * BLOCK / 4, oz = (i < 2 ? 1 : -1) * BLOCK / 4;
      const p = sampleBuilding(Math.floor(r() * 1e6));
      const s = bx === 1 && bz === 1 && i === 0 ? 2.2 : 1;
      const ry = pick(r, [0, Math.PI / 2, Math.PI, -Math.PI / 2]);
      solids.push({g: p.solid, x: cx + ox, z: cz + oz, ry, s});
      if (p.glow) glows.push({g: p.glow, x: cx + ox, z: cz + oz, ry, s});
      buildings++;
    }
    // 가로등
    for (const [lx, lz] of [[-1, -1], [1, -1], [-1, 1], [1, 1]]) {
      const lamp = sampleLamp();
      props.push({g: lamp.solid, x: cx + lx * (BLOCK / 2 + 2), z: cz + lz * (BLOCK / 2 + 2)});
      if (lamp.glow) glows.push({g: lamp.glow, x: cx + lx * (BLOCK / 2 + 2), z: cz + lz * (BLOCK / 2 + 2)});
    }
  }
  // 도로 중앙선(가는 판)
  for (let k = 0; k <= GRID; k++) {
    const o = (k - GRID / 2) * (BLOCK + ROAD);
    solids.push({g: box(span, 0.05, 0.4, CITY.awning, 0, 0.01, o)}, {g: box(0.4, 0.05, span, CITY.awning, o, 0.01, 0)});
  }
  solids.push({g: cyl(3, 40, NEUTRAL.slate, 0, 0, 0)});
  const meshes = [
    new T.Mesh(mergePlaced(solids), lowMat()),
    new T.Mesh(mergePlaced(props), lowMat()),
    new T.Mesh(mergePlaced(glows), glowMat()),
  ];
  meshes.forEach((m, i) => {m.name = ['pg:solid', 'pg:props', 'pg:glow'][i]; root.add(m);});

  const hemi = new T.HemisphereLight(0xffffff, 0x888888, 1);
  const sun = new T.DirectionalLight(0xffffff, 1);
  sun.position.set(80, 140, 60);
  root.add(hemi, sun, sun.target);

  return {
    root, sun, hemi, stats: {meshes: meshes.length, buildings},
    setTime(time, renderer, scene) {
      const t: Tint = TINT[time];
      renderer.setClearColor?.(t.sky);
      if (scene.fog) scene.fog.color.setHex(t.fog);
      else scene.fog = new T.Fog(t.fog, 180, 700);
      hemi.color.setHex(t.hemiSky); hemi.groundColor.setHex(t.hemiGround); hemi.intensity = t.hemiK * lightScale(renderer);
      sun.color.setHex(t.sun); sun.intensity = t.sunK * lightScale(renderer);
      const dir = time === 'day' ? [80, 140, 60] : time === 'dusk' ? [160, 30, 40] : [-60, 120, -80];
      sun.position.set(dir[0], dir[1], dir[2]);
    },
  };
}

/** 시험장 + 카메라 → prism.bench가 쓰는 BenchHost */
export function provingGroundBench(pg: ProvingGround, camera: any, renderer: any, scene: any) {
  return {
    shots: () => SHOTS.map(s => ({id: s.id, label: s.label})),
    apply(id: string, time: 'day' | 'dusk' | 'night') {
      const s = SHOTS.find(x => x.id === id)!;
      camera.position.set(...s.position);
      camera.lookAt(...s.target);
      camera.updateMatrixWorld();
      pg.setTime(time, renderer, scene);
    },
  };
}
