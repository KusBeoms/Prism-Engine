// citygen(TS)로 C++ 도시 생성 비교 기준을 만든다. 저장소 뿌리에서:
//   npx vite-node engine/tests/fixtures/gen_city.ts > engine/tests/fixtures/city.txt
// city/gen 을 바꾸면 다시 만들어 커밋한다. 원본은 손으로 만든 작은 표본 도시들이다.
import {buildCity, buildRoadsAndTerrain} from '../../../city/gen/build.ts';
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

// ── 배치 표본: 구역·필지·명시 건물·앵커·녹지·예외를 더한 도시 ──
const door = (z: number) => ({x: 0, z, w: 2, h: 2.5, facing: 's' as const});
function placeA(): CitySource {
  const a = sampleA();
  return {
    ...a,
    zones: [
      {id: 'z1', use: 'residential', poly: [[-100, -180], [-2, -180], [-2, -12], [-100, -12]]},
      {id: 'z2', use: 'commercial', name: '시장', poly: [[12, -70], [70, -70], [70, -10], [12, -10]]},
      {id: 'z3', use: 'park', poly: [[-190, 12], [-116, 12], [-116, 125], [-190, 125]]},
      {id: 'z4', use: 'office', density: 0.8, poly: [[12, 12], [120, 12], [120, 125], [12, 125]]},
      {id: 'z5', use: 'water', poly: [[150, 150], [195, 150], [195, 195], [150, 195]]},
      {id: 'z6', use: 'farm', poly: [[-190, -190], [-118, -190], [-118, -70], [-190, -70]]},
      {id: 'z7', use: 'nature', poly: [[130, -100], [195, -100], [195, -20], [130, -20]]},
      {id: 'z8', use: 'residential', style: 'apartment', poly: [[-100, 12], [-2, 12], [-2, 125], [-100, 125]]},
    ],
    parcels: [
      {id: 'P1', road: 'A', side: 'right', t0: 150, t1: 175, depth: 24},
      {id: 'P2', road: 'B', side: 'left', t0: 300, t1: 322, depth: 22, zone: 'z8'},
    ],
    buildings: [
      {id: 'b-hall', x: -60, z: 70, w: 20, d: 16, rot: 0, floors: 3, style: 'civic', interior: {mode: 'onsite', door: door(8), floors: 3, floorH: 4}},
      {id: 'b-p1', parcel: 'P1', x: 0, z: 0, w: 10, d: 10, rot: 0, floors: 2, style: 'house', interior: {mode: 'onsite', door: door(5), floors: 2, floorH: 3}},
    ],
    anchors: [
      {id: 'base1', kind: 'base', x: -150, z: 60, fixed: true, flattenRadius: 10},
      {id: 'st1', kind: 'stadium', x: 160, z: 95, fixed: false, flattenRadius: 0},
    ],
    greenery: [
      {id: 'st-local', kind: 'streetTree', roadClass: 'local', species: ['pine', 'round'], spacing: {min: 7, target: 9, max: 12}, clearance: 3},
      {id: 'lawn-park', kind: 'lawn', zone: 'z3', species: ['round'], spacing: {min: 4, target: 6, max: 8}, clearance: 1.5, coverage: 0.6},
    ],
    exceptions: [
      {kind: 'noBuild', id: 'nb1', poly: [[-60, -60], [-40, -60], [-40, -40], [-60, -40]], reason: '공터'},
      {kind: 'style', id: 'sx1', target: 'b-hall', style: 'landmark'},
      {kind: 'fixed', id: 'fx1', target: 'b-hall', x: -58, z: 72},
    ],
  } as CitySource;
}
function placeB(): CitySource {
  const b = sampleB();
  return {
    ...b,
    zones: [
      {id: 'q1', use: 'office', density: 0.9, poly: [[-140, 64], [-24, 64], [-24, 98], [-140, 98]]},
      {id: 'q2', use: 'industrial', poly: [[-16, -95], [56, -95], [56, -30], [-16, -30]]},
      {id: 'q3', use: 'residential', poly: [[-16, 0], [140, 0], [140, 56], [-16, 56]]},
    ],
    props: [
      {id: 'lamp.c', kind: 'lamp', roadClass: 'collector', side: 'both', spacing: {min: 20, target: 25, max: 30}, offset: 0.5, clearance: 3},
      {id: 'bench.l', kind: 'bench', roadClass: 'local', side: 'right', spacing: {min: 30, target: 40, max: 60}, offset: 1, clearance: 4},
    ],
  } as CitySource;
}
for (const [name, src] of [['pa', placeA()], ['pb', placeB()]] as const) {
  const r = buildCity(src, {validate: true});
  const c = r.compiled as any;
  out.push(`place ${name}`);
  out.push(`source ${JSON.stringify(src)}`);
  for (const k of ['terrain', 'placements', 'colliders', 'graph', 'parking', 'buildings', 'parcels', 'rejected']) out.push(`hash ${k} ${h(c[k])}`);
  out.push(`hash compiled ${h(c)}`);
  out.push(`hash graph.nodes ${h(c.graph.nodes)}`);
  out.push(`hash graph.edges ${h(c.graph.edges)}`);
  for (const b of c.buildings) out.push(`hash building:${b.id} ${h(b)}`);
  for (const p of c.parcels) out.push(`hash parcel:${p.id} ${h(p)}`);
  const kinds = new Map<string, any[]>();
  for (const p of c.placements) { const k = p.kind === 'tree' ? `tree:${p.owner}` : p.kind; (kinds.get(k) ?? kinds.set(k, []).get(k)!).push(p); }
  for (const [k, v] of kinds) out.push(`hash placements:${k} ${h(v)}`);
  const pk = new Map<string, any[]>();
  for (const p of c.parking) { const k = p.id.split('-')[0]; (pk.get(k) ?? pk.set(k, []).get(k)!).push(p); }
  for (const [k, v] of pk) out.push(`hash parking:${k} ${h(v)}`);
  out.push(`stat compiledJsonBytes ${r.stats.compiledJsonBytes}`);
  const ps = r.place!;
  out.push(`stat buildings ${ps.buildings}`);
  out.push(`stat lotsAccepted ${ps.lots.accepted}`);
  out.push(`stat lotsTried ${ps.lots.tried}`);
  out.push(`stat props ${Object.values(ps.props).reduce((a, b) => a + b, 0)}`);
  out.push(`stat treesZone ${ps.trees.zone}`);
  out.push(`stat treesEdge ${ps.trees.edge}`);
  out.push(`stat graphNodes ${ps.graph.nodes}`);
  out.push(`stat graphEdges ${ps.graph.edges}`);
  out.push(`info rejected ${c.rejected.map((x: any) => x.owner + ':' + x.code).join(',')}`);
  out.push(`info counts lots=${ps.lots.accepted} buildings=${ps.buildings} props=${JSON.stringify(ps.props)} trees=${JSON.stringify(ps.trees)} parking=${JSON.stringify(ps.parking)} graph=${JSON.stringify(ps.graph)}`);
}
console.log(out.join('\n'));
