// citygen(TS)로 C++ 도시 생성 비교 기준을 만든다. 저장소 뿌리에서:
//   npx vite-node engine/tests/fixtures/gen_city.ts > engine/tests/fixtures/city.txt
// city/gen 을 바꾸면 다시 만들어 커밋한다. 원본은 손으로 만든 작은 표본 도시들이다.
import {buildRoadsAndTerrain} from '../../../city/gen/build.ts';
import {canonicalJson, fnvHex} from '../../../city/gen/bytes.ts';
import {encodeHeights} from '../../../city/city-terrain-codec.ts';
import type {CitySource} from '../../../city/city-schema.ts';

const out: string[] = ['# city.txt: gen_city.ts가 만든 C++ citygen 비교 기준. 손으로 고치지 않는다.'];
const h = (v: unknown) => fnvHex(canonicalJson(v));

function grid(cols: number, rows: number, cell: number, x0: number, z0: number, f: (x: number, z: number) => number) {
  const cm: number[] = [];
  for (let j = 0; j < rows; j++) for (let i = 0; i < cols; i++) cm.push(Math.round(f(x0 + i * cell, z0 + j * cell) * 100));
  return {cm, ref: {cell, x0, z0, cols, rows, encoding: 'delta-cm-b64' as const, data: encodeHeights(cm)}};
}
const empty = {zones: [], parcels: [], buildings: [], anchors: [], parking: [], greenery: [], props: [], exceptions: []};

function hills(x: number, z: number) {
  return 3 + 4 * Math.sin(x / 60) * Math.cos(z / 45) + 0.02 * x + 1.5 * Math.sin((x + z) / 23);
}

function sampleA(): CitySource {
  const g = grid(81, 81, 5, -200, -200, hills);
  const hAt = (x: number, z: number) => hills(x, z);
  const yb0 = Math.round(hAt(-60, 140) * 100) / 100, yb1 = Math.round(hAt(60, 140) * 100) / 100;
  return {
    schemaVersion: 1, cityRevision: 3, generatorVersion: 1, seed: 1234,
    bounds: [[-200, -200], [200, -200], [200, 200], [-200, 200]],
    terrain: {grid: g.ref, edits: [
      {kind: 'pad', id: 'p1', x: -150, z: -100, r: 20, falloff: 15},
      {kind: 'pad', id: 'p2', x: 150, z: 60, r: 14, y: 6, falloff: 10, warp: {amp: 0.4, lambda: 40, seed: 7}},
      {kind: 'brush', id: 'b1', mode: 'raise', r: 12, strength: 0.9, pts: [[-60, -150], [-20, -130], [20, -150]], warp: {amp: 0.3, lambda: 30, seed: 3}},
      {kind: 'brush', id: 'b2', mode: 'smooth', r: 15, strength: 0.6, pts: [[100, 100], [130, 80]]},
      {kind: 'brush', id: 'b3', mode: 'flatten', r: 10, strength: 0.8, pts: [[-150, 60]]},
      {kind: 'corridor', id: 'c1', roadId: 'C', cut: 2, fill: 2, shoulder: 1},
    ]},
    roads: [
      {id: 'A', cls: 'arterial1', curve: 'line', pts: [[-190, -5], [0, 0], [190, 8]]},
      {id: 'B', cls: 'collector', curve: 'catmull', pts: [[5, -190], [15, -90], [2, 10], [-8, 110], [0, 190]]},
      {id: 'C', cls: 'local', curve: 'line', pts: [[-110, -170], [-105, 170]]},
      {id: 'D', cls: 'local', curve: 'catmull', oneWay: true, pts: [[60, 1.4], [110, -60], [150, -130]], lanes: {walk: 3}},
      {id: 'E', cls: 'arterial2', curve: 'line', pts: [[-190, 140], [-60, 140], [60, 140], [190, 140]], segments: [
        {id: 'e0', from: 0, to: 1, layer: 0, kind: 'ground'},
        {id: 'e1', from: 1, to: 2, layer: 1, kind: 'bridge', heights: [{s: 130, y: yb0 + 0.2}, {s: 190, y: (yb0 + yb1) / 2 + 1.5}, {s: 250, y: yb1 + 0.2}], lanes: {parkL: 0, parkR: 0}},
        {id: 'e2', from: 2, to: 3, layer: 0, kind: 'ground'},
      ]},
      {id: 'G', cls: 'local', curve: 'line', pts: [[160, -180], [175, -160]], segments: [
        {id: 'g0', from: 0, to: 1, layer: 0, kind: 'ground', heights: [{s: 0, y: 0}, {s: 25, y: 12}]},
      ]},
      {id: 'H', cls: 'local', curve: 'catmull', pts: [[-170, -60], [-140, -40], [-112, -30]]},
    ],
    nodes: [
      {id: 'n1', kind: 'signal', at: [3, 0], layer: 0, roads: ['A', 'B']},
      {id: 'n2', kind: 'roundabout', at: [-107.5, -3.5], layer: 0, roads: ['A', 'C']},
    ],
    ramps: [],
    ...empty,
  } as CitySource;
}

function sampleB(): CitySource {
  const f = (x: number, z: number) => 10 + 0.05 * z + 2 * Math.cos(x / 35);
  const g = grid(61, 41, 5, -150, -100, f);
  return {
    schemaVersion: 1, cityRevision: 1, generatorVersion: 1, seed: 99,
    bounds: [[-150, -100], [150, -100], [150, 100], [-150, 100]],
    terrain: {grid: g.ref, edits: []},
    roads: [
      {id: 'x1', cls: 'expressway', curve: 'catmull', pts: [[-140, -80], [-40, -20], [40, 20], [140, 80]]},
      {id: 'x2', cls: 'arterial2', curve: 'line', pts: [[-140, 60], [140, 60]]},
      {id: 'x3', cls: 'collector', curve: 'line', pts: [[-20, -90], [-20, 90]]},
      {id: 'x4', cls: 'local', curve: 'catmull', pts: [[60, -90], [80, -40], [70, 0], [90, 90]]},
    ],
    nodes: [],
    ramps: [],
    ...empty,
  } as CitySource;
}

for (const [name, src] of [['a', sampleA()], ['b', sampleB()]] as const) {
  const r = buildRoadsAndTerrain(src, {validate: true});
  const c = r.compiled as any;
  out.push(`city ${name}`);
  out.push(`source ${JSON.stringify(src)}`);
  for (const k of ['header', 'bounds', 'terrain', 'roads', 'ribbons', 'junctions', 'rejected']) out.push(`hash ${k} ${h(c[k])}`);
  out.push(`hash compiled ${h(c)}`);
  out.push(`hash warnings ${h(r.warnings)}`);
  for (const rd of c.roads) out.push(`hash road:${rd.id} ${h(rd)}`);
  c.ribbons.forEach((ch: any, i: number) => out.push(`hash chunk:${i}:${ch.layer}:${ch.surface}:${ch.key} ${h(ch)}`));
  for (const j of c.junctions) out.push(`hash junction:${j.id} ${h(j)}`);
  const s = r.stats;
  for (const k of ['roadsIn', 'roadsOut', 'roadsRejected', 'roadLengthM', 'junctions', 'ribbonChunks', 'ribbonVertices', 'ribbonTriangles', 'compiledJsonBytes'] as const) out.push(`stat ${k} ${s[k]}`);
  out.push(`stat warnings ${r.warnings.length}`);
  out.push(`info rejected ${r.rejected.map(x => x.owner + ':' + x.code).join(',')}`);
  out.push(`info junctions ${c.junctions.map((j: any) => `${j.id}:${j.kind}:${j.arms.length}`).join(',')}`);
}
console.log(out.join('\n'));
