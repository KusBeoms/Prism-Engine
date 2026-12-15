// kit(TS)로 C++ kit 비교 기준을 만든다. 저장소 뿌리에서:
//   npx vite-node engine/tests/fixtures/gen_kit.ts > engine/tests/fixtures/kit.txt
// three는 게임과 같은 r128을 전역 THREE로 둔다. kit 코드를 바꾸면 다시 만들어 커밋한다.
import * as THREE from 'three-r128';
(globalThis as any).THREE = THREE;

const {box, taper, gable, prism, cyl, frustum, cone, wedge, panel, ico, wobble, speckle, gradientY} = await import('../../../kit/prim.ts');
const {mergePlaced, mergeGeometries} = await import('../../../kit/merge.ts');
const {beam, ring} = await import('../../../kit/structure.ts');
const {sampleBuilding, sampleTree, sampleRock, sampleLamp} = await import('../../../kit/samples.ts');
const {buildProvingGround} = await import('../../../kit/proving-ground.ts');
const {mulberry32, hash2, noise2, fbm} = await import('../../../kit/rng.ts');
const {mix, NEUTRAL, CITY, PAL} = await import('../../../kit/palette.ts');
const {setColorMode} = await import('../../../kit/color-space.ts');

const out: string[] = ['# kit.txt: gen_kit.ts가 만든 C++ kit 비교 기준. 손으로 고치지 않는다.'];
const num = (v: number) => (Number.isInteger(v) ? String(v) : v.toPrecision(8));
const arr = (a: ArrayLike<number>) => Array.from(a, num).join(' ');

function full(name: string, g: any) {
  const a = g.attributes;
  out.push(`geo ${name} ${a.position.count}`);
  out.push('p ' + arr(a.position.array));
  out.push('n ' + arr(a.normal.array));
  out.push('c ' + arr(a.color.array));
}

// 큰 지오메트리는 속성마다 합계만 남긴다: 개수, 합, 가중 합, 절댓값 합, 최소, 최대
function weight(i: number) {
  return ((Math.imul(i, 2654435761 | 0) >>> 0) % 1000) / 1000;
}
function stats(a: ArrayLike<number>) {
  let s = 0, ws = 0, abs = 0, lo = Infinity, hi = -Infinity;
  for (let i = 0; i < a.length; i++) {
    const v = a[i];
    s += v; ws += v * weight(i); abs += Math.abs(v); lo = Math.min(lo, v); hi = Math.max(hi, v);
  }
  return [a.length, s, ws, abs, lo, hi].map(v => (Number.isInteger(v) ? String(v) : v.toPrecision(15))).join(' ');
}
function summary(name: string, g: any) {
  const a = g.attributes;
  out.push(`sum ${name} ${a.position.count}`);
  out.push('p ' + stats(a.position.array));
  out.push('n ' + stats(a.normal.array));
  out.push('c ' + stats(a.color.array));
}

// 난수와 노이즈
{
  const r = mulberry32(42), seq: number[] = [];
  for (let i = 0; i < 16; i++) seq.push(r());
  out.push('val mulberry32_42 ' + seq.map(v => v.toPrecision(17)).join(' '));
  const h: number[] = [];
  for (const [x, z, s] of [[0, 0, 0], [1, 2, 3], [-5, 7, 11], [123456, -654321, 99], [2147483647, -2147483648, 7]]) h.push(hash2(x, z, s));
  out.push('val hash2 ' + h.map(v => v.toPrecision(17)).join(' '));
  const n: number[] = [];
  for (const [x, z, s] of [[0.5, 0.25, 0], [12.3, -4.7, 5], [-100.01, 33.3, 2]]) n.push(noise2(x, z, s), fbm(x, z, 4, s));
  out.push('val noise ' + n.map(v => v.toPrecision(17)).join(' '));
  out.push('val mix ' + [mix(NEUTRAL.coal, PAL.green, 0), mix(NEUTRAL.coal, PAL.green, 0.37), mix(CITY.brick, NEUTRAL.white, 0.5), mix(0, 0xffffff, 1.5)].join(' '));
}

// 프리미티브
full('box', box(2, 3, 4, CITY.brick, 1, 2, 3, 0.7));
full('taper', taper(3, 2, 1, 0.5, 2, NEUTRAL.stone, -1, 0, 2, -0.3));
full('gable', gable(4, 2, 6, CITY.tileRed, 0, 5, 0, 1.2));
full('prism', prism(5, 1.5, 3, NEUTRAL.wood, 0.5, 0, -0.5, 0.2));
full('cyl', cyl(2, 4, NEUTRAL.slate));
full('frustum', frustum(6, 1.8, 0.9, 4, PAL.teal, 0, 2.4));
full('cone', cone(1.2, 5, PAL.green, 0, 6, 0, 0, 6));
full('wedge', wedge(3, 1, 4, NEUTRAL.ash, 2, 0, 1, 0.4));
full('panel', panel(2, 2.6, PAL.amber, 1, 3.6, 2, Math.PI / 2));
full('ico0', ico(1.6, 0, NEUTRAL.stone, 0, 0.9, 0, 0, 0.6));
full('ico1', ico(2, 1, PAL.lime, 1, 2, 3, 0.5));
full('ico2', ico(1, 2, PAL.cyan));
full('wobble', wobble(ico(2.6, 0, PAL.green, 0, 5, 0), 0.3, 7));
full('speckle', speckle(box(2, 2, 2, NEUTRAL.fog), 0.2, 3));
full('gradient', gradientY(cone(3, 3.6, PAL.green, 0, 2, 0, 0, 6), NEUTRAL.coal, PAL.green));
full('merge', mergePlaced([
  {g: box(1, 1, 1, CITY.glass)},
  {g: cone(1, 2, PAL.red), x: 3, y: 1, z: -2, ry: 0.8, s: 1.5},
  {g: panel(1, 1, NEUTRAL.white), x: -2, ry: -1.1, s: 0.5},
]));
full('beam', beam([0, 0, 0], [3, 4, -2], 0.3, NEUTRAL.steel, 0.5));
full('beam_down', beam([1, 5, 1], [1, 0, 1], 0.2, NEUTRAL.steel));
full('ring', mergeGeometries(ring(5, 0.2, PAL.violet, 1, 2, 3, 0.6, 12)));

// 샘플
for (const seed of [1, 2, 3, 77, 123456]) {
  const b = sampleBuilding(seed);
  full(`building_${seed}`, b.solid);
  full(`building_${seed}_glow`, b.glow);
}
for (const kind of [0, 1, 2] as const) full(`tree_${kind}`, sampleTree(kind, 5).solid);
full('rock', sampleRock(9).solid);
const lamp = sampleLamp();
full('lamp', lamp.solid);
full('lamp_glow', lamp.glow);

// 시험장(큰 지오메트리는 합계만)
const pg = buildProvingGround(1);
for (const name of ['pg:solid', 'pg:props', 'pg:glow']) summary(name.replace(':', '_'), pg.root.getObjectByName(name).geometry);
out.push(`val pg_buildings ${pg.stats.buildings}`);

// srgb 색 모드
setColorMode('srgb');
full('srgb_box', box(1, 1, 1, CITY.brick));
setColorMode('legacy');

process.stdout.write(out.join('\n') + '\n');
