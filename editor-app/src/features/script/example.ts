// 예제 게임 "하늘섬 별 모으기": 명령만으로 새 씬에 섬·플레이어·별·끝나는 자리, 스크립트 셋, 점수 화면을 만든다.
// 도시 위 하늘에 두어 건물과 겹치지 않는다. 되돌리기 한 번이면 노드가 모두 빠진다.
import type {Engine} from '@prism/editor';

const H = 120;  // 섬 높이 (m)

export const EXAMPLE_SCRIPTS: Record<string, string> = {
  'player.ts': `// 플레이어: WASD로 걷고 Shift로 뛰고 Space로 점프한다. 마우스로 둘러본다. 떨어지면 처음 자리로 돌아온다.
export const values = {speed: 4, run: 7, jump: 6, cameraDistance: 6, fall: 12};

export default class extends Script {
  start() {
    this.body = this.node.character({height: 1.75, radius: 0.35});
    this.home = this.body.feet.clone();
    input.mouse.lock();
  }

  update(dt: number) {
    const v = this.values;
    const heading = this.body.walk({speed: v.speed, run: v.run, jump: v.jump});
    if (heading !== null) this.node.rotation = [0, heading, 0];
    if (this.body.feet.y < this.home.y - v.fall) {
      this.body.teleport(this.home);
      ui.set('falls', (ui.get('falls') ?? 0) + 1);
    }
    camera.thirdPerson(this.body, {distance: v.cameraDistance, height: 1.5});
  }

  body!: Character;
  home!: Vec3;
}
`,
  'star.ts': `// 별: 돌다가 플레이어가 닿으면 사라지고 점수가 오른다.
export const values = {spin: 120};

export default class extends Script {
  update(dt: number) {
    this.node.rotation.y += this.values.spin * dt;
  }

  onContact(other: GameNode | null) {
    if (other?.name !== 'Player') return;
    ui.set('score', (ui.get('score') ?? 0) + 1);
    this.node.destroy();
  }
}
`,
  'game.ts': `// 게임 규칙: 별을 모두 모으면 끝나는 자리가 나타나고, 거기 닿으면 끝난다. R이나 화면 단추로 다시 한다.
export default class extends Script {
  start() {
    this.total = scene.findAll('Star').length;
    this.goal = scene.find('Goal')!;
    this.goal.visible = false;
    ui.set('score', 0);
    ui.set('total', this.total);
    ui.set('done', false);
    ui.on('restart', () => game.restart());
  }

  update() {
    if (input.pressed('restart')) return game.restart();
    if (this.done) return;
    ui.set('time', Math.floor(game.time));
    if (ui.get('score') < this.total) return;
    this.goal.visible = true;
    const player = scene.find('Player');
    if (player && player.worldPosition.distance(this.goal.worldPosition) < 1.8) {
      this.done = true;
      ui.set('done', true);
      input.mouse.unlock();
    }
  }

  total = 0;
  done = false;
  goal!: GameNode;
}
`,
};

export const EXAMPLE_SCREEN: Record<string, string> = {
  'index.html': `<!doctype html>
<html lang="ko">
<head>
  <meta charset="utf-8">
  <link rel="stylesheet" href="style.css">
</head>
<body>
  <main id="hud">
    <p class="stars"><b id="score">0</b> / <span id="total">0</span></p>
    <p id="time">0초</p>
    <p id="hint">WASD 걷기 · Shift 뛰기 · Space 점프</p>
  </main>
  <section id="end" hidden>
    <h1>다 모았습니다</h1>
    <p id="result"></p>
    <button id="again">다시 하기</button>
  </section>
  <script type="module" src="app.js"></script>
</body>
</html>
`,
  'style.css': `body { margin: 0; font: 600 18px/1.4 system-ui, sans-serif; color: #fff; text-shadow: 0 1px 3px #0009; }
#hud { position: fixed; left: 20px; top: 16px; }
#hud p { margin: 0 0 4px; }
.stars { font-size: 28px; }
#hint { font-size: 14px; font-weight: 500; }
#end { position: fixed; inset: 0; display: grid; place-content: center; justify-items: center; background: #0008; }
#end[hidden] { display: none; }
#end h1 { margin: 0; font-size: 36px; }
#end button { padding: 10px 22px; border: 0; border-radius: 8px; font: inherit; color: #14202e; background: #ffd45e; cursor: pointer; }
`,
  'app.ts': `const el = (id: string) => document.getElementById(id)!;
const now: Record<string, unknown> = {};
prism.on('state', (values) => {
  Object.assign(now, values);
  el('score').textContent = String(now.score ?? 0);
  el('total').textContent = String(now.total ?? 0);
  el('time').textContent = \`\${now.time ?? 0}초\`;
  el('hint').textContent = now.total && now.score === now.total ? '빛나는 기둥으로 가세요' : 'WASD 걷기 · Shift 뛰기 · Space 점프';
  el('end').hidden = !now.done;
  el('result').textContent = \`\${now.time ?? 0}초, 떨어진 횟수 \${now.falls ?? 0}\`;
});
el('again').onclick = () => void prism.call('script.event', {name: 'restart'});
`,
};

export type V3 = [number, number, number];
/** 섬: 윗면 가운데, 크기 */
const ISLANDS: [V3, V3][] = [[[0, H, 0], [12, 1, 12]], [[0, H, -13], [3, 1, 14]], [[0, H, -26], [12, 1, 12]], [[0, H, -39], [8, 1, 8]]];
const STARS: V3[] = [[0, H, -4], [-4, H, 2], [0, H, -13], [4, H, -25], [-4, H, -27], [0, H, -30]];

export type AddNode = (name: string, shape: string, position: V3, scale: V3, color: V3 | null, components?: Record<string, unknown>, parent?: number) => number;
export const SOLID = {body: {type: 'static'}, collider: {}};

interface Example {
  name: string;
  scripts: Record<string, string>;
  /** 입력 표에 더할 동작 */
  input: Record<string, string[]>;
  screen: string;
  files: Record<string, string>;
  /** 노드를 만들고 고를 것을 돌려준다 */
  build(node: AddNode): number;
}

/** 예제 게임을 새 씬에 만든다. 실패하면 던진다. 만든 씬 이름 */
export function addExample(engine: Engine, x: Example): string {
  const has = (engine.call('scene.list') as {scenes: {name: string}[]}).scenes.map((s) => s.name);
  let scene = x.name;
  for (let i = 2; has.includes(scene); ++i) scene = `${x.name} ${i}`;
  engine.call('scene.new', {name: scene});
  engine.call('edit.group.begin', {label: '예제 게임 만들기'});
  try {
    for (const [path, text] of Object.entries(x.scripts)) engine.call('script.file.set', {path, text});
    engine.call('input.set', {actions: x.input});
    const screens = (engine.call('ui.screen.list') as {screens: {name: string}[]}).screens;
    if (!screens.some((s) => s.name === x.screen)) engine.call('ui.screen.add', {name: x.screen, template: false});
    for (const [path, text] of Object.entries(x.files)) engine.call('ui.file.set', {name: x.screen, path, text});
    const first = x.build((name, shape, position, scale, color, components = {}, parent = 0) =>
      (engine.call('scene.create', {name, shape, select: false, ...(parent ? {parent} : {}),
        components: {transform: {position, scale}, ...(color ? {mesh: {color}} : {}), ...components}}) as {id: number}).id);
    engine.call('selection.set', {ids: [first]});
  } finally {
    engine.call('edit.group.end');
  }
  engine.tryCall('view.frame');
  return scene;
}

export function buildExample(engine: Engine): string {
  return addExample(engine, {
    name: '하늘섬 별 모으기', scripts: EXAMPLE_SCRIPTS, input: {restart: ['KeyR', 'Pad9']}, screen: 'star-hud', files: EXAMPLE_SCREEN,
    build(node) {
      for (const [[x, y, z], size] of ISLANDS) node('Island', 'box', [x, y - size[1] / 2, z], size, [0.36, 0.6, 0.34], SOLID);
      for (const [x, y, z] of STARS)
        node('Star', 'cone', [x, y + 0.9, z], [0.7, 0.9, 0.7], [1, 0.78, 0.2], {body: {type: 'static'}, collider: {trigger: true}, script: {file: 'star.ts'}});
      node('Goal', 'cylinder', [0, H + 1.5, -40], [1.2, 3, 1.2], [0.4, 0.85, 1]);
      node('Game', 'empty', [0, H, 0], [1, 1, 1], null, {script: {file: 'game.ts'}});
      return node('Player', 'cylinder', [0, H + 0.875, 4], [0.7, 1.75, 0.7], [0.9, 0.35, 0.3], {script: {file: 'player.ts'}});
    },
  });
}
