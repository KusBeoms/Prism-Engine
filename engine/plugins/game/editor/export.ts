import {caller, controlRows, fmtBytes, h, subscribe, type EditorApp, type PanelView} from '@prism/editor';

export interface GameSettings {
  name: string; id: string; version: string; scene: string;
  width: number; height: number; fullscreen: boolean; icon: string;
}
interface Request {id: number; state: string; targets: string[]; message: string}

export const TARGET_NAMES: [string, string][] = [
  ['mac-arm64', '맥 (애플 실리콘)'], ['mac-x64', '맥 (인텔)'], ['win-x64', '윈도우 (x64)'], ['linux-x64', '리눅스 (x64)'], ['web', '브라우저'],
];

/** 이 컴퓨터의 운영체제에 맞는 대상을 먼저 고른다 */
export function defaultTargets(available: string[], agent: string): string[] {
  const os = /Mac/.test(agent) ? 'mac' : /Windows/.test(agent) ? 'win' : 'linux';
  const own = available.filter((t) => t.startsWith(os));
  return own.length ? own.slice(0, 1) : available.slice(0, 1);
}

/** 창이 열려 있을 때 AI의 부탁을 넘길 자리 */
let onRequest: ((r: Request) => void) | null = null;
let asked: Request | null = null;

/** game.export로 온 부탁을 기다린다. 창을 열기만 하고, 폴더를 고르고 시작하는 것은 사람이다 */
export function watchRequests(app: EditorApp): void {
  const call = caller(app);
  let seen = call<Request>('game.export.status')?.id ?? 0;
  setInterval(() => {
    const r = app.engine()?.tryCall('game.export.status');
    if (!r?.ok) return;
    const now = r.result as Request;
    if (now.id === seen || now.state !== 'asked') return;
    seen = now.id;
    if (!app.exporter) {
      call('game.export.report', {state: 'failed', message: '브라우저 판 에디터에서는 내보낼 수 없음. 설치한 에디터(Electron)에서 해야 함'});
      return;
    }
    asked = now;
    app.showPanel('game-export');
    app.notify('info', 'AI가 앱으로 내보내기를 부탁했습니다. 창에서 확인하고 시작하세요');
    onRequest?.(now);
  }, 1000);
}

export function exportPanel(app: EditorApp): PanelView {
  const call = caller(app);
  const api = app.exporter;
  const read = (key: keyof GameSettings) => (s: GameSettings) => s[key];
  const row = (key: keyof GameSettings) => ({command: 'game.settings.set', key, read: read(key)});
  const main = controlRows<GameSettings>(app, [row('name'), row('version')]);
  const rest = controlRows<GameSettings>(app, [row('width'), row('height'), row('fullscreen'), row('id')].map((r) => ({...r, settle: true})));

  // 첫 씬: 프로젝트의 씬 이름에서 고른다
  const scene = h('select', {className: 'pr-input'});
  scene.setAttribute('aria-label', '첫 씬');
  scene.addEventListener('change', () => app.run('game.settings.set', {scene: scene.value}));
  // 아이콘: 고른 PNG를 엔진 파일 자리에 두고 그 경로를 적는다. 저장하면 프로젝트 안에 담긴다
  const iconName = h('span', {class: 'pr-help'});
  const pick = h('input', {type: 'file', accept: 'image/png', hidden: true});
  const clear = h('button', {}, '빼기');
  const line = (label: string, ...cell: Node[]) => h('div', {class: 'pr-field-row'}, h('span', {class: 'pr-label'}, label), h('div', {class: 'pr-cell'}, ...cell));
  const iconButton = h('button', {}, 'PNG 고르기…');
  iconButton.addEventListener('click', () => pick.click());
  clear.addEventListener('click', () => app.run('game.settings.set', {icon: ''}));
  pick.addEventListener('change', async () => {
    const file = pick.files?.[0], engine = app.engine();
    pick.value = '';
    if (!file || !engine) return;
    const dir = `${engine.fsRoot}/import/icon-${Date.now()}`;
    engine.fs.mkdirTree(dir);
    engine.fs.writeFile(`${dir}/icon.png`, new Uint8Array(await file.arrayBuffer()));
    app.run('game.settings.set', {icon: `${dir}/icon.png`});
  });

  const boxes = new Map<string, HTMLInputElement>();
  const list = h('div', {class: 'pr-export-targets'});
  const go = h('button', {class: 'primary', disabled: true}, '폴더 고르고 내보내기…');
  const stop = h('button', {hidden: true}, '그만두기');
  const text = h('div', {class: 'pr-export-status'});
  text.setAttribute('role', 'status');
  const result = h('div', {class: 'pr-export-result'});
  let busy = false;
  const sync = () => {go.disabled = busy || !api || ![...boxes.values()].some((b) => b.checked);};
  const choose = (targets: string[]) => {
    for (const [t, b] of boxes) b.checked = !b.disabled && targets.includes(t);
    sync();
  };
  const report = (state: string, message = '') => call('game.export.report', {state, message: message.slice(0, 3900)});

  if (!api) text.textContent = '브라우저 판 에디터에서는 내보낼 수 없습니다. 설치한 에디터에서 이 프로젝트를 열어 주세요. 여기서 정한 게임 설정은 프로젝트에 저장됩니다.';
  else void api.targets().then((all) => {
    for (const {target, problem} of all) {
      const box = h('input', {type: 'checkbox', disabled: !!problem});
      box.addEventListener('change', sync);
      boxes.set(target, box);
      const label = h('label', {title: problem ?? ''}, box, ` ${TARGET_NAMES.find(([t]) => t === target)?.[1] ?? target}`);
      list.append(label);
      if (problem) label.append(h('span', {class: 'pr-help'}, ` ${problem}`));
    }
    choose(asked?.targets.length ? asked.targets : defaultTargets(all.filter((t) => !t.problem).map((t) => t.target), navigator.userAgent));
  });
  onRequest = (r) => {if (r.targets.length) choose(r.targets);};

  const lines = (items: string[]) => h('ul', {}, ...items.map((t) => h('li', {}, t)));
  async function start(): Promise<void> {
    if (!api || busy) return;
    busy = true;
    sync();
    result.replaceChildren();
    try {
      text.textContent = '프로젝트를 저장하는 중…';
      const project = await app.saveProject();
      if (!project) return void (text.textContent = '저장하지 않아 내보내지 않았습니다');
      const c = await api.check(project);
      if (c.problems.length) throw new Error(c.problems.join('\n'));
      if (c.missing.length) result.append(h('b', {}, '프로젝트에 없는 에셋 (내보낸 게임에서도 빠집니다)'), lines(c.missing));
      const dir = await api.pickDir();
      if (!dir) {
        text.textContent = '폴더를 고르지 않아 내보내지 않았습니다';
        report('cancelled');
        return;
      }
      stop.hidden = false;
      report('running');
      const r = await api.start(project, dir, [...boxes].filter(([, b]) => b.checked).map(([t]) => t), (s) => {text.textContent = `${s}…`;});
      if (!r) {
        text.textContent = '그만두었습니다';
        report('cancelled');
        return;
      }
      text.textContent = '내보냈습니다';
      result.replaceChildren(...r.files.map((f) => {
        const show = h('button', {}, '폴더에서 보기');
        show.addEventListener('click', () => api.reveal(f.path));
        return h('div', {class: 'pr-export-file'}, h('span', {}, `${f.path.split(/[\\/]/).pop()} (${fmtBytes(f.size)})`), show);
      }), lines(r.notes));
      result.scrollIntoView?.({block: 'nearest'});
      report('done', [...r.files.map((f) => `${f.path.split(/[\\/]/).pop()} ${fmtBytes(f.size)}`), ...r.notes].join('\n'));
    } catch (e) {
      // Electron이 붙이는 앞말("Error invoking remote method …: Error: ")은 뺀다
      const why = (e as Error).message.replace(/^Error invoking remote method '[^']*': (Error: )?/, '');
      text.textContent = `내보내지 못했습니다: ${why}`;
      report('failed', why);
    } finally {
      busy = false;
      stop.hidden = true;
      sync();
    }
  }
  go.addEventListener('click', () => void start());
  stop.addEventListener('click', () => api?.cancel());

  const refresh = () => {
    const s = call<GameSettings>('game.settings.get');
    if (!s) return;
    main.update(s);
    rest.update(s);
    const names = (call<{scenes: {name: string}[]}>('file.status')?.scenes ?? []).map((x) => x.name);
    if (s.scene && !names.includes(s.scene)) names.push(s.scene);
    scene.replaceChildren(h('option', {value: ''}, '저장할 때 보던 씬'), ...names.map((n) => h('option', {value: n}, n)));
    scene.value = s.scene;
    iconName.textContent = s.icon ? s.icon.split('/').pop()! : 'Prism 아이콘';
    clear.hidden = !s.icon;
  };
  refresh();
  const off = subscribe(app, ['history', 'document', 'engine'], refresh);
  return {
    element: h('div', {class: 'pr-export'}, main.el, line('첫 씬', scene), line('아이콘', iconName, iconButton, clear, pick), rest.el,
      h('div', {class: 'pr-help'}, '앱 id는 저장 자료가 남는 자리의 이름입니다. 게임을 낸 뒤에는 바꾸지 마세요.'),
      list, h('div', {class: 'pr-fx-actions'}, go, stop), text, result),
    dispose() {
      off();
      main.dispose();
      rest.dispose();
      onRequest = null;
    },
  };
}
