// citygen(TS)로 C++ 도시 생성 비교 기준을 만든다. 저장소 뿌리에서:
//   npx vite-node engine/tests/fixtures/gen_city.ts > engine/tests/fixtures/city.txt
// city/gen 을 바꾸면 다시 만들어 커밋한다. 원본은 손으로 만든 작은 표본 도시들이다.
import {buildCity, buildRoadsAndTerrain} from '../../../city/gen/build.ts';
import {canonicalJson, fnvHex} from '../../../city/gen/bytes.ts';
import {encodeHeights} from '../../../city/city-terrain-codec.ts';
import type {CitySource, PortSource} from '../../../city/city-schema.ts';
import {validateCitySource} from '../../../city/city-validate.ts';
import {buildModel, craneAtClock, dockedSpan, shipState} from '../../../city/gen/port-schedule.ts';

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

// 램프 표본: 지상 고속도로 ↔ 고가 간선도로를 램프 도로로 잇는다
function sampleC(): CitySource {
  const b = sampleB();
  return {
    ...b, seed: 7,
    roads: [
      {id: 'x1', cls: 'expressway', curve: 'line', pts: [[-140, -40], [140, -40]]},
      {id: 'x2', cls: 'arterial2', curve: 'line', pts: [[-140, 40], [140, 40]], segments: [
        {id: 'x2b', from: 0, to: 1, layer: 1, kind: 'bridge', heights: [{s: 0, y: 16}, {s: 280, y: 16}]},
      ]},
      {id: 'r1', cls: 'local', curve: 'line', oneWay: true, pts: [[0, -40], [20, 0], [0, 40]], segments: [
        {id: 'r1a', from: 0, to: 2, layer: 0, kind: 'ramp', heights: [{s: 0, y: 10}, {s: 89, y: 16}]},
      ]},
      {id: 'x3', cls: 'collector', curve: 'line', pts: [[-60, -95], [-60, 95]]},
    ],
    nodes: [
      {id: 'na', kind: 'rampEnd', at: [0, -40], layer: 0, roads: ['x1']},
      {id: 'nb', kind: 'rampEnd', at: [0, 40], layer: 1, roads: ['x2']},
    ],
    ramps: [{id: 'rp1', road: 'r1', fromNode: 'na', toNode: 'nb', oneWay: true}],
  } as CitySource;
}

for (const [name, src] of [['a', sampleA()], ['b', sampleB()], ['c', sampleC()]] as const) {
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
function portSrc(): PortSource {
  return {
    id: 'port1', name: '남항', deckY: 3, baseY: -8, waterY: 0,
    platforms: [
      {id: 'apron1', kind: 'apron', x0: -60, z0: 70, x1: 60, z1: 95},
      {id: 'pier1', kind: 'pier', x0: 20, z0: 95, x1: 40, z1: 140},
    ],
    yard: {blocks: [{id: 'y1', x0: -50, z0: 75, cols: 3, rows: 4, maxTiers: 3, fill: 0.6}]},
    buildings: [
      {id: 'w1', kind: 'warehouse', x0: 0, z0: 76, x1: 15, z1: 90, h: 8},
      {id: 'gh', kind: 'gatehouse', x0: 6, z0: 71, x1: 10, z1: 74, h: 3},
    ],
    gate: {x: 0, z: 70, outward: -90, width: 8},
    access: {pts: [[0, 60], [0, 64], [0, 70]], width: 7},
    berths: [{id: 'b1', x: 55, z: 117, heading: -90, length: 60, beam: 20, kinds: ['feeder'], platform: 'pier1'}],
    cranes: [{id: 'c1', berth: 'b1', x: 38, z: 117, boom: 0, gauge: 16, outreach: 30, backreach: 10, height: 40, approach: [[30, 100], [30, 110], [30, 117]], swapSide: 1, slots: [0, 15]}],
    guards: [{id: 'g1', post: 'gate', x: 0, z: 70, rot: 0}],
    routes: [{id: 'r1', pts: [[55, 420], [80, 260], [55, 117]], hold: 60}],
    ships: [{id: 's1', kind: 'feeder', berth: 'b1', route: 'r1', length: 50, beam: 14, draft: 6, bays: 4, rows: 4, tiers: 3, hull: '#3366aa', arriveAt: 30, dwell: 400}],
    schedule: {seed: 5, periodSec: 960, sailSec: 60, settleSec: 20, craneCycleSec: 90},
  };
}
function placeB(): CitySource {
  const b = sampleB();
  return {
    ...b,
    facilities: {port: portSrc()},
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
  for (const k of ['terrain', 'placements', 'colliders', 'graph', 'parking', 'buildings', 'parcels', 'rejected', 'port']) out.push(`hash ${k} ${h(c[k] ?? null)}`);
  if (c.port) for (const k of ['decks', 'access', 'edges', 'gateGap', 'colliders', 'controlled', 'quayLength']) out.push(`hash port.${k} ${h(c.port[k])}`);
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
// ── 항구 시간표: 하루 주기 안 여러 시각의 선박·크레인 모습 ──
{
  const m = buildModel(portSrc());
  out.push('sched port1');
  out.push(`sched-h0 ${m.ships.map(s => s.h0.join(',')).join(';')}`);
  out.push(`sched-order ${m.cranes.map(c => c.order.join(',')).join(';')}`);
  out.push(`sched-span ${dockedSpan(m, 0).join(',')}`);
  const v = (x: {x: number; z: number; hdg: number; carry: number; moving: boolean}) => `${x.x} ${x.z} ${x.hdg} ${x.carry} ${x.moving}`;
  for (let t = 0; t < 960; t += 3.7) {
    const s = shipState(m, 0, t), f = craneAtClock(m, 0, t);
    out.push(`sched-ship ${t} ${s.phase} ${s.x} ${s.z} ${s.heading} ${s.present} ${s.docked} ${s.tWork} ${s.gang} ${s.cycles}`);
    out.push(`sched-crane ${t} ${f.active} ${f.sc} ${f.r} ${f.y} ${f.carry} ${f.slot} ${f.slotHidden} ${f.tops.join(',')} ${f.swapId} ${v(f.u)} ${v(f.l)}`);
  }
}

// ── 원본 검증: 일부러 망가뜨린 원본의 오류 목록 ──
{
  const clone = <T>(x: T): T => JSON.parse(JSON.stringify(x));
  const cases: [string, unknown][] = [];
  cases.push(['ok-pa', placeA()], ['ok-pb', placeB()], ['ok-c', sampleC()]);
  cases.push(['ver', {...clone(sampleB()), schemaVersion: 2}]);
  cases.push(['arr', [1, 2]]);
  const m: any = clone(placeB());
  m.name = 123; m.seed = 1.5; m.bounds = [[0, 0], [10, 10], [10, 0], [0, 10]];
  m.roads[0].cls = 'bogus'; m.roads[0].lanes = {lanes: 9, laneW: 0}; m.roads[1].pts = [[0, 0], [0, 0]];
  m.roads[2].segments = [{id: 's', from: 1, to: 1, layer: 9, kind: 'bridge'}, {id: 's2', from: 0, to: 1, layer: 0, kind: 'ground', heights: [{s: 5, y: 1}, {s: 5, y: 2}, 3]}];
  m.roads[3].id = m.roads[0].id;
  m.terrain.grid.cell = 4;
  m.terrain.edits = [{kind: 'pad', id: 'p', x: 0, z: 0, r: 0, falloff: 5, warp: 5}, {kind: 'corridor', id: 'c', roadId: 'nope', cut: 1, fill: 1, shoulder: 1},
    {kind: 'brush', id: 'b', mode: 'x', r: 5, strength: 2, pts: [], warp: {amp: 2, lambda: 40, seed: 1}}];
  m.nodes = [{id: 'n', kind: 'k', at: [1], layer: 0, roads: ['x1', 'zz', 5, [1, 2], null]}];
  m.zones[0].name = '이름이아주아주아주아주아주아주아주아주긴구역이름입니다'; m.zones[1].poly = [[0, 0], [1, 0], [2, 0]];
  m.parcels = [{id: 'P', road: 'x3', side: 'up', t0: 50, t1: 40, depth: -1, zone: 'nope'}, {id: 'Q', road: 'x2', side: 'left', t0: 0, t1: 9999, depth: 5}];
  m.buildings = [{id: 'b', x: 0, z: 0, w: 10, d: 10, rot: 0, floors: 2, style: 'house', interior: {mode: 'onsite', floors: 2, floorH: 3, door: {x: 9, z: 0, w: 0, h: 2, facing: 's'}}}, {id: 'b2', x: 'a'}, 5];
  m.anchors = [{id: 'a', kind: 'base', x: 0, z: 0, fixed: 'yes', flattenRadius: 10}];
  m.ramps = [{id: 'r', road: 'x1', fromNode: 'n', toNode: 'n'}];
  m.greenery = [{id: 'g', kind: 'lawn', spacing: {min: 5, target: 3, max: 9}, clearance: 1}];
  m.props = [{id: 'p', kind: 'lamp', roadClass: 'local', side: 'both', spacing: null, offset: 1, clearance: 1}];
  m.exceptions = [{kind: 'fixed', id: 'e', target: 'nope', x: 0, z: 0}, {kind: 'style', id: 'e2', target: 'b', style: 'castle'}, {kind: 'noBuild', id: 'e3', poly: [[0, 0], [1, 1]]}];
  const pp = m.facilities.port;
  pp.platforms[1].x1 = pp.platforms[1].x0; pp.ships[0].hull = 'blue'; pp.ships[0].length = 500; pp.cranes[0].slots = [5, 2];
  pp.cranes[0].approach = [[30, 100], [300, 117]]; pp.cranes[0].swapSide = 0; pp.schedule.periodSec = 100; pp.berths[0].kinds = ['feeder', 'tanker'];
  cases.push(['many', m]);
  const m2: any = clone(placeB());
  m2.facilities = 'x'; delete m2.terrain;
  cases.push(['fac', m2]);
  const m3: any = clone(placeB());
  const p3 = m3.facilities.port;
  p3.berths[0].length = 40; p3.routes[0].pts[2] = [50, 117]; p3.cranes[0].slots = [0, 99]; p3.yard.blocks[0].cols = 20; p3.gate = null; p3.schedule.seed = -1;
  cases.push(['port', m3]);
  for (const [name, raw] of cases) {
    const r = validateCitySource(raw);
    out.push(`valid ${name} ${r.ok} ${r.errors.length}`);
    out.push(`vsource ${JSON.stringify(raw)}`);
    for (const e of r.errors) out.push(`verr ${e.path}|${e.code}|${e.msg}`);
  }
}
console.log(out.join('\n'));
