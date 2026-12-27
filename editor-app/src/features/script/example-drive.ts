// 예제 게임 "도시 운전": 건물 사이 길을 차로 돌며 관문을 차례로 지난다. 탈것, 관절(차단기), 래그돌(치이면 쓰러지는 허수아비), 기록 저장을 쓴다.
import type {Engine} from '@prism/editor';
import {app, page, STYLE} from './example-ai.js';
import {addExample, SOLID, type AddNode, type V3} from './example.js';

const H = 120, EDGE = 70;

export const DRIVE_SCRIPTS: Record<string, string> = {
  'drive/car.ts': `// 차: WASD로 몰고 Space는 손 브레이크. R이면 마지막 관문으로 돌아간다. 달리는 값은 인스펙터의 탈것과 바퀴에서 고친다.
import Race from './race';

export default class extends Script {
  start() {
    this.race = scene.find('Race')!.script(Race)!;
    camera.follow(this.node, {turn: true, offset: [0, 3.2, 7.5], height: 1.2, smooth: 0.12, wall: false});
  }

  update() {
    const car = this.node.vehicle;
    if (!car) return;
    if (this.race.over) car.drive({brake: 1});
    else car.control();
    ui.set('speed', Math.round(Math.abs(car.speed) * 3.6));
    if (input.pressed('restart') || this.node.worldPosition.y < ${H - 10}) this.put(this.race.last());
  }

  put(at: {position: Vec3; yaw: number}) {
    this.node.worldPosition = at.position;
    this.node.rotation = [0, at.yaw, 0];
    this.node.velocity = [0, 0, 0];
    this.node.angularVelocity = [0, 0, 0];
  }

  race!: Race;
}
`,
  'drive/race.ts': `// 규칙: 이름 차례로 관문을 지나면 끝. 가장 빠른 기록은 저장된다.
export const values = {near: 6};

export default class Race extends Script {
  start() {
    this.car = scene.find('Car')!;
    this.gates = scene.withTag('gate').sort((a, b) => a.name.localeCompare(b.name));
    this.from = {position: this.car.worldPosition.clone(), yaw: this.car.rotation.y};
    this.gates.forEach((g, i) => { g.visible = i === 0; });
    ui.set('total', this.gates.length);
    ui.set('passed', 0);
    ui.set('hits', 0);
    ui.set('best', save.get('drive-best', 0));
    ui.on('again', () => game.restart());
  }

  update(dt: number) {
    if (this.over) return;
    if (this.passed === 0 && Math.abs(this.car.vehicle!.speed) < 0.5 && this.time === 0) return;  // 출발하면 잰다
    this.time += dt;
    ui.set('time', this.time.toFixed(1));
    const gate = this.gates[this.passed], at = gate.worldPosition, me = this.car.worldPosition;
    gate.rotation.y += 90 * dt;
    if (Math.hypot(at.x - me.x, at.z - me.z) > this.values.near) return;
    gate.visible = false;
    ui.set('passed', ++this.passed);
    const next = this.gates[this.passed];
    this.from = {position: new Vec3(at.x, me.y + 0.3, at.z), yaw: next ? Math.atan2(at.x - next.worldPosition.x, at.z - next.worldPosition.z) * 180 / Math.PI : 0};
    if (next) { next.visible = true; return; }
    this.over = true;
    const best = save.get('drive-best', 0);
    if (!best || this.time < best) save.set('drive-best', Math.round(this.time * 10) / 10);
    ui.set('best', save.get('drive-best', 0));
    ui.set('over', true);
  }

  last() { return this.from; }

  car!: GameNode;
  gates!: GameNode[];
  from!: {position: Vec3; yaw: number};
  passed = 0;
  time = 0;
  over = false;
}
`,
  'drive/dummy.ts': `// 허수아비: 차에 닿으면 뼈가 몸체가 되어 날아가고, 누워 있다가 다시 일어난다.
export default class extends Script {
  async onContact(other: GameNode | null) {
    const car = other?.vehicle;
    if (!car || this.node.isRagdoll || Math.abs(car.speed) < 2) return;
    const v = other!.velocity;
    const doll = this.node.ragdoll({velocity: [v.x * 0.8, 1.5 + Math.abs(car.speed) * 0.1, v.z * 0.8]});
    ui.set('hits', (ui.get('hits') ?? 0) + 1);
    camera.shake(0.15, 0.25);
    await wait(5);
    doll.stop({fade: 0.8});
  }
}
`,
};

export const DRIVE_SCREEN: Record<string, string> = {
  'index.html': page('WASD 몰기 · Space 손 브레이크 · R 마지막 관문으로', '도착'),
  'style.css': STYLE,
  'app.ts': app("(now.speed ?? 0) + ' km/h   ' + (now.passed ?? 0) + ' / ' + (now.total ?? 0) + '   ' + (now.time ?? '0.0') + '초'",
    "'도착! ' + (now.time ?? 0) + '초 · 가장 빠른 기록 ' + (now.best ?? 0) + '초 · 넘어뜨린 허수아비 ' + (now.hits ?? 0)"),
};

type Bone = [name: string, up: string, at: V3, mid: V3, size: V3];
const BONES: Bone[] = [
  ['Hips', '', [0, 1, 0], [0, 0.05, 0], [0.34, 0.24, 0.22]], ['Chest', 'Hips', [0, 0.2, 0], [0, 0.2, 0], [0.4, 0.38, 0.24]],
  ['Head', 'Chest', [0, 0.45, 0], [0, 0.12, 0], [0.22, 0.26, 0.24]],
  ['ArmL', 'Chest', [-0.24, 0.34, 0], [0, -0.15, 0], [0.1, 0.28, 0.1]], ['HandL', 'ArmL', [0, -0.3, 0], [0, -0.15, 0], [0.09, 0.28, 0.09]],
  ['ArmR', 'Chest', [0.24, 0.34, 0], [0, -0.15, 0], [0.1, 0.28, 0.1]], ['HandR', 'ArmR', [0, -0.3, 0], [0, -0.15, 0], [0.09, 0.28, 0.09]],
  ['LegL', 'Hips', [-0.1, -0.08, 0], [0, -0.22, 0], [0.15, 0.42, 0.15]], ['FootL', 'LegL', [0, -0.45, 0], [0, -0.22, 0], [0.12, 0.44, 0.12]],
  ['LegR', 'Hips', [0.1, -0.08, 0], [0, -0.22, 0], [0.15, 0.42, 0.15]], ['FootR', 'LegR', [0, -0.45, 0], [0, -0.22, 0], [0.12, 0.44, 0.12]]];
/** 팔을 흔드는 클립 하나 */
const WAVE = {name: 'wave', length: 1.2, channels: [{path: 'Hips/Chest/ArmR', prop: 'rotation', keys: [{t: 0, v: [0, 0, 150]}, {t: 0.6, v: [0, 0, 110]}, {t: 1.2, v: [0, 0, 150]}]}]};

function dummy(node: AddNode, at: V3, color: V3) {
  const rest = {} as Record<string, unknown>, ids = {} as Record<string, number>, paths = {} as Record<string, string>;
  for (const [name, up, position] of BONES) {
    paths[name] = up ? `${paths[up]}/${name}` : name;
    rest[paths[name]] = {position};
  }
  const top = node('Dummy', 'empty', at, [1, 1, 1], null, {
    animator: {rest, clips: [WAVE], autoplay: 'wave'}, ragdoll: {mass: 40}, script: {file: 'drive/dummy.ts'},
    body: {type: 'static'}, collider: {size: [1.6, 1.9, 1.6], center: [0, 0.95, 0], trigger: true}});
  for (const [name, up, position, mid, size] of BONES) {
    ids[name] = node(name, 'empty', position, [1, 1, 1], null, {}, up ? ids[up] : top);
    node('Skin', 'box', mid, size, name === 'Head' ? [0.95, 0.8, 0.65] : color, {}, ids[name]);
  }
}

function car(node: AddNode, at: V3): number {
  const id = node('Car', 'empty', at, [1, 1, 1], null, {
    body: {type: 'dynamic', mass: 1200}, collider: {size: [1.8, 0.7, 4.2], center: [0, 0.65, 0]}, vehicle: {max_speed: 110}, script: {file: 'drive/car.ts'}});
  node('Hull', 'box', [0, 0.65, 0], [1.8, 0.55, 4.2], [0.9, 0.25, 0.2], {}, id);
  node('Cabin', 'box', [0, 1.15, 0.2], [1.5, 0.5, 2], [0.15, 0.18, 0.24], {}, id);
  for (const z of [-1.35, 1.35])
    for (const x of [-0.85, 0.85])
      node('Wheel', 'cylinder', [x, 0.35, z], [0.7, 0.25, 0.7], [0.1, 0.1, 0.11],
        {transform: {position: [x, 0.35, z], rotation: [0, 0, 90], scale: [0.7, 0.25, 0.7]}, wheel: {radius: 0.35, steer: z < 0, handbrake: z > 0}}, id);
  return id;
}

/** 관문의 자리 (차례대로) */
export const GATES: [number, number][] = [[20, 0], [20, -61], [-20, -61], [-20, -20], [-61, -20], [-61, 20], [-20, 20], [-20, 61], [20, 61]];

/** 만든 씬 이름. 실패하면 던진다 */
export function buildDrive(engine: Engine): string {
  return addExample(engine, {
    name: '도시 운전', scripts: DRIVE_SCRIPTS, screen: 'drive-hud', files: DRIVE_SCREEN, input: {restart: ['KeyR', 'Pad3']},
    build(node) {
      node('Road', 'box', [0, H - 0.5, 0], [EDGE * 2, 1, EDGE * 2], [0.2, 0.21, 0.24], SOLID);
      for (const s of [-1, 1]) {
        node('Wall', 'box', [0, H + 0.6, s * EDGE], [EDGE * 2, 1.2, 0.6], [0.75, 0.75, 0.78], SOLID);
        node('Wall', 'box', [s * EDGE, H + 0.6, 0], [0.6, 1.2, EDGE * 2], [0.75, 0.75, 0.78], SOLID);
      }
      for (const [i, x] of [-40, 0, 40].entries())
        for (const [k, z] of [-40, 0, 40].entries()) {
          const tall = 10 + (i * 7 + k * 5) % 4 * 5, tone = 0.45 + (i + k * 2) % 3 * 0.12;
          node('Building', 'box', [x, H + tall / 2, z], [24, tall, 24], [tone, tone * 0.95, tone * 0.88], SOLID);
        }
      for (const [i, [x, z]] of GATES.entries())
        node(`Gate ${i + 1}`, 'cone', [x, H + 4, z], [2, 2.4, 2], [1, 0.8, 0.2], {transform: {position: [x, H + 4, z], rotation: [180, 0, 0], scale: [2, 2.4, 2]}, tag: {tags: ['gate']}, collider: {enabled: false}});
      for (const [x, y, z] of [[13.4, 0, -20], [14.6, 0, -20], [15.8, 0, -20], [14, 1, -20], [15.2, 1, -20], [14.6, 2, -20]])
        node('Crate', 'box', [x, H + y + 0.5, z], [1, 1, 1], [0.72, 0.52, 0.3], {body: {type: 'dynamic', mass: 15}, collider: {}});
      // 차단기: 밀면 열리고 스스로 돌아온다
      node('Post', 'box', [-68, H + 0.75, 0], [0.5, 1.5, 0.5], [0.85, 0.85, 0.3], SOLID);
      node('Bar', 'box', [-62.2, H + 1, 0], [11, 0.25, 0.25], [0.95, 0.3, 0.25],
        {body: {type: 'dynamic', mass: 15}, collider: {}, joint: {type: 'hinge', to: 'Post', axis: [0, 1, 0], anchor: [-0.5, 0, 0], hold: 900, damping: 500}});
      for (const [i, [x, z]] of ([[24, 18], [-16, -30], [-26, -20], [-57, 10], [-24, 40]] as const).entries()) dummy(node, [x, H, z], [[0.3, 0.55, 0.9], [0.4, 0.75, 0.45], [0.85, 0.5, 0.8]][i % 3] as V3);
      node('Race', 'empty', [0, H, 0], [1, 1, 1], null, {script: {file: 'drive/race.ts'}});
      return car(node, [20, H, 40]);
    },
  });
}
