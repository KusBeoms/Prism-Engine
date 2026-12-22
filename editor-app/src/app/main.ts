// 에디터 화면 시작: Platform을 고르고, 도킹 창을 펴고, 3D 뷰 캔버스에 WASM 엔진을 띄운 뒤
// 프레임마다 한 번 엔진의 변경 묶음을 받아 토픽으로 나눠 보낸다.
import 'dockview-core/dist/styles/dockview.css';
import './theme/tokens.css';
import './theme/app.css';
import {createDock, WORKSPACES} from './dock.js';
import {FEATURES, featurePanel} from './panels/features.js';
import {Documents} from './documents.js';
import {loadWasmEngine, type Engine} from './engine.js';
import {h} from './panels/common.js';
import {cellMapPanel, perfGraphPanel, timelinePanel} from './panels/views.js';
import {consolePanel, historyPanel, playPanel, helpPanel, scenePanel} from './panels/panels.js';
import {assetsPanel} from './panels/assets.js';
import {inspectorPanel} from './panels/inspector.js';
import {outlinerPanel} from './panels/outliner.js';
import {detectPlatform, type MenuAction} from './platform.js';
import {keyString, menuBar, nativeMenuBar, shortcutFor, statusBar, titleBar, toolbar, workspaceTabs, type Menu} from './shell.js';
import {connectMcp, type McpStatus} from './mcp.js';
import {openPalette} from './palette.js';
import {loadNativeEngine} from './native-engine.js';
import {changedTopics, Topics, type ChangeStamp, type EditorTopics} from './topics.js';
import {uiBenchPanel} from './panels/uibench.js';
import {UiService} from './uibench/service.js';

async function boot() {
  const platform = detectPlatform();
  const topics = new Topics<EditorTopics>();
  let engine: Engine | null = null;
  let uiService: UiService | null = null;
  let docs: Documents | null = null;
  const ctx = {engine: () => engine, topics};

  const canvas = h('canvas', {id: 'canvas', tabIndex: 0});
  const viewMessage = h('div', {class: 'pr-view-message', textContent: '엔진을 읽는 중…'});
  const status = statusBar();
  const notify = (level: 'info' | 'warn' | 'error', message: string) => status.set({scene: '', dirty: false, log: {level, message}});

  const run = async (action: MenuAction) => {
    if (action === 'layout.reset') return dock.resetLayout();
    if (action === 'engine.native' || action === 'engine.wasm') return platform.switchEngine?.(action === 'engine.native' ? 'native' : 'wasm');
    if (!engine || !docs) return;
    if (action === 'ui.palette') return openPalette(engine, notify);
    try {
      if (action === 'file.new') docs.newScene();
      else if (action === 'file.open') await docs.open();
      else if (action === 'file.save') await docs.save();
      else if (action === 'file.saveAs') await docs.saveAs();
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
  const create = (shape: string, name: string) => cmd('scene.create', {shape, name});
  const hasSelection = () => {
    const r = engine?.tryCall('selection.get');
    return !!r?.ok && ((r.result as {ids?: number[]}).ids?.length ?? 0) > 0;
  };
  const panelTitles: [string, string][] = [['scene', '3D 뷰'], ['play', '플레이 뷰'], ['outliner', '아웃라이너'], ['inspector', '인스펙터'],
    ['project', '에셋'], ['console', '기록·알림'], ['history', '되돌리기 기록'], ['v-timeline', '타임라인'], ['v-cells', '셀 지도'], ['v-perf', '성능 그래프'], ['ui-bench', '2D 화면 작업대'],
    ...FEATURES.map((f): [string, string] => [f.id, f.title])];
  const showPanel = (id: string, title: string) => () => {
    const p = dock.api.getPanel(id);
    if (p) p.api.setActive();
    else dock.api.addPanel({id, component: id, title, floating: {width: 420, height: 360}});
  };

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
  const bar = toolbar((name, args) => {
    const r = engine?.tryCall(name, args);
    if (r && !r.ok) notify('warn', r.error);
    syncPlay();
  }, () => {
    const r = engine?.tryCall('mcp.set', {readonly: !mcpReadOnly()});
    if (r && !r.ok) notify('warn', r.error);
    mcp?.refreshTools();
    syncMcp();
  }, act('ui.palette'));
  const dockRoot = h('div', {class: 'pr-dock'});
  const workspaces = workspaceTabs(WORKSPACES, () => dock?.workspace() ?? 'edit', (id) => dock.switchWorkspace(id));
  const menus: Menu[] = [
    {title: '파일', items: [
      {label: '새 씬', action: act('file.new'), keys: 'Ctrl+N', enabled: ready},
      {label: '열기…', action: act('file.open'), keys: 'Ctrl+O', enabled: ready},
      {sep: true, label: ''},
      {label: '저장', action: act('file.save'), keys: 'Ctrl+S', enabled: ready},
      {label: '다른 이름으로 저장…', action: act('file.saveAs'), keys: 'Ctrl+Shift+S', enabled: ready},
      {label: '모델 가져오기…', action: act('file.import'), enabled: ready},
      {label: '모델 내보내기…', action: act('file.export'), enabled: ready},
    ]},
    {title: '편집', items: [
      {label: '되돌리기', action: act('edit.undo'), keys: 'Ctrl+Z', enabled: ready},
      {label: '다시 하기', action: act('edit.redo'), keys: 'Ctrl+Shift+Z', enabled: ready},
      {sep: true, label: ''},
      {label: '복제', action: cmd('scene.duplicate'), keys: 'Ctrl+D', enabled: hasSelection},
      {label: '지우기', action: cmd('scene.delete'), keys: 'Delete', enabled: hasSelection},
      {label: '묶기', action: cmd('scene.group'), keys: 'Ctrl+G', enabled: hasSelection},
      {label: '모두 고르기', action: cmd('selection.all'), keys: 'Ctrl+A', enabled: ready},
      {label: '고르기 풀기', action: cmd('selection.clear'), enabled: ready},
      {sep: true, label: ''},
      {label: '명령 찾기…', action: act('ui.palette'), keys: 'Ctrl+K', enabled: ready},
    ]},
    {title: '만들기', items: [
      {label: '빈 노드', action: create('empty', '빈 노드'), enabled: ready},
      {sep: true, label: ''},
      {label: '상자', action: create('box', '상자'), enabled: ready},
      {label: '구', action: create('sphere', '구'), enabled: ready},
      {label: '평면', action: create('plane', '평면'), enabled: ready},
      {label: '원기둥', action: create('cylinder', '원기둥'), enabled: ready},
      {label: '원뿔', action: create('cone', '원뿔'), enabled: ready},
      {sep: true, label: ''},
      {label: '광원', action: create('light', '광원'), enabled: ready},
      {label: '카메라', action: create('camera', '카메라'), enabled: ready},
      {label: '소리', action: create('sound', '소리'), enabled: ready},
      {label: '데칼', action: create('decal', '데칼'), enabled: ready},
      {label: '날씨 구역', action: create('weather_zone', '날씨 구역'), enabled: ready},
      {label: '입자 방출기', action: create('particle_emitter', '입자 방출기'), enabled: ready},
      {label: '물', action: create('water', '물'), enabled: ready},
      {label: '불 영역', action: create('fire', '불 영역'), enabled: ready},
      // 서 있는 판 거울: 노드 +Y가 비추는 쪽이라 X로 90도 세운다 (자연현상 4R)
      {label: '거울', action: cmd('scene.create', {name: '거울', shape: 'plane', components: {
        transform: {rotation: [90, 0, 0], scale: [2, 1, 3]}, mesh: {shape: 'plane', mirror: true}}}), enabled: ready},
    ]},
    {title: '창', items: [
      ...panelTitles.map(([id, title]) => ({label: title, action: showPanel(id, title)})),
      {sep: true, label: ''},
      {label: '배치 되돌리기', action: act('layout.reset')},
      ...(platform.switchEngine ? [
        {sep: true, label: ''},
        {label: platform.engine?.kind === 'native' ? '엔진: 웹(WASM)으로 다시 켜기' : '엔진: 네이티브(Vulkan)로 다시 켜기',
          action: act(platform.engine?.kind === 'native' ? 'engine.wasm' : 'engine.native')},
      ] : []),
    ]},
    {title: '도움말', items: [
      {label: '에디터 도움말', action: showPanel('help', '도움말')},
      {label: '명령 찾기…', action: act('ui.palette'), keys: 'Ctrl+K', enabled: ready},
      {label: '설정·단축키', action: showPanel('f-settings', FEATURES.find((f) => f.id === 'f-settings')?.title ?? '설정')},
    ]},
  ];
  // macOS는 시스템 메뉴바, 다른 운영체제와 브라우저 판은 창 위 띠
  const syncMenu = platform.nativeMenu ? nativeMenuBar(menus, platform.nativeMenu) : null;
  app.append(
    titleBar(syncMenu ? null : menuBar(menus), workspaces, bar),
    dockRoot,
    status.el,
  );
  const dock = await createDock(dockRoot, [
    scenePanel(ctx, canvas, viewMessage), playPanel(), outlinerPanel(ctx), inspectorPanel(ctx),
    assetsPanel(ctx), consolePanel(ctx), historyPanel(ctx), timelinePanel(ctx), cellMapPanel(ctx), perfGraphPanel(ctx), uiBenchPanel(ctx), helpPanel(),
    ...FEATURES.map((f) => featurePanel(f, ctx)),
  ], platform);
  (workspaces as HTMLElement & {mark(): void}).mark();
  platform.onMenu((a) => void run(a));
  if (syncMenu) for (const t of ['engine', 'selection', 'nodes', 'history'] as const) topics.on(t, syncMenu);
  window.addEventListener('keydown', (e) => {
    const a = shortcutFor(e);
    // 3D 뷰에 포커스가 있으면 엔진의 단축키가 받는다. 명령 찾기만은 HTML 창이라 여기서 연다
    if (e.target === canvas && a !== 'ui.palette') return;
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

  try {
    const choice = platform.engine;
    engine = choice?.kind === 'native' && platform.nativeHost
      ? loadNativeEngine(platform.nativeHost, choice.root, canvas, (line) => console.log(`[engine] ${line}`))
      : await loadWasmEngine(platform.engineBase, canvas, (line) => console.log(`[engine] ${line}`));
    if (choice?.kind === 'wasm' && choice.note) notify('warn', choice.note);
    docs = new Documents(engine, platform, notify);
    viewMessage.hidden = true;  // 작업 공간을 바꾸면 3D 뷰 창을 다시 만들며 이 요소를 다시 붙인다. 지우지 않고 숨긴다
    topics.emit('engine', {ready: true});
    // 2D 화면 뒷일: .ts → .js, 화면 파일을 씬과 같이 디스크에, AI가 부른 미리보기 그림
    uiService = new UiService(engine, () => docs!.syncSaved(), notify);
    uiService.start();
    topics.on('history', () => uiService?.onHistory());
    if (platform.mcp?.token)
      mcp = connectMcp(engine, {...platform.mcp, reachable: () => platform.mcpReachable(), onStatus: (s) => {mcpStatus = s; syncMcp();},
        hooks: {
          guard: (command, args) => docs!.mcpGuard(command, args),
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
      if (!last || last.dirty !== stamp.dirty || last.active !== stamp.active) platform.setTitle(docs!.title(stamp.dirty));
      // 명령 찾기 등 파일 메뉴 밖에서 file.save를 불러도 사람이 고른 운영체제 파일에 쓴다
      if (last && last.dirty && !stamp.dirty) void docs!.syncSaved();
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
