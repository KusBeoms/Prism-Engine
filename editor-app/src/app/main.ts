// 에디터 화면 시작: Platform을 고르고, 도킹 창을 펴고, 3D 뷰 캔버스에 WASM 엔진을 띄운 뒤
// 프레임마다 한 번 엔진의 변경 묶음을 받아 토픽으로 나눠 보낸다.
import 'dockview-core/dist/styles/dockview.css';
import './theme/tokens.css';
import './theme/app.css';
import features from 'virtual:features';
import {h} from '../api/dom.js';
import type {EditorApp, MenuEntry, PanelSpec} from '../api/feature.js';
import {createDock, dockRight} from './dock.js';
import {Documents} from './documents.js';
import {loadWasmEngine, type Engine} from './engine.js';
import {detectPlatform, type MenuAction} from './platform.js';
import {engineLabel, keyString, menuBar, nativeMenuBar, shortcutFor, statusBar, titleBar, toolbar, workspaceTabs, type Menu, type MenuItem} from './shell.js';
import {holdPointerWhileLooking} from './view-pointer.js';
import {connectMcp, type McpStatus} from './mcp.js';
import {GamePlay} from './play.js';
import {openPalette} from './palette.js';
import {autoPanels, collect, menuItems} from './registry.js';
import {loadNativeEngine} from './native-engine.js';
import {changedTopics, Topics, type ChangeStamp, type EditorTopics} from './topics.js';

async function boot() {
  const platform = detectPlatform();
  const topics = new Topics<EditorTopics>();
  if (platform.reportError) {
    window.addEventListener('error', (e) => platform.reportError!(e.message));
    window.addEventListener('unhandledrejection', (e) => platform.reportError!(String(e.reason)));
  }
  let engine: Engine | null = null;
  let docs: Documents | null = null;
  const reg = collect(features);

  const canvas = h('canvas', {id: 'canvas', tabIndex: 0});
  holdPointerWhileLooking(canvas, () => !game?.running);
  const viewMessage = h('div', {class: 'pr-view-message', textContent: '엔진을 읽는 중…'});
  const gameLayer = h('div', {class: 'pr-game-layer'});
  const status = statusBar();
  const notify = (level: 'info' | 'warn' | 'error', message: string) => status.set({scene: '', dirty: false, log: {level, message}});

  const run = async (action: MenuAction) => {
    if (action === 'layout.reset') return dock.resetLayout();
    if (action === 'engine.native' || action === 'engine.wasm') {
      const kind = action === 'engine.native' ? 'native' : 'wasm';
      if (!platform.switchEngine || engine?.kind === kind) return;
      try {
        notify('info', '엔진을 바꾸는 중…');
        await platform.switchEngine(kind, docs?.carry() ?? null);
      } catch (e) {
        notify('error', (e as Error).message);
      }
      return;
    }
    if (!engine || !docs) return;
    if (action === 'ui.palette') return openPalette(engine, notify);
    try {
      if (action === 'file.new') docs.newScene();
      else if (action === 'file.open') await docs.open();
      else if (action === 'file.save') await docs.save();
      else if (action === 'file.saveAs') await docs.saveAs();
      else if (action === 'file.saveScene') await docs.saveAs(true);
      else if (action === 'file.import') await docs.importModel();
      else if (action === 'file.export') await docs.exportModel();
      else if (action === 'edit.undo') engine.call('edit.undo');
      else if (action === 'edit.redo') engine.call('edit.redo');
    } catch (e) {
      notify('error', (e as Error).message);
    }
  };
  const act = (a: MenuAction) => () => void run(a);
  const ready = () => !!engine;
  const cmd = (name: string, args: unknown = {}) => () => {
    const r = engine?.tryCall(name, args);
    if (r && !r.ok) notify('warn', r.error);
  };
  const hasSelection = () => {
    const r = engine?.tryCall('selection.get');
    return !!r?.ok && ((r.result as {ids?: number[]}).ids?.length ?? 0) > 0;
  };
  /** 지울 것: 노드 또는 통째로 고른 도시 */
  const canDelete = () => {
    const r = engine?.tryCall('selection.get');
    return hasSelection() || (!!r?.ok && !!(r.result as {city?: boolean}).city);
  };
  const panels: PanelSpec[] = [];  // 이 판에 있는 창. 엔진이 뜬 뒤 플러그인의 저절로 만든 창이 더해진다
  const editor: EditorApp = {
    engine: () => engine, topics, notify,
    run: (command, args = {}) => cmd(command, args)(),
    showPanel(id) {
      const open = dock.api.getPanel(id);
      const spec = panels.find((p) => p.id === id);
      if (open) open.api.setActive();
      else if (spec?.dock === 'right') dockRight(dock.api, spec);
      else if (spec) dock.api.addPanel({id, component: id, title: spec.title, floating: {width: 420, height: 360}});
    },
    showWorkspace(id, panel) {
      dock.switchWorkspace(id);
      if (panel) editor.showPanel(panel);
    },
    syncFiles: () => docs?.syncSaved() ?? Promise.resolve(null),
    saveProject: () => docs?.saveProject() ?? Promise.resolve(null),
    exporter: platform.exporter,
    updates: platform.updates,
    terminal: platform.terminal,
    aiTools: platform.aiTools,
    mcpAdd: platform.mcpAdd,
    openLogs: platform.openLogs,
    view: {canvas, message: viewMessage, game: gameLayer},
  };
  panels.push(...reg.panels.filter((p) => p.when?.(editor) ?? true));
  // 기능이 선언한 메뉴 칸 → 메뉴 항목
  const item = (e: MenuEntry): MenuItem => ({
    label: e.label, keys: e.keys,
    action: () => e.command ? editor.run(e.command, e.args) : e.panel ? editor.showPanel(e.panel) : e.action?.(editor),
    enabled: e.needs === 'selection' ? hasSelection : e.needs === 'engine' || e.command ? ready : undefined,
  });
  const from = (menu: string, own: MenuEntry[] = []) => menuItems([...own, ...reg.menus.filter((m) => m.menu === menu && (m.when?.(editor) ?? true))], item);

  const app = document.getElementById('app')!;
  let game: GamePlay | null = null;
  const syncPlay = () => {
    const p = engine?.tryCall('play.state');
    if (p?.ok) {
      const s = p.result as {active?: boolean; paused?: boolean; mode?: string};
      game?.sync(s);
      bar.setPlay({playing: !!s.active, paused: !!s.paused});
    }
  };
  let mcpStatus: McpStatus = 'off';
  let mcp: ReturnType<typeof connectMcp> | null = null;
  const mcpReadOnly = () => {
    const r = engine?.tryCall('mcp.status');
    return r?.ok ? !!(r.result as {readonly?: boolean}).readonly : false;
  };
  const syncMcp = () => bar.setMcp({status: mcpStatus, readOnly: mcpReadOnly()});
  const bar = toolbar((name, args) => {
    if (game && (name === 'play.start' || name === 'play.stop')) {
      const g = game;
      void (async () => {
        try {
          await (name === 'play.start' ? g.start(String(args?.mode)) : g.stop());
        } catch (e) {
          notify('warn', (e as Error).message);
        }
        syncPlay();
      })();
      return;
    }
    const r = engine?.tryCall(name, args);
    if (r && !r.ok) notify('warn', r.error);
    syncPlay();
  }, () => {
    const r = engine?.tryCall('mcp.set', {readonly: !mcpReadOnly()});
    if (r && !r.ok) notify('warn', r.error);
    mcp?.refreshTools();
    syncMcp();
  }, act('ui.palette'), () => editor.showPanel(platform.aiTools ? 'ai-connect' : 'help'));
  const dockRoot = h('div', {class: 'pr-dock'});
  const workspaces = workspaceTabs(reg.workspaces, () => dock?.workspace() ?? 'edit', (id) => dock.switchWorkspace(id));
  const windowMenuItems = (): MenuItem[] => [
    ...panels.filter((p) => p.menu !== false).map((p) => ({label: p.title, action: () => editor.showPanel(p.id)})),
    ...(reg.menus.some((m) => m.menu === '창') ? [{sep: true, label: ''}, ...from('창')] : []),
    {sep: true, label: ''},
    {label: '배치 되돌리기', action: act('layout.reset')},
    ...(platform.switchEngine ? [
      {sep: true, label: ''},
      {label: engine?.kind === 'native' ? '엔진: 웹(WASM)으로 바꾸기' : '엔진: 네이티브로 바꾸기',
        action: act(engine?.kind === 'native' ? 'engine.wasm' : 'engine.native')},
    ] : []),
    ...(platform.appMenu ? [{sep: true, label: ''}, {label: '개발자 도구', action: platform.appMenu.toggleDevTools, keys: 'Ctrl+Shift+I'}] : []),
  ];
  const windowMenu: Menu = {title: '창', items: windowMenuItems()};
  const menus: Menu[] = [
    {title: '파일', items: [
      {label: '새 씬', action: act('file.new'), keys: 'Ctrl+N', enabled: ready},
      {label: '열기…', action: act('file.open'), keys: 'Ctrl+O', enabled: ready},
      {sep: true, label: ''},
      {label: '저장', action: act('file.save'), keys: 'Ctrl+S', enabled: ready},
      {label: '다른 이름으로 저장…', action: act('file.saveAs'), keys: 'Ctrl+Shift+S', enabled: ready},
      {label: '이 씬만 저장 (.pscene)…', action: act('file.saveScene'), enabled: ready},
      {label: '모델 가져오기…', action: act('file.import'), enabled: ready},
      {label: '모델 내보내기…', action: act('file.export'), enabled: ready},
    ]},
    {title: '편집', items: [
      {label: '되돌리기', action: act('edit.undo'), keys: 'Ctrl+Z', enabled: ready},
      {label: '다시 하기', action: act('edit.redo'), keys: 'Ctrl+Shift+Z', enabled: ready},
      {sep: true, label: ''},
      {label: '복제', action: cmd('scene.duplicate'), keys: 'Ctrl+D', enabled: hasSelection},
      {label: '지우기', action: cmd('scene.delete'), keys: 'Delete', enabled: canDelete},
      {label: '묶기', action: cmd('scene.group'), keys: 'Ctrl+G', enabled: hasSelection},
      {label: '모두 고르기', action: cmd('selection.all'), keys: 'Ctrl+A', enabled: ready},
      {label: '고르기 풀기', action: cmd('selection.clear'), enabled: ready},
      {sep: true, label: ''},
      {label: '명령 찾기…', action: act('ui.palette'), keys: 'Ctrl+K', enabled: ready},
    ]},
    {title: '만들기', items: from('만들기')},
    windowMenu,
    {title: '도움말', items: from('도움말', [
      {menu: '도움말', label: '명령 찾기…', order: 150, action: act('ui.palette'), keys: 'Ctrl+K', needs: 'engine'}])},
  ];
  // 기능이 넣은 새 메뉴와, 파일·편집 메뉴에 더한 칸
  for (const title of new Set(reg.menus.map((m) => m.menu))) {
    const known = menus.find((m) => m.title === title);
    if (!known) menus.splice(-1, 0, {title, items: from(title)});
    else if (title === '파일' || title === '편집') known.items.push({sep: true, label: ''}, ...from(title));
  }
  // 끝내기는 기능이 파일 메뉴에 더한 칸보다 아래, 맨 끝에
  if (platform.appMenu) menus[0].items.push({sep: true, label: ''}, {label: '끝내기', action: platform.appMenu.quit, keys: 'Alt+F4'});
  // macOS는 시스템 메뉴바, 다른 운영체제와 브라우저 판은 창 위 띠
  const syncMenu = platform.nativeMenu ? nativeMenuBar(menus, platform.nativeMenu) : null;
  for (const f of [...reg.features].reverse()) {
    try {
      const el = f.titlebar?.(editor);
      if (el) bar.right.prepend(el);
    } catch (e) {
      reg.problems.push(`기능 ${f.id}: ${(e as Error).message}`);
    }
  }
  app.append(
    titleBar(syncMenu ? null : menuBar(menus), workspaces, bar),
    dockRoot,
    status.el,
  );
  const dock = await createDock(dockRoot, [...panels], reg.workspaces, editor, platform);
  workspaces.mark();
  dock.onWorkspace(workspaces.mark);
  platform.onMenu((a) => void run(a));
  if (syncMenu) for (const t of ['engine', 'selection', 'nodes', 'history'] as const) topics.on(t, syncMenu);
  window.addEventListener('keydown', (e) => {
    const a = shortcutFor(e);
    // 3D 뷰에 포커스가 있으면 엔진의 단축키가 받는다. 명령 찾기(HTML 창)와 새 씬(엔진 키맵에 없음)만 여기서 한다
    if (e.target === canvas && a !== 'ui.palette' && (a !== 'file.new' || game?.running)) return;
    if (!a) {
      // 그 밖의 Ctrl 조합은 엔진 키맵(keymap.list)대로 명령을 부른다(3D 뷰 밖에서도 Ctrl+D 복제 등)
      // Ctrl 없는 키는 3D 뷰 보기 명령(F 맞추기, T 평면도, Shift+H 고립)만: 패널의 글자 입력·목록 키와 겹치지 않게
      const tag = (e.target as HTMLElement | null)?.tagName;
      if (!engine || tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT') return;
      const ctrl = e.ctrlKey || e.metaKey;
      if (!ctrl && !/^F$|^T$|^Shift\+H$/.test(keyString(e))) return;
      const r = engine.tryCall('keymap.list');
      const k = keyString(e);
      const hit = r.ok ? (r.result as {bindings: {command: string; keys: string[]}[]}).bindings.find((b) => b.keys.includes(k)) : undefined;
      if (!hit || (!ctrl && !hit.command.startsWith('view.'))) return;
      e.preventDefault();
      const out = engine.tryCall(hit.command);
      if (!out.ok) notify('warn', out.error);
      return;
    }
    e.preventDefault();
    void run(a);
  });
  window.addEventListener('beforeunload', () => void dock.flush());

  platform.onEngineLost?.((why) => {
    viewMessage.textContent = `네이티브 엔진이 멈춤: ${why}. 하던 작업을 웹 엔진으로 옮기는 중…`;
    viewMessage.hidden = false;
    notify('error', viewMessage.textContent);
  });
  try {
    const choice = await platform.startEngine();
    engine = choice.kind === 'native' && platform.nativeHost
      ? loadNativeEngine(platform.nativeHost, choice.root, canvas, (line) => console.log(`[engine] ${line}`))
      : await loadWasmEngine(platform.engineBase, canvas, (line) => console.log(`[engine] ${line}`), undefined, platform.markCommand, platform.reportError);
    docs = new Documents(engine, platform, notify);
    game = new GamePlay(engine, canvas, gameLayer, () => editor.showPanel('scene'), (e) => {
      notify('error', `${e.file ? `${e.file}:${e.line}: ` : ''}${e.message}`);
      console.warn(`게임: ${e.file ? `${e.file}:${e.line}: ` : ''}${e.message}`);
    });
    windowMenu.items = windowMenuItems();  // 지금 엔진에 맞는 바꾸기 항목으로
    // 다른 엔진에서 하던 작업을 이어받는다
    const carried = await platform.takeCarried?.();
    let note = choice.kind === 'wasm' ? choice.note ?? '' : '';
    if (carried) {
      try {
        docs.openCarried(carried);
        await platform.carriedOpened?.(true);
        if (carried.kept) note += `${note ? '. ' : ''}하던 작업을 이어서 엶 (사본: ${carried.kept})`;
      } catch (e) {
        const kept = await platform.carriedOpened?.(false);
        note += `${note ? '. ' : ''}하던 작업을 열지 못함: ${(e as Error).message}. 작업은 ${kept}에 남아 있음`;
      }
    }
    if (note) {
      notify('warn', note);
      engine.tryCall('log.add', {level: 'warn', message: note, source: 'engine'});
    }
    viewMessage.hidden = true;  // 작업 공간을 바꾸면 3D 뷰 창을 다시 만들며 이 요소를 다시 붙인다. 지우지 않고 숨긴다
    topics.emit('engine', {ready: true});
    // 화면 코드가 없는 플러그인의 명령은 저절로 만든 창으로 창 메뉴에 넣는다
    const extra = autoPanels(engine.list(), panels);
    if (extra.length) {
      panels.push(...extra);
      windowMenu.items = windowMenuItems();
      syncMenu?.();
    }
    for (const f of reg.features) {
      try {
        f.activate?.(editor);
      } catch (e) {
        reg.problems.push(`기능 ${f.id}: ${(e as Error).message}`);
      }
    }
    for (const p of reg.problems) {
      console.error(p);
      notify('warn', p);
    }
    // 파일을 두 번 눌러 켰거나, 켜 둔 채 다른 파일을 두 번 눌렀다
    const openPending = () => void docs!.openPending().catch((e: Error) => notify('error', e.message));
    platform.opened?.onNew(openPending);
    openPending();
    if (platform.mcp?.token)
      mcp = connectMcp(engine, {...platform.mcp, reachable: () => platform.mcpReachable(), onStatus: (s) => {mcpStatus = s; syncMcp();},
        hooks: {
          guard: (command, args) => docs!.mcpGuard(command, args),
          prepare: (command, args) => docs!.mcpArgs(command, args),
          after: (command) => (command === 'file.save' ? docs!.syncSaved() : Promise.resolve(null)),
        }});
    syncMcp();
  } catch (e) {
    const why = (e as Error).message;
    viewMessage.textContent = `엔진을 띄우지 못함: ${why}`;
    topics.emit('engine', {ready: false, error: why});
    notify('error', why);
    return;
  }

  // 변경 토픽: 프레임마다 한 번 묶음을 받고, 바뀐 토픽만 알린다
  let last: ChangeStamp | null = null;
  const tick = () => {
    const stamp = engine!.poll();
    if (stamp) {
      for (const t of changedTopics(last, stamp)) topics.emit(t, stamp);
      if (!last || last.dirty !== stamp.dirty || last.active !== stamp.active) {
        platform.setTitle(docs!.title(stamp.dirty));
        docs!.tell();
      }
      // 명령 찾기 등 파일 메뉴 밖에서 file.save를 불러도 사람이 고른 운영체제 파일에 쓴다
      if (last && last.dirty && !stamp.dirty) void docs!.syncSaved();
      if (!last || last.log !== stamp.log) {
        const r = engine!.tryCall('log.list', {limit: 1});
        const e = r.ok ? (r.result as {entries: {level: string; message: string}[]}).entries.at(-1) : undefined;
        status.set({scene: stamp.active, dirty: stamp.dirty, log: e});
      } else status.set({scene: stamp.active, dirty: stamp.dirty});
      syncPlay();
      setTimeout(syncEngine, 400);  // 그리기 방식을 바꾼 결과는 다음 그림에 나온다
      last = stamp;
    }
    requestAnimationFrame(tick);
  };
  const syncEngine = () => status.setEngine(engineLabel(engine!));
  syncEngine();
  setTimeout(syncEngine, 3000);
  requestAnimationFrame(tick);
  // 검사(Playwright)가 상태를 읽을 수 있게 남긴다
  (globalThis as {prismEditor?: unknown}).prismEditor = {engine, dock, run, topics, lastStamp: () => last, panels: () => panels.map((p) => p.id), mcpStatus: () => mcpStatus};
}

void boot();
