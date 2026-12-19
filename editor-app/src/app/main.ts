// 에디터 화면 시작: Platform을 고르고, 도킹 창을 펴고, 3D 뷰 캔버스에 WASM 엔진을 띄운 뒤
// 프레임마다 한 번 엔진의 변경 묶음을 받아 토픽으로 나눠 보낸다.
import 'dockview-core/dist/styles/dockview.css';
import './theme/tokens.css';
import './theme/app.css';
import {createDock} from './dock.js';
import {Documents} from './documents.js';
import {loadWasmEngine, type Engine} from './engine.js';
import {h} from './panels/common.js';
import {consolePanel, historyPanel, playPanel, projectPanel, scenePanel} from './panels/panels.js';
import {inspectorPanel} from './panels/inspector.js';
import {outlinerPanel} from './panels/outliner.js';
import {detectPlatform, type MenuAction} from './platform.js';
import {menuBar, shortcutFor, statusBar, toolbar, workspaceTabs} from './shell.js';
import {connectMcp, type McpStatus} from './mcp.js';
import {changedTopics, Topics, type ChangeStamp, type EditorTopics} from './topics.js';

async function boot() {
  const platform = detectPlatform();
  const topics = new Topics<EditorTopics>();
  let engine: Engine | null = null;
  let docs: Documents | null = null;
  const ctx = {engine: () => engine, topics};

  const canvas = h('canvas', {id: 'canvas', tabIndex: 0});
  const viewMessage = h('div', {class: 'pr-view-message', textContent: '엔진을 읽는 중…'});
  const status = statusBar();
  const notify = (level: 'info' | 'warn' | 'error', message: string) => status.set({scene: '', dirty: false, log: {level, message}});

  const run = async (action: MenuAction) => {
    if (action === 'layout.reset') return dock.resetLayout();
    if (!engine || !docs) return;
    try {
      if (action === 'file.new') docs.newScene();
      else if (action === 'file.open') await docs.open();
      else if (action === 'file.save') await docs.save();
      else if (action === 'file.saveAs') await docs.saveAs();
      else if (action === 'edit.undo') engine.call('edit.undo');
      else if (action === 'edit.redo') engine.call('edit.redo');
    } catch (e) {
      notify('error', (e as Error).message);
    }
  };
  const act = (a: MenuAction) => () => void run(a);
  const ready = () => !!engine;

  const app = document.getElementById('app')!;
  const syncPlay = () => {
    const p = engine?.tryCall('play.state');
    if (p?.ok) {
      const s = p.result as {active?: boolean; paused?: boolean};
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
  const bar = toolbar((name) => {
    const r = engine?.tryCall(name);
    if (r && !r.ok) notify('warn', r.error);
    syncPlay();
  }, () => {
    const r = engine?.tryCall('mcp.set', {readonly: !mcpReadOnly()});
    if (r && !r.ok) notify('warn', r.error);
    mcp?.refreshTools();
    syncMcp();
  });
  const dockRoot = h('div', {class: 'pr-dock'});
  app.append(
    menuBar([
      {title: '파일', items: [
        {label: '새 씬', action: act('file.new'), keys: 'Ctrl+N', enabled: ready},
        {label: '열기…', action: act('file.open'), keys: 'Ctrl+O', enabled: ready},
        {sep: true, label: ''},
        {label: '저장', action: act('file.save'), keys: 'Ctrl+S', enabled: ready},
        {label: '다른 이름으로 저장…', action: act('file.saveAs'), keys: 'Ctrl+Shift+S', enabled: ready},
      ]},
      {title: '편집', items: [
        {label: '되돌리기', action: act('edit.undo'), keys: 'Ctrl+Z', enabled: ready},
        {label: '다시 하기', action: act('edit.redo'), keys: 'Ctrl+Shift+Z', enabled: ready},
      ]},
      {title: '창', items: [{label: '배치 되돌리기', action: act('layout.reset')}]},
    ]),
    bar.el,
    workspaceTabs(act('layout.reset')),
    dockRoot,
    status.el,
  );
  const dock = await createDock(dockRoot, [
    scenePanel(ctx, canvas, viewMessage), playPanel(), outlinerPanel(ctx), inspectorPanel(ctx),
    projectPanel(), consolePanel(ctx), historyPanel(ctx),
  ], platform);
  platform.onMenu((a) => void run(a));
  window.addEventListener('keydown', (e) => {
    if (e.target === canvas) return;  // 3D 뷰에 포커스가 있으면 엔진의 단축키가 받는다
    const a = shortcutFor(e);
    if (!a) return;
    e.preventDefault();
    void run(a);
  });
  window.addEventListener('beforeunload', () => void dock.flush());

  try {
    engine = await loadWasmEngine(platform.engineBase, canvas, (line) => console.log(`[engine] ${line}`));
    docs = new Documents(engine, platform, notify);
    viewMessage.remove();
    topics.emit('engine', {ready: true});
    if (platform.mcp?.token)
      mcp = connectMcp(engine, {...platform.mcp, onStatus: (s) => {mcpStatus = s; syncMcp();}});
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
      if (!last || last.dirty !== stamp.dirty || last.active !== stamp.active) platform.setTitle(docs!.title(stamp.dirty));
      if (!last || last.log !== stamp.log) {
        const r = engine!.tryCall('log.list', {limit: 1});
        const e = r.ok ? (r.result as {entries: {level: string; message: string}[]}).entries.at(-1) : undefined;
        status.set({scene: stamp.active, dirty: stamp.dirty, log: e});
      } else status.set({scene: stamp.active, dirty: stamp.dirty});
      syncPlay();
      last = stamp;
    }
    requestAnimationFrame(tick);
  };
  requestAnimationFrame(tick);
  // 검사(Playwright)가 상태를 읽을 수 있게 남긴다
  (globalThis as {prismEditor?: unknown}).prismEditor = {engine, dock, run, topics, lastStamp: () => last, mcpStatus: () => mcpStatus};
}

void boot();
