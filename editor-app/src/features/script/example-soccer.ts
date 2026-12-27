// 예제 게임 "2인 미니 축구": 한 화면에서 둘이 하는 공놀이. 저장, 키 바꾸기, 플레이어별 입력, 따라가는 카메라, 풀, 트윈을 한 번씩 쓴다.
import type {Engine} from '@prism/editor';
import {addExample, SOLID, type AddNode, type V3} from './example.js';

export const H = 120, GOAL = 2.5;  // 경기장 높이, 골대 반 너비 (m)
const HALF_X = 14, HALF_Z = 8;     // 반 크기

export const SOCCER_SCRIPTS: Record<string, string> = {
  'kicker.ts': `// 선수: 1번은 WASD와 1번 패드, 2번은 화살표와 2번 패드. 공에 가까이서 차기를 누르면 보는 쪽으로 찬다.
export const values = {player: 1, speed: 5.5, kick: 7};

export default class extends Script {
  start() {
    this.body = this.node.character({height: 1.7, radius: 0.4});
    this.home = this.body.feet.clone();
    this.ball = scene.withTag('ball')[0];
  }

  // 키보드 하나를 둘이 나눠 쓰려고 2번의 키는 이름을 따로 두었다
  amount(name: string): number {
    const mine = input.player(this.values.player).value(name);
    return this.values.player === 2 ? Math.max(mine, input.value('p2-' + name)) : mine;
  }

  update(dt: number) {
    const v = this.values;
    if (ui.get('pause')) return this.body.move(0, 0);
    let x = this.amount('right') - this.amount('left'), z = this.amount('back') - this.amount('forward');
    const l = Math.max(1, Math.hypot(x, z));
    x /= l;
    z /= l;
    this.body.move(x * v.speed, z * v.speed);
    if (Math.hypot(x, z) > 0.1) this.node.rotation = [0, Math.atan2(-x, -z) * 180 / Math.PI, 0];
    const kick = this.amount('kick') > 0.5;
    if (kick && !this.held) this.shoot();
    this.held = kick;
  }

  shoot() {
    const to = this.ball.worldPosition.sub(this.body.feet);
    if (Math.hypot(to.x, to.z) > 1.7) return;
    this.ball.impulse(this.node.forward.scale(this.values.kick * 0.6).add(new Vec3(0, 1.2, 0)));
    camera.shake(0.05, 0.15);
  }

  body!: Character;
  home!: Vec3;
  ball!: GameNode;
  held = false;
}
`,
  'match.ts': `// 경기 규칙: 먼저 정한 골을 넣으면 이긴다. 이긴 수는 저장하고, 차기 키와 골 수는 설정으로 남는다.
import Kicker from './kicker';

export const values = {halfX: 14, halfZ: 8, goal: 2.5};

export default class extends Script {
  start() {
    this.ball = scene.withTag('ball')[0];
    this.spot = this.ball.worldPosition.clone();
    this.players = scene.withTag('player');
    this.paper = scene.pool(scene.find('Paper')!, {size: 60});
    ui.set('score', [0, 0]);
    ui.set('wins', save.get('wins', [0, 0]));
    ui.set('limit', save.settings.get('limit', 3));
    ui.set('pause', false);
    this.showKeys();
    ui.on('again', () => game.restart());
    ui.on('close', () => ui.set('pause', false));
    ui.on('limit', (n: number) => { save.settings.set('limit', n); ui.set('limit', n); });
    ui.on('rebind', async (action: string) => {
      ui.set('waiting', action);
      await input.rebind(action);
      ui.set('waiting', null);
      this.showKeys();
    });
    input.onPad((player, on) => ui.set('note', player + '번 패드 ' + (on ? '연결됨' : '빠짐')));
    camera.follow([...this.players, this.ball], {offset: [0, 11, 11], zoom: 1, smooth: 0.25, wall: false});
    camera.blend(1.5);
    camera.fov = 50;
    this.playing = true;
  }

  showKeys() {
    ui.set('keys', {'kick': input.keys('kick')[0], 'p2-kick': input.keys('p2-kick')[0]});
  }

  kickOff() {
    this.ball.worldPosition = this.spot;
    this.ball.velocity = [0, 0, 0];
    this.ball.angularVelocity = [0, 0, 0];
    for (const p of this.players) {
      const k = p.script(Kicker)!;
      k.body.teleport(k.home);
    }
    this.playing = true;
  }

  update() {
    if (input.pressed('menu') && !ui.get('waiting')) ui.set('pause', !ui.get('pause'));
    if (!this.playing) return;
    const p = this.ball.worldPosition, v = this.values;
    if (p.y < this.spot.y - 5) return this.kickOff();
    if (Math.abs(p.x) > v.halfX + 0.3 && Math.abs(p.z) < v.goal) this.scored(p.x > 0 ? 0 : 1);
  }

  async scored(side: number) {
    this.playing = false;
    const score = [...ui.get('score')], at = this.ball.worldPosition.clone();
    score[side] += 1;
    ui.set('score', score);
    tween.value(2, 1, 0.6, (s) => ui.set('pop', s), {ease: 'back-out'});
    camera.shake(0.35, 0.5);
    for (let i = 0; i < 30; ++i) {
      const n = this.paper.take([at.x, at.y + 0.5, at.z]);
      if (!n) break;
      n.velocity = [(Math.random() - 0.5) * 6, 4 + Math.random() * 4, (Math.random() - 0.5) * 6];
    }
    await wait(2);
    this.paper.giveAll();
    if (score[side] < ui.get('limit')) return this.kickOff();
    const wins = save.get('wins', [0, 0]);
    wins[side] += 1;
    save.set('wins', wins);
    ui.set('wins', wins);
    ui.set('winner', side + 1);
  }

  ball!: GameNode;
  spot!: Vec3;
  players!: GameNode[];
  paper!: Pool;
  playing = false;
}
`,
};

export const SOCCER_SCREEN: Record<string, string> = {
  'index.html': `<!doctype html>
<html lang="ko">
<head>
  <meta charset="utf-8">
  <link rel="stylesheet" href="style.css">
</head>
<body>
  <p id="score"><b id="a">0</b> : <b id="b">0</b></p>
  <p id="hint">1번 WASD · 2번 화살표 · 패드도 됩니다 · M 설정</p>
  <section id="menu" hidden>
    <h1>설정</h1>
    <button data-key="kick"></button>
    <button data-key="p2-kick"></button>
    <label>이기는 골 수 <select id="limit"><option>1</option><option>3</option><option>5</option></select></label>
    <button id="close">계속하기</button>
  </section>
  <section id="end" hidden>
    <h1 id="winner"></h1>
    <p id="wins"></p>
    <button id="again">다시 하기</button>
  </section>
  <script type="module" src="app.js"></script>
</body>
</html>
`,
  'style.css': `body { margin: 0; font: 600 18px/1.4 system-ui, sans-serif; color: #fff; text-shadow: 0 1px 3px #0009; text-align: center; }
#score { margin: 12px 0 0; font-size: 40px; font-variant-numeric: tabular-nums; }
#hint { position: fixed; left: 0; right: 0; bottom: 14px; margin: 0; font-size: 14px; font-weight: 500; }
section { position: fixed; inset: 0; display: grid; gap: 12px; place-content: center; background: #0009; }
section[hidden] { display: none; }
h1 { margin: 0; font-size: 32px; }
#wins { margin: 0; }
button, select { padding: 10px 22px; border: 0; border-radius: 8px; font: inherit; color: #14202e; background: #ffd45e; cursor: pointer; }
`,
  'app.ts': `const el = (id: string) => document.getElementById(id)!;
const now: Record<string, any> = {};
const NAMES: Record<string, string> = {'kick': '1번 차기', 'p2-kick': '2번 차기'};
const tell = (name: string, data?: unknown) => void prism.call('script.event', {name, data});
const keys = [...document.querySelectorAll<HTMLButtonElement>('button[data-key]')];
prism.on('state', (values) => {
  Object.assign(now, values);
  el('a').textContent = String(now.score?.[0] ?? 0);
  el('b').textContent = String(now.score?.[1] ?? 0);
  el('score').style.transform = 'scale(' + (now.pop ?? 1) + ')';
  if (now.note) el('hint').textContent = now.note;
  el('menu').hidden = !now.pause;
  for (const b of keys) b.textContent = NAMES[b.dataset.key!] + ': ' + (now.waiting === b.dataset.key ? '바꿀 키를 누르세요' : now.keys?.[b.dataset.key!] ?? '');
  (el('limit') as HTMLSelectElement).value = String(now.limit ?? 3);
  el('end').hidden = !now.winner;
  el('winner').textContent = (now.winner ?? '') + '번이 이겼습니다';
  el('wins').textContent = '지금까지 1번 ' + (now.wins?.[0] ?? 0) + '승, 2번 ' + (now.wins?.[1] ?? 0) + '승';
});
for (const b of keys) b.onclick = () => tell('rebind', b.dataset.key);
el('limit').onchange = () => tell('limit', Number((el('limit') as HTMLSelectElement).value));
el('close').onclick = () => tell('close');
el('again').onclick = () => tell('again');
`,
};

/** 벽으로 둘러싼 경기장과 골대 둘 */
export function buildField(node: AddNode, halfX: number, halfZ: number): void {
  const wall: V3 = [0.75, 0.8, 0.85], long = halfZ - GOAL;
  node('Field', 'box', [0, H - 0.5, 0], [halfX * 2 + 6, 1, halfZ * 2 + 2], [0.2, 0.48, 0.22], SOLID);
  for (const s of [-1, 1]) {
    node('Wall', 'box', [0, H + 0.75, s * (halfZ + 0.25)], [halfX * 2 + 6, 1.5, 0.5], wall, SOLID);
    node('Net', 'box', [s * (halfX + 2.5), H + 0.75, 0], [0.5, 1.5, GOAL * 2 + 1], [0.95, 0.95, 0.95], SOLID);
    for (const t of [-1, 1]) node('End', 'box', [s * (halfX + 1.3), H + 0.75, t * (GOAL + long / 2)], [2.6, 1.5, long], wall, SOLID);
    node('Line', 'box', [s * halfX, H + 0.011, 0], [0.12, 0.02, GOAL * 2], [1, 1, 1]);
  }
}

/** 만든 씬 이름. 실패하면 던진다 */
export function buildSoccer(engine: Engine): string {
  return addExample(engine, {
    name: '2인 미니 축구', scripts: SOCCER_SCRIPTS, screen: 'soccer-hud', files: SOCCER_SCREEN,
    input: {
      forward: ['KeyW', 'PadAxis1-', 'Pad12'], back: ['KeyS', 'PadAxis1+', 'Pad13'], left: ['KeyA', 'PadAxis0-', 'Pad14'], right: ['KeyD', 'PadAxis0+', 'Pad15'],
      kick: ['Space', 'Pad0'], menu: ['KeyM', 'Pad9'],
      'p2-forward': ['ArrowUp'], 'p2-back': ['ArrowDown'], 'p2-left': ['ArrowLeft'], 'p2-right': ['ArrowRight'], 'p2-kick': ['Enter'],
    },
    build(node) {
      buildField(node, HALF_X, HALF_Z);
      node('Ball', 'sphere', [0, H + 0.4, 0], [0.7, 0.7, 0.7], [1, 1, 1],
        {tag: {tags: ['ball']}, body: {type: 'dynamic', mass: 0.6, bounce: 0.6}, collider: {shape: 'sphere'}});
      node('Paper', 'box', [0, H - 3, 0], [0.18, 0.02, 0.12], [1, 0.8, 0.2], {state: {hidden: true}, body: {type: 'dynamic', mass: 0.05}, collider: {}});
      node('Match', 'empty', [0, H, 0], [1, 1, 1], null, {script: {file: 'match.ts', values: {halfX: HALF_X, halfZ: HALF_Z, goal: GOAL}}});
      const player = (i: number, x: number, color: V3) =>
        node(`Player ${i}`, 'cylinder', [x, H + 0.85, 0], [0.8, 1.7, 0.8], color, {tag: {tags: ['player']}, script: {file: 'kicker.ts', values: {player: i}}});
      player(2, 5, [0.25, 0.45, 0.95]);
      return player(1, -5, [0.92, 0.3, 0.25]);
    },
  });
}
