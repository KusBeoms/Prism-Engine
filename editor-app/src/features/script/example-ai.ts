// AI를 쓰는 예제 둘: 5대5 축구(에이전트, 서로 피하기, 상태 기계)와 적이 쫓아오는 슈팅(시야, 행동 트리, 풀).
import type {Engine} from '@prism/editor';
import {addExample, SOLID, type V3} from './example.js';
import {buildField, GOAL, H} from './example-soccer.js';

const HALF_X = 20, HALF_Z = 12;

export const TEAM_SCRIPTS: Record<string, string> = {
  'team/player.ts': `// 선수 하나. 사람이 모는 선수는 human을 켠다. 나머지는 상태 기계가 몬다.
import Match from './match';

export const values = {team: 0, human: false, keeper: false, homeX: 0, homeZ: 0, speed: 5};

export default class extends Script {
  start() {
    this.ball = scene.withTag('ball')[0];
    this.match = scene.find('Match')!.script(Match)!;
    this.side = this.values.team === 0 ? 1 : -1;  // 공격하는 쪽
    this.body = this.values.human ? this.node.character({height: 1.7, radius: 0.4}) : this.node.agent({speed: this.values.speed, height: 1.7, radius: 0.4});
    this.home = this.body.feet.clone();
    if (this.values.human) return;
    this.brain = machine({
      // 자리 지키기: 공을 따라 자리가 옮겨 간다
      hold: {
        enter() { this.next = 0; },
        update() {
          if (this.match.playing && this.match.chaser[this.values.team] === this.node.id) return 'chase';
          if (game.time < this.next) return;
          this.next = game.time + 0.4;
          this.agent.goTo(this.spot(), {reach: 0.5});
        },
      },
      // 공 뒤로 가서 찬다
      chase: {
        update() {
          if (!this.match.playing || this.match.chaser[this.values.team] !== this.node.id) return 'hold';
          const ball = this.ball.worldPosition, far = Math.hypot(ball.x - this.body.feet.x, ball.z - this.body.feet.z);
          if (far < 1.1) this.shoot();
          if (game.time < this.next) return;
          this.next = game.time + 0.15;
          this.agent.goTo([ball.x - this.side * 0.4, this.home.y, ball.z], {reach: 0.2});
        },
      },
    }, 'hold');
  }

  get agent(): Agent { return this.body as Agent; }

  spot(): Vec3 {
    const v = this.values, ball = this.ball.worldPosition;
    if (v.keeper) return new Vec3(v.homeX, this.home.y, Math.max(-2, Math.min(2, ball.z)));
    return new Vec3(Math.max(-18, Math.min(18, v.homeX + ball.x * 0.6)), this.home.y, v.homeZ + ball.z * 0.25);
  }

  update() {
    if (!this.values.human) return;
    const yaw = this.match.playing ? this.body.walk({speed: this.values.speed + 0.8, run: this.values.speed + 2, jump: 0, yaw: 0}) : (this.body.move(0, 0), null);
    if (yaw !== null) this.node.rotation = [0, yaw, 0];
    if (input.pressed('kick')) this.shoot();
  }

  // 골대로. 앞이 막혔으면 가장 앞선 우리 편에게
  shoot() {
    if (game.time < this.ready) return;
    const ball = this.ball.worldPosition.clone(), to = ball.sub(this.body.feet);
    if (Math.hypot(to.x, to.z) > 1.7) return;
    this.ready = game.time + 0.5;
    let aim = new Vec3(this.side * ${HALF_X + 2}, ball.y, (Math.random() - 0.5) * 3);
    if (this.values.human) aim = ball.add(this.node.forward.scale(10));
    else if (Math.abs(aim.x - ball.x) > 12) {
      const mates = this.match.team(this.values.team).filter((p) => p !== this && (p.body.feet.x - ball.x) * this.side > 3);
      if (mates.length) aim = mates[Math.floor(Math.random() * mates.length)].body.feet.clone();
    }
    const d = aim.sub(ball), l = Math.max(1, Math.hypot(d.x, d.z)), power = Math.min(9, 4 + l * 0.35);
    this.ball.velocity = [d.x / l * power, 1.5, d.z / l * power];
  }

  body!: Character;
  ball!: GameNode;
  match!: Match;
  brain!: Machine;
  home!: Vec3;
  side = 1;
  next = 0;
  ready = 0;
}
`,
  'team/match.ts': `// 경기 규칙과 누가 공을 쫓을지: 편마다 공에 가장 가까운 한 명
import Player from './player';

export const values = {halfX: ${HALF_X}, goal: ${GOAL}, seconds: 120};

export default class extends Script {
  chaser = [0, 0];
  playing = false;
  left = 0;
  start() {
    this.ball = scene.withTag('ball')[0];
    this.spot = this.ball.worldPosition.clone();
    this.left = this.values.seconds;
    ui.set('score', [0, 0]);
    ui.on('again', () => game.restart());
    camera.fov = 45;
    camera.follow(this.ball, {offset: [0, 15, 15], smooth: 0.4, wall: false});
    after(0.5, () => { this.playing = true; });
    every(0.25, () => this.pick());
  }

  team(t: number): Player[] {
    this.all ??= scene.withTag('player').map((n) => n.script(Player)!);
    return this.all.filter((p) => p.values.team === t);
  }

  pick() {
    const b = this.ball.worldPosition;
    for (const t of [0, 1]) {
      let best = 1e9;
      for (const p of this.team(t)) {
        const f = p.body.feet, d = Math.hypot(f.x - b.x, f.z - b.z) * (p.node.id === this.chaser[t] ? 0.8 : 1);
        if (p.values.human || (p.values.keeper && d > 5) || d >= best) continue;
        best = d;
        this.chaser[t] = p.node.id;
      }
    }
  }

  update(dt: number) {
    if (!this.playing) return;
    this.left = Math.max(0, this.left - dt);
    ui.set('left', Math.ceil(this.left));
    if (!this.left) {
      this.playing = false;
      return ui.set('over', true);
    }
    const p = this.ball.worldPosition, v = this.values;
    if (p.y < this.spot.y - 5) return this.kickOff();
    if (Math.abs(p.x) > v.halfX + 0.3 && Math.abs(p.z) < v.goal) this.scored(p.x > 0 ? 0 : 1);
  }

  async scored(side: number) {
    this.playing = false;
    const score = [...ui.get('score')];
    score[side] += 1;
    ui.set('score', score);
    await wait(1.5);
    this.kickOff();
  }

  kickOff() {
    this.ball.worldPosition = this.spot;
    this.ball.velocity = [0, 0, 0];
    this.ball.angularVelocity = [0, 0, 0];
    for (const p of [...this.team(0), ...this.team(1)]) p.body.teleport(p.home);
    this.playing = true;
  }

  ball!: GameNode;
  spot!: Vec3;
  all?: Player[];
}
`,
};

export const STYLE = `body { margin: 0; font: 600 18px/1.4 system-ui, sans-serif; color: #fff; text-shadow: 0 1px 3px #0009; text-align: center; }
#score { margin: 12px 0 0; font-size: 36px; font-variant-numeric: tabular-nums; }
#hint { position: fixed; left: 0; right: 0; bottom: 14px; margin: 0; font-size: 14px; font-weight: 500; }
section { position: fixed; inset: 0; display: grid; gap: 12px; place-content: center; background: #0009; }
section[hidden] { display: none; }
h1 { margin: 0; font-size: 32px; }
button { padding: 10px 22px; border: 0; border-radius: 8px; font: inherit; color: #14202e; background: #ffd45e; cursor: pointer; }
`;
export const page = (hint: string, end: string) => `<!doctype html>
<html lang="ko">
<head>
  <meta charset="utf-8">
  <link rel="stylesheet" href="style.css">
</head>
<body>
  <p id="score"></p>
  <p id="hint">${hint}</p>
  <section id="end" hidden>
    <h1 id="result">${end}</h1>
    <button id="again">다시 하기</button>
  </section>
  <script type="module" src="app.js"></script>
</body>
</html>
`;
export const app = (score: string, result: string) => `const el = (id: string) => document.getElementById(id)!;
const now: Record<string, any> = {};
prism.on('state', (values) => {
  Object.assign(now, values);
  el('score').textContent = ${score};
  el('end').hidden = !now.over;
  el('result').textContent = ${result};
});
el('again').onclick = () => prism.call('script.event', {name: 'again'});
`;

export const TEAM_SCREEN: Record<string, string> = {
  'index.html': page('WASD 움직이기 · Shift 달리기 · Space 차기 (빨간 편)', '끝'),
  'style.css': STYLE,
  'app.ts': app("(now.score?.[0] ?? 0) + ' : ' + (now.score?.[1] ?? 0) + '   ' + (now.left ?? '') + '초'",
    "(now.score?.[0] ?? 0) === (now.score?.[1] ?? 0) ? '비겼습니다' : (now.score?.[0] ?? 0) > (now.score?.[1] ?? 0) ? '이겼습니다' : '졌습니다'"),
};

/** 만든 씬 이름. 실패하면 던진다 */
export function buildTeam(engine: Engine): string {
  return addExample(engine, {
    name: '5대5 축구', scripts: TEAM_SCRIPTS, screen: 'team-hud', files: TEAM_SCREEN, input: {kick: ['Space', 'Pad0']},
    build(node) {
      buildField(node, HALF_X, HALF_Z);
      node('Navigation', 'empty', [0, H, 0], [1, 1, 1], null, {navigation: {use_city: false, center: [0, 0], size: 64}});
      node('Ball', 'sphere', [0, H + 0.4, 0], [0.7, 0.7, 0.7], [1, 1, 1],
        {tag: {tags: ['ball']}, body: {type: 'dynamic', mass: 0.6, bounce: 0.6}, collider: {shape: 'sphere'}});
      node('Match', 'empty', [0, H, 0], [1, 1, 1], null, {script: {file: 'team/match.ts'}});
      let human = 0;
      const spots: [number, number, boolean][] = [[-18.5, 0, true], [-11, -5, false], [-11, 5, false], [-4, -4, false], [-4, 4, false]];
      for (const team of [1, 0])
        for (const [i, [x, z, keeper]] of spots.entries()) {
          const s = team === 0 ? 1 : -1, me = team === 0 && i === 4, color: V3 = team ? [0.25, 0.45, 0.95] : me ? [1, 0.65, 0.15] : [0.92, 0.3, 0.25];
          const id = node(me ? 'Me' : `${team ? 'Blue' : 'Red'} ${i + 1}`, 'cylinder', [x * s, H + 0.85, z], [0.8, 1.7, 0.8], color,
            {tag: {tags: ['player']}, script: {file: 'team/player.ts', values: {team, human: me, keeper, homeX: x * s, homeZ: z}}});
          if (me) human = id;
        }
      return human;
    },
  });
}

export const HUNT_SCRIPTS: Record<string, string> = {
  'hunt/hero.ts': `// 주인공: 걷는 쪽으로 쏜다. 적에 닿으면 다친다.
export const values = {speed: 5, hp: 5};

export default class extends Script {
  start() {
    this.body = this.node.character({height: 1.7, radius: 0.4});
    this.shots = scene.pool(scene.find('Bullet')!, {size: 40});
    ui.set('hp', this.values.hp);
    ui.set('kills', 0);
    ui.on('again', () => game.restart());
    camera.follow(this.node, {offset: [0, 13, 9], smooth: 0.2, wall: false});
  }

  update() {
    if (ui.get('over')) return this.body.move(0, 0);
    const yaw = this.body.walk({speed: this.values.speed, run: this.values.speed, jump: 0, yaw: 0});
    if (yaw !== null) this.node.rotation = [0, yaw, 0];
    if (input.down('shoot') && game.time > this.ready) {
      this.ready = game.time + 0.2;
      const to = this.node.forward, b = this.shots.take(this.node.worldPosition.add(to.scale(0.8)));
      if (b) b.velocity = to.scale(22);
    }
  }

  hurt() {
    if (game.time < this.safe || ui.get('over')) return;
    this.safe = game.time + 0.8;
    const hp = ui.get('hp') - 1;
    ui.set('hp', hp);
    camera.shake(0.3, 0.3);
    if (hp <= 0) ui.set('over', true);
  }

  body!: Character;
  shots!: Pool;
  ready = 0;
  safe = 0;
}
`,
  'hunt/bullet.ts': `// 총알: 맞으면 적을 쓰러뜨리고 풀로 돌아간다
import Enemy from './enemy';

export default class extends Script {
  onTake() { after(1.2, () => this.node.release()); }
  onContact(other: GameNode | null) {
    other?.script(Enemy)?.hit();
    this.node.release();
  }
}
`,
  'hunt/enemy.ts': `// 적: 보이면 쫓고, 놓치면 마지막으로 본 데까지 갔다가 서성인다. 급한 일이 앞에 있다.
import Hero from './hero';

export const values = {hp: 2};

export default class extends Script {
  onTake() {
    this.agent ??= this.node.agent();  // 크기와 빠르기는 agent 컴포넌트에서
    this.hero = scene.find('Hero')!;
    this.hp = this.values.hp;
    this.last = this.hero.worldPosition.clone();  // 처음에는 소리를 듣고 온다
    this.tree = bt.run(bt.first(
      bt.when(() => this.near(1.1), () => { this.agent.stop(); this.hero.script(Hero)!.hurt(); }),
      bt.when(() => this.node.sees(this.hero, {range: 18}), () => { this.last = this.hero.worldPosition.clone(); this.chase(); return 'running'; }),
      bt.when(() => this.last !== null, async () => { this.chasing = false; await this.agent.goTo(this.last!, {reach: 1}); this.last = null; }),
      bt.all(async () => { this.chasing = false; await this.agent.goTo(nav.random(this.agent.feet, 6) ?? this.agent.feet); }, bt.wait(1)),
    ));
  }

  onGive() { this.tree?.stop(); this.agent.stop(); this.chasing = false; }

  chase() {
    if (this.chasing) return;
    this.chasing = true;
    this.agent.follow(this.hero, {reach: 0.9});
  }

  near(d: number) { return this.agent.feet.distance(this.hero.worldPosition) < d + 0.8; }

  hit() {
    if (--this.hp > 0) return;
    ui.set('kills', ui.get('kills') + 1);
    this.node.release();
  }

  agent!: Agent;
  hero!: GameNode;
  tree?: {stop(): void};
  last: Vec3 | null = null;
  chasing = false;
  hp = 0;
}
`,
  'hunt/spawner.ts': `// 적을 보낸다: 점점 자주, 한 번에 열둘까지
export const values = {every: 2.5, most: 12};

export default class extends Script {
  start() {
    this.pool = scene.pool(scene.find('Enemy')!, {size: this.values.most, max: this.values.most});
    this.gates = scene.withTag('gate');
    this.send();
  }

  async send() {
    for (let n = 0; !ui.get('over'); ++n) {
      const g = this.gates[n % this.gates.length].worldPosition;
      this.pool.take([g.x, g.y + 0.8, g.z]);
      await wait(Math.max(0.6, this.values.every - n * 0.08));
    }
  }

  pool!: Pool;
  gates!: GameNode[];
}
`,
};

export const HUNT_SCREEN: Record<string, string> = {
  'index.html': page('WASD 움직이기 · Space나 마우스로 쏘기 · 걷는 쪽으로 나간다', '쓰러졌습니다'),
  'style.css': STYLE,
  'app.ts': app("'체력 ' + (now.hp ?? '') + '   잡은 수 ' + (now.kills ?? 0)", "'쓰러졌습니다. 잡은 수 ' + (now.kills ?? 0)"),
};

/** 만든 씬 이름. 실패하면 던진다 */
export function buildHunt(engine: Engine): string {
  return addExample(engine, {
    name: '쫓아오는 적', scripts: HUNT_SCRIPTS, screen: 'hunt-hud', files: HUNT_SCREEN, input: {shoot: ['Space', 'Mouse0', 'Pad0']},
    build(node) {
      const wall: V3 = [0.55, 0.58, 0.65];
      node('Floor', 'box', [0, H - 0.5, 0], [40, 1, 40], [0.32, 0.34, 0.38], SOLID);
      for (const s of [-1, 1]) {
        node('Wall', 'box', [0, H + 1, s * 20], [40, 2, 0.5], wall, SOLID);
        node('Wall', 'box', [s * 20, H + 1, 0], [0.5, 2, 40], wall, SOLID);
      }
      const blocks: [number, number, number, number][] = [[-8, -6, 8, 1], [8, -6, 1, 8], [-8, 7, 1, 9], [7, 8, 9, 1], [0, 0, 3, 3], [-14, 0, 3, 1], [14, 1, 3, 1], [0, -13, 5, 1], [0, 14, 5, 1]];
      for (const [x, z, w, d] of blocks) node('Block', 'box', [x, H + 1, z], [w, 2, d], [0.42, 0.5, 0.62], SOLID);
      node('Navigation', 'empty', [0, H, 0], [1, 1, 1], null, {navigation: {use_city: false, center: [0, 0], size: 64}});
      for (const [x, z] of [[-18, -18], [18, -18], [18, 18], [-18, 18]]) node('Gate', 'cylinder', [x, H + 0.03, z], [1.6, 0.06, 1.6], [0.8, 0.2, 0.25], {tag: {tags: ['gate']}});
      node('Bullet', 'sphere', [0, H - 5, 0], [0.25, 0.25, 0.25], [1, 0.9, 0.3], {state: {hidden: true}, body: {type: 'dynamic', mass: 0.05, gravity: 0}, collider: {shape: 'sphere'}, script: {file: 'hunt/bullet.ts'}});
      node('Enemy', 'cylinder', [0, H - 8, 0], [0.8, 1.6, 0.8], [0.75, 0.2, 0.3], {state: {hidden: true}, body: {type: 'static'}, collider: {}, agent: {speed: 3.2, radius: 0.4, height: 1.6}, script: {file: 'hunt/enemy.ts'}});
      node('Spawner', 'empty', [0, H, 0], [1, 1, 1], null, {script: {file: 'hunt/spawner.ts'}});
      return node('Hero', 'cylinder', [0, H + 0.85, 5], [0.8, 1.7, 0.8], [0.3, 0.75, 0.95], {body: {type: 'static'}, collider: {}, script: {file: 'hunt/hero.ts'}});
    },
  });
}
