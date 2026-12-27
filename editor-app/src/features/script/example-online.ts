// 예제 게임 "온라인 공놀이": 방을 만들고 들어가 여럿이 공을 찬다. 혼자 시작해도 같은 스크립트로 돈다.
// 방장의 컴퓨터가 공과 점수를 정하고, 내 캐릭터는 net.control로 바로 움직인다.
import type {Engine} from '@prism/editor';
import {addExample, type V3} from './example.js';
import {buildField, GOAL, H} from './example-soccer.js';

const HALF_X = 12, HALF_Z = 7;

export const ONLINE_SCRIPTS: Record<string, string> = {
  'online-game.ts': `// 규칙: 들어온 사람마다 선수를 하나씩 만들고, 공이 골대를 지나면 점수를 올린다. 정하는 것은 방장만 한다.
export const values = {halfX: 12, goal: 2.5};

export default class extends Script {
  start() {
    this.ball = scene.find('Ball')!;
    this.spot = this.ball.worldPosition.clone();
    this.board = net.sync(this.ball, {score: [0, 0]});
    this.body = scene.find('Runner')!;
    this.runners = new Map();
    net.onJoin((player) => { if (net.isHost) this.add(player); });
    net.onLeave((player) => {
      this.runners.get(player)?.node.destroy();
      this.runners.delete(player);
    });
    net.onEnd((why) => ui.set('note', '방이 끝남: ' + why));
    ui.set('note', '');
    ui.on('host', () => this.enter(async () => { await net.host({players: 8}); }));
    ui.on('join', (code: string) => this.enter(() => net.join(code)));
    ui.on('leave', () => net.leave());
    this.add(0);  // 혼자 할 때와 방장의 선수
  }

  async enter(go: () => Promise<void>) {
    ui.set('note', '연결하는 중…');
    try {
      await go();
      ui.set('note', '');
    } catch (e) {
      ui.set('note', (e as Error).message);
    }
  }

  add(player: number) {
    const side = player % 2 ? 1 : -1;
    this.runners.set(player, net.spawn(this.body, {at: [side * 4, this.spot.y + 0.5, (player >> 1) * 2 - 3], player}));
  }

  update() {
    ui.set('room', net.online ? net.room : '');
    ui.set('people', net.players.length);
    ui.set('score', this.board.values.score);
    if (!net.isHost) return;
    const p = this.ball.worldPosition;
    if (Math.abs(p.x) > this.values.halfX + 0.3 && Math.abs(p.z) < this.values.goal) {
      this.board.values.score[p.x > 0 ? 0 : 1] += 1;
      net.send('goal');
      this.cheer();
    } else if (p.y > this.spot.y - 5) return;
    this.ball.worldPosition = this.spot;
    this.ball.velocity = [0, 0, 0];
    this.ball.angularVelocity = [0, 0, 0];
  }

  cheer() { camera.shake(0.3, 0.4); }

  ball!: GameNode;
  spot!: Vec3;
  body!: GameNode;
  board!: NetNode<{score: number[]}>;
  runners!: Map<number, NetNode>;
}
`,
  'runner.ts': `// 선수: 입력(input)과 한 걸음(step)을 나눠 적는다. 주인의 컴퓨터는 바로 밟고, 방장은 받은 입력으로 같은 걸음을 밟는다.
// step은 입력과 state만 보고 움직여야 두 컴퓨터의 결과가 같다.
export const values = {speed: 6, jump: 5, kick: 6};

export default class extends Script {
  start() {
    const me = net.of(this.node);
    if (!me) return;  // 본보기
    this.body = this.node.character({height: 1.7, radius: 0.4});
    this.ball = scene.find('Ball')!;
    net.control(this.node, {
      state: {wait: 0},
      input: () => ({
        x: input.value('right') - input.value('left'), z: input.value('back') - input.value('forward'),
        jump: input.down('jump'), kick: input.down('kick'),
      }),
      step: (i, dt, state) => this.move(i, dt, state),
    });
    if (me.mine) camera.follow([this.node, this.ball], {offset: [0, 10, 10], smooth: 0.2, wall: false});
  }

  move(i: {x: number; z: number; jump: boolean; kick: boolean}, dt: number, state: {wait: number}) {
    const l = Math.max(1, Math.hypot(i.x, i.z)), x = i.x / l, z = i.z / l, v = this.values;
    this.body.move(x * v.speed, z * v.speed);
    if (i.jump && this.body.grounded) this.body.jump(v.jump);
    if (Math.hypot(x, z) > 0.1) this.node.rotation = [0, Math.atan2(-x, -z) * 180 / Math.PI, 0];
    state.wait = Math.max(0, state.wait - dt);
    if (!i.kick || state.wait > 0) return;
    state.wait = 0.4;
    if (net.isHost) this.shoot();  // 공은 방장의 것
  }

  shoot() {
    const to = this.ball.worldPosition.sub(this.body.feet);
    if (Math.hypot(to.x, to.z) < 1.8) this.ball.impulse(this.node.forward.scale(this.values.kick * 0.6).add(new Vec3(0, 1.2, 0)));
  }

  body!: Character;
  ball!: GameNode;
}
`,
};

export const ONLINE_SCREEN: Record<string, string> = {
  'index.html': `<!doctype html>
<html lang="ko">
<head>
  <meta charset="utf-8">
  <link rel="stylesheet" href="style.css">
</head>
<body>
  <p id="score"><b id="a">0</b> : <b id="b">0</b></p>
  <div id="lobby" hidden>
    <button id="host">방 만들기</button>
    <input id="code" maxlength="6" placeholder="방 번호" aria-label="방 번호" autocomplete="off">
    <button id="join">들어가기</button>
  </div>
  <p id="in" hidden>방 번호 <b id="room"></b> · <span id="people"></span>명 <button id="leave">나가기</button></p>
  <p id="note"></p>
  <p id="hint">WASD 걷기 · Space 점프 · J나 마우스 왼쪽 차기</p>
  <script type="module" src="app.js"></script>
</body>
</html>
`,
  'style.css': `body { margin: 0; font: 600 18px/1.4 system-ui, sans-serif; color: #fff; text-shadow: 0 1px 3px #0009; text-align: center; }
p { margin: 0 0 8px; }
#score { margin: 12px 0 4px; font-size: 40px; font-variant-numeric: tabular-nums; }
#lobby, #in { display: flex; gap: 8px; justify-content: center; align-items: center; }
#lobby[hidden], #in[hidden] { display: none; }
#room { font-size: 24px; letter-spacing: 3px; user-select: text; }
#hint { position: fixed; left: 0; right: 0; bottom: 14px; font-size: 14px; font-weight: 500; }
button, input { padding: 10px 18px; border: 0; border-radius: 8px; font: inherit; color: #14202e; background: #ffd45e; }
button { cursor: pointer; }
input { width: 6em; text-transform: uppercase; background: #fff; }
`,
  'app.ts': `const el = (id: string) => document.getElementById(id)!;
const now: Record<string, any> = {};
const tell = (name: string, data?: unknown) => void prism.call('script.event', {name, data});
prism.on('state', (values) => {
  Object.assign(now, values);
  el('a').textContent = String(now.score?.[0] ?? 0);
  el('b').textContent = String(now.score?.[1] ?? 0);
  el('lobby').hidden = !!now.room || !now.people;  // 스크립트가 켜지기 전에 누르면 사라지므로 그때까지 감춘다
  el('in').hidden = !now.room;
  el('room').textContent = now.room ?? '';
  el('people').textContent = String(now.people ?? 1);
  el('note').textContent = now.note ?? '';
});
el('host').onclick = () => tell('host');
el('leave').onclick = () => tell('leave');
const code = el('code') as HTMLInputElement;
const join = () => {
  tell('join', code.value);
  code.blur();
};
el('join').onclick = join;
code.onkeydown = (e) => { if (e.key === 'Enter') join(); };
`,
};

/** 만든 씬 이름. 실패하면 던진다 */
export function buildOnline(engine: Engine): string {
  return addExample(engine, {
    name: '온라인 공놀이', scripts: ONLINE_SCRIPTS, screen: 'online-hud', files: ONLINE_SCREEN,
    input: {kick: ['KeyJ', 'Mouse0', 'Pad2']},
    build(node) {
      buildField(node, HALF_X, HALF_Z);
      node('Ball', 'sphere', [0, H + 0.4, 0], [0.7, 0.7, 0.7], [1, 1, 1], {body: {type: 'dynamic', mass: 0.6, bounce: 0.6}, collider: {shape: 'sphere'}});
      const color: V3 = [0.95, 0.55, 0.2];
      node('Runner', 'cylinder', [0, H - 6, 0], [0.8, 1.7, 0.8], color, {state: {hidden: true}, script: {file: 'runner.ts'}});
      return node('Online game', 'empty', [0, H, 0], [1, 1, 1], null, {script: {file: 'online-game.ts', values: {halfX: HALF_X, goal: GOAL}}});
    },
  });
}
