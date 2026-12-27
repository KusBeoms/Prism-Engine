// Electron main: 창, 운영체제 메뉴, 파일 읽기·쓰기, 배치 저장, 페이지·엔진 파일 내주기(prism://app/).
// 페이지는 contextIsolation·sandbox를 켜고 nodeIntegration을 끈 채로 띄운다. 파일은 사용자가 대화 상자에서 고른
// (또는 운영체제에서 두 번 누른) 프로젝트 파일 .prism, 씬 파일과 그 옆 <이름>.assets/ 폴더만 다룬다.
// 예외는 읽기 하나: AI가 MCP로 경로를 준 모델 파일과 그 파일이 가리키는 것(model-files.ts).
import {app, BrowserWindow, dialog, ipcMain, Menu, net, protocol, shell, type MenuItemConstructorOptions} from 'electron';
import {constants, promises as fsp, existsSync, readFileSync, mkdirSync, writeFileSync, readdirSync, statSync} from 'node:fs';
import * as path from 'node:path';
import {pathToFileURL} from 'node:url';
import {connect} from 'node:net';
import {replaceFile, saveJson} from './atomic-json.js';
import {isInside, openableArgs, resolveAppUrl, sceneWriteTargets} from './paths.js';
import {defaultTokenFile, readOrCreateToken} from './mcp-token.js';
import {mcpAddCommands, mcpServerFile, placeMcpServer} from './mcp-install.js';
import {macMenuTemplate} from './mac-menu.js';
import type {MenuSpec, WorkToCarry} from '../app/platform.js';
import {findHostExe, type HostProcess} from './host.js';
import {EngineSession} from './engine-session.js';
import {registerExport} from './export.js';
import {FreezeLog, SLOW_MS} from './freeze-log.js';
import {findTarget, RELEASES_PAGE, Updater} from './updater.js';
import {AiTools} from './ai-tools.js';
import {readModel} from './model-files.js';
import {loadPty, projectFolder, Terminals} from './terminal.js';

const appRoot = path.resolve(__dirname, '..', '..');          // editor-app/
const pageDir = path.join(appRoot, 'dist', 'app');
const appIcon = path.join(appRoot, 'icons', 'icon.png');
const engineDir = process.env.PRISM_ENGINE_DIR
  ? path.resolve(process.env.PRISM_ENGINE_DIR)
  : app.isPackaged ? path.join(process.resourcesPath, 'engine')
  : path.resolve(appRoot, '..', 'build', 'web', 'engine', 'apps', 'viewer');

if (process.env.PRISM_EDITOR_USER_DATA) app.setPath('userData', path.resolve(process.env.PRISM_EDITOR_USER_DATA));

// WebGPU: 리눅스 크로미움은 아직 플래그가 있어야 켜진다. 검사(CI)는 소프트웨어 장치(SwiftShader)를 쓴다.
app.commandLine.appendSwitch('enable-unsafe-webgpu');
if (process.platform === 'linux') app.commandLine.appendSwitch('enable-features', 'Vulkan');
if (process.env.PRISM_WEBGPU_SWIFTSHADER === '1') {
  for (const [k, v] of [['use-vulkan', 'swiftshader'], ['use-webgpu-adapter', 'swiftshader'], ['use-angle', 'swiftshader'],
    ['disable-vulkan-surface', '']] as const) app.commandLine.appendSwitch(k, v);
}

protocol.registerSchemesAsPrivileged([
  {scheme: 'prism', privileges: {standard: true, secure: true, supportFetchAPI: true, corsEnabled: true}},
]);

const layoutFile = () => path.join(app.getPath('userData'), 'layout.json');

/** 멈춤 기록 (사용자 폴더의 logs/) */
let freeze: FreezeLog | null = null;
const logDir = () => path.join(app.getPath('userData'), 'logs');
const ASK_MS = 2000;
function watchFreezes(win: BrowserWindow) {
  const log = freeze = new FreezeLog(logDir());
  log.write(`켜짐 ${app.getVersion()}, Electron ${process.versions.electron}, ${process.platform} ${process.arch}, 엔진 ${engine.wanted()}`);
  ipcMain.on('freeze:mark', (_e, name: unknown, ms: unknown) => log.mark(name, ms));
  ipcMain.on('freeze:long', (_e, ms: unknown) => log.longTask(ms));
  ipcMain.on('freeze:error', (_e, message: unknown) => log.pageError(message));
  ipcMain.on('freeze:answer', () => log.answered(ASK_MS));
  ipcMain.on('freeze:open', () => {
    try {mkdirSync(logDir(), {recursive: true});} catch { /* 디스크가 찼음: 있는 폴더라도 연다 */ }
    void shell.openPath(logDir());
  });
  win.on('unresponsive', () => log.write('창이 응답 없음 (unresponsive)'));
  win.on('responsive', () => log.write('창이 다시 응답함 (responsive)'));
  win.webContents.on('render-process-gone', (_e, d) => log.gone('화면 프로세스', d.reason, d.exitCode));
  app.on('child-process-gone', (_e, d) => log.gone(`${d.type} 프로세스`, d.reason, d.exitCode));
  const timer = setInterval(() => {
    if (win.isDestroyed() || win.webContents.isCrashed() || win.webContents.isLoadingMainFrame()) return;
    if (log.tick(ASK_MS)) win.webContents.send('freeze:ask');
  }, ASK_MS);
  app.on('quit', () => {
    clearInterval(timer);
    log.write('꺼짐');
    log.close();
  });
}
/** 네이티브 3D 뷰 한 프레임. main을 막지 않으므로 걸린 시간만 본다. 느리면 그 안에서(붓, 도로 끌기) 돈 명령도 묻는다 */
async function hostFrame(h: HostProcess, ...a: Parameters<HostProcess['frame']>) {
  const t0 = performance.now();
  const stuck = setTimeout(() => freeze?.write(`3D 뷰 답 없음 ${ASK_MS / 1000}초째`), ASK_MS);  // 끝나지 않는 프레임도 남게
  const f = await h.frame(...a), ms = performance.now() - t0;
  clearTimeout(stuck);
  if (freeze && ms >= SLOW_MS && h.alive) {
    freeze.longTask(ms);
    try {
      const r = h.call('perf.slow', {}, 'editor') as {result?: {commands?: {name: string; ms: number; ago_s: number}[]}};
      for (const c of r.result?.commands ?? []) if (c.ago_s * 1000 <= ms) freeze.end(c.name, c.ms);
    } catch { /* 그 사이 엔진이 끝남: onLost가 적는다 */ }
  }
  return f;
}

// 엔진: 설치한 앱은 네이티브(맥 Metal, 윈도우·리눅스 Vulkan)가 기본이고, 못 띄우거나 죽으면 웹(WASM·WebGPU)으로 돌아간다
const engine = new EngineSession({
  userData: app.getPath('userData'), fallback: app.isPackaged ? 'native' : 'wasm',
  findExe: () => findHostExe(appRoot, app.isPackaged ? process.resourcesPath : undefined),
  isChosen: (f) => chosen.has(f),
  onLost: (why) => {
    freeze?.gone('네이티브 엔진', /SIG[A-Z]+/.exec(why)?.[0] ?? 'exit', Number(/코드 (-?\d+)/.exec(why)?.[1] ?? 0));
    if (mainWindow && !mainWindow.isDestroyed()) mainWindow.webContents.send('engine:lost', why);
  },
  reload: () => {
    if (!mainWindow || mainWindow.isDestroyed()) return;
    buildMenu(mainWindow);
    mainWindow.webContents.reload();
  },
});
// 호스트가 저장 안 한 작업을 복구 파일에 다 적은 뒤에 끝낸다
// 터미널의 셸도 다 끝난 뒤에 끝낸다: 정리하는 중에 셸이 끝나면 node-pty가 앱을 죽인다
let closing = false, closed = false;
let terminals = null as Terminals | null;
/** 엔진 호스트와 셸이 남지 않아 이번에 정말 끝난다 */
const leaving = () => !engine.host && (closed || !terminals?.busy);
app.on('will-quit', (e) => {
  if (closed || leaving()) return;
  e.preventDefault();
  if (closing) return;
  closing = true;
  void Promise.allSettled([engine.host ? engine.close() : null, terminals?.finish()]).then(() => {
    closed = true;
    app.quit();
  });
});
/** 이번 실행에서 사용자가 대화 상자로 고른 씬 파일들. 여기 있는 곳에만 쓴다. */
const chosen = new Set<string>();

/** 운영체제에서 두 번 누른 파일들. 페이지가 준비되면 하나씩 가져간다 */
const opened: string[] = [];
let mainWindow: BrowserWindow | null = null;
function openFromSystem(files: string[]) {
  opened.push(...files);
  if (!mainWindow || mainWindow.isDestroyed()) return;
  if (mainWindow.isMinimized()) mainWindow.restore();
  if (!hidden) mainWindow.focus();
  if (files.length) mainWindow.webContents.send('file:opened');
}
// 맥은 이 사건으로(켜기 전에도 온다), 윈도우·리눅스는 실행 인자로 온다. 이미 켜져 있으면 켜진 창에 넘기고 끝난다
app.on('open-file', (e, file) => {
  e.preventDefault();
  openFromSystem(openableArgs(['', file], '/'));
});
opened.push(...openableArgs(process.argv.slice(app.isPackaged ? 0 : 1), process.cwd()));
const firstInstance = app.requestSingleInstanceLock({files: opened});
app.on('second-instance', (_e, argv, cwd, data) => {
  const files = (data as {files?: unknown} | null)?.files;
  openFromSystem(Array.isArray(files) ? openableArgs(['', ...files.map(String)], cwd) : openableArgs(argv, cwd));
});

function send(win: BrowserWindow | null, action: string) {
  win?.webContents.send('menu', action);
}

/** macOS: 페이지가 뜨기 전까지 쓰는 시스템 메뉴 (뜨면 menu:set이 바꾼다). 윈도·리눅스는 창 기본 메뉴 줄을 없앤다:
 *  메뉴는 페이지 위 띠 한 줄(파일·편집·…·작업 공간)에만 있다 */
function buildMenu(win: BrowserWindow) {
  if (process.platform !== 'darwin') return Menu.setApplicationMenu(null);
  const item = (label: string, action: string, accelerator?: string): MenuItemConstructorOptions =>
    ({label, accelerator, click: () => send(win, action)});
  const template: MenuItemConstructorOptions[] = [
    {role: 'appMenu'},
    {label: '파일', submenu: [
      item('새 씬', 'file.new', 'CmdOrCtrl+N'), item('열기…', 'file.open', 'CmdOrCtrl+O'), {type: 'separator'},
      item('저장', 'file.save', 'CmdOrCtrl+S'), item('다른 이름으로 저장…', 'file.saveAs', 'CmdOrCtrl+Shift+S'),
      item('이 씬만 저장 (.pscene)…', 'file.saveScene'),
      {type: 'separator'}, item('모델 가져오기…', 'file.import'), item('모델 내보내기…', 'file.export'),
      {type: 'separator'}, {role: 'close'},
    ]},
    // 되돌리기는 엔진 기록 하나를 쓴다. 글 입력 칸의 잘라내기·붙이기는 운영체제 역할 그대로.
    {label: '편집', submenu: [
      item('되돌리기', 'edit.undo', 'CmdOrCtrl+Z'), item('다시 하기', 'edit.redo', 'CmdOrCtrl+Shift+Z'), {type: 'separator'},
      {role: 'cut', label: '잘라내기'}, {role: 'copy', label: '복사'}, {role: 'paste', label: '붙여넣기'},
    ]},
    {label: '창', submenu: [item('배치 되돌리기', 'layout.reset'), {type: 'separator'},
      {label: '엔진', submenu: [
        {label: '웹 (WASM·WebGPU)', type: 'radio', checked: engine.wanted() === 'wasm', click: () => send(win, 'engine.wasm')},
        {label: '네이티브 (Metal)', type: 'radio', checked: engine.wanted() === 'native', click: () => send(win, 'engine.native')},
      ]}, {type: 'separator'},
      {role: 'toggleDevTools', label: '개발자 도구'}, {role: 'minimize', label: '최소화'}]},
  ];
  Menu.setApplicationMenu(Menu.buildFromTemplate(template));
}

let openSeq = 0;
async function readSceneSet(scenePath: string) {
  const dir = path.dirname(scenePath);
  const name = path.basename(scenePath);
  const host = engine.host;
  if (/\.prism$/i.test(name) && host?.alive) {
    // 네이티브 엔진: 큰 파일을 페이지로 읽지 않고 엔진 파일 자리에 바로 둔다
    const placed = path.join(host.root, 'work', `open-${++openSeq}`, name);
    await fsp.mkdir(path.dirname(placed), {recursive: true});
    await fsp.copyFile(scenePath, placed, constants.COPYFILE_FICLONE);
    return {path: scenePath, name, files: [], placed};
  }
  const files = [{rel: name, bytes: new Uint8Array(await fsp.readFile(scenePath))}];
  const assets = path.join(dir, `${name.replace(/\.pscene$/, '')}.assets`);
  const walk = async (abs: string, rel: string) => {
    for (const e of await fsp.readdir(abs, {withFileTypes: true})) {
      const a = path.join(abs, e.name), r = `${rel}/${e.name}`;
      if (e.isDirectory()) await walk(a, r);
      else if (e.isFile()) files.push({rel: r, bytes: new Uint8Array(await fsp.readFile(a))});
    }
  };
  if (!/\.prism$/i.test(name) && existsSync(assets)) await walk(assets, path.basename(assets));
  return {path: scenePath, name, files};
}

function registerIpc(win: BrowserWindow) {
  ipcMain.handle('layout:load', async () => {
    try {return JSON.parse(await fsp.readFile(layoutFile(), 'utf8'));} catch {return null;}
  });
  ipcMain.handle('layout:save', (_e, layout: unknown) => saveJson(layoutFile(), layout));
  ipcMain.handle('file:pick-open', async () => {
    const r = await dialog.showOpenDialog(win, {properties: ['openFile'], filters: [{name: 'Prism 프로젝트·씬', extensions: ['prism', 'pscene']}]});
    if (r.canceled || !r.filePaths[0]) return null;
    const p = path.resolve(r.filePaths[0]);
    chosen.add(p);
    return readSceneSet(p);
  });
  ipcMain.handle('file:take-opened', async () => {
    const p = opened.shift();
    if (!p) return null;
    const st = await fsp.stat(p).catch(() => null);
    if (!st?.isFile()) throw new Error(`파일을 열 수 없음: ${p}`);
    chosen.add(p);
    return readSceneSet(p);
  });
  // 모델 가져오기: 고른 파일들(주 파일과 .bin·그림)을 읽어 페이지에 넘긴다. 쓰기 권한은 주지 않는다(chosen에 넣지 않음)
  ipcMain.handle('file:pick-import', async () => {
    const r = await dialog.showOpenDialog(win, {properties: ['openFile', 'multiSelections'],
      filters: [{name: '모델과 함께 쓰는 파일', extensions: ['gltf', 'glb', 'bin', 'fbx', 'obj', 'mtl', 'usd', 'usda', 'usdc', 'usdz', 'dae', '3ds', 'stl', 'ply', 'png', 'jpg', 'jpeg', 'ktx2']}]});
    if (r.canceled || !r.filePaths.length) return null;
    const files = await Promise.all(r.filePaths.map(async (p) => ({rel: path.basename(p), bytes: new Uint8Array(await fsp.readFile(p))})));
    const main = files.find((f) => /\.(gltf|glb|fbx|obj|usd|usda|usdc|usdz|dae|3ds|stl|ply)$/i.test(f.rel));
    return main ? {path: path.resolve(r.filePaths[files.indexOf(main)]), name: main.rel, files} : null;
  });
  // AI(MCP)가 경로로 부른 모델 가져오기: 모델과 거기 적힌 .bin·.mtl·그림만 읽는다. 에디터 페이지에서 온 것만 받는다(미리보기 iframe은 안 됨)
  ipcMain.handle('file:read-model', async (e, p: unknown) => {
    try {
      if (e.senderFrame !== win.webContents.mainFrame) throw new Error('에디터 페이지에서만 쓸 수 있음');
      return await readModel(String(p), !!engine.host?.alive);
    } catch (err) {
      return {error: (err as Error).message};
    }
  });
  // 모델 내보내기 자리: 고른 파일 하나에만 쓸 수 있게 chosen에 넣는다(file:write는 그 이름 하나만 쓴다)
  ipcMain.handle('file:pick-export', async (_e, suggested: string) => {
    const r = await dialog.showSaveDialog(win, {defaultPath: path.basename(String(suggested || 'model.glb')),
      filters: [{name: '모델', extensions: ['glb', 'gltf', 'fbx', 'obj', 'usda', 'usdz', 'stl', 'ply', 'dae', '3ds']}]});
    if (r.canceled || !r.filePath) return null;
    const p = path.resolve(r.filePath);
    chosen.add(p);
    return p;
  });
  ipcMain.handle('file:pick-save', async (_e, suggested: string) => {
    const name = path.basename(String(suggested || 'scene.prism'));
    const kinds = [{name: 'Prism 프로젝트 (모두 담은 파일 하나)', extensions: ['prism']}, {name: 'Prism 씬', extensions: ['pscene']}];
    const r = await dialog.showSaveDialog(win, {defaultPath: name, filters: name.endsWith('.pscene') ? kinds.reverse() : kinds});
    if (r.canceled || !r.filePath) return null;
    let p = path.resolve(r.filePath);
    if (!/\.(prism|pscene)$/i.test(p)) p += name.endsWith('.pscene') ? '.pscene' : '.prism';
    chosen.add(p);
    return p;
  });
  ipcMain.handle('file:write', async (_e, target: string, files: {rel: string; bytes?: Uint8Array; from?: string}[]) => {
    const scene = path.resolve(String(target));
    const host = engine.host;
    if (!chosen.has(scene)) throw new Error('대화 상자로 고른 파일에만 쓸 수 있음');
    // 고른 파일을 맨 나중에: 에셋을 쓰다 실패하면 옛 씬 파일이 그대로 남는다
    for (const f of [...files].reverse()) {
      const out = sceneWriteTargets(scene, String(f.rel));
      if (!out || !isInside(path.dirname(scene), out)) throw new Error(`씬 파일과 에셋 폴더 밖에는 쓰지 않음: ${f.rel}`);
      if (f.from !== undefined && !host) throw new Error('네이티브 엔진이 켜져 있지 않음');
      await replaceFile(out, f.from !== undefined ? {from: host!.resolve(String(f.from))} : new Uint8Array(f.bytes ?? []));
    }
  });
  // MCP 서버가 떠 있는지만 본다(127.0.0.1 포트에 TCP로 붙어 보고 바로 끊음)
  ipcMain.handle('mcp:reachable', () => new Promise<boolean>((resolve) => {
    const s = connect({host: '127.0.0.1', port: Number(process.env.PRISM_MCP_PORT) || 7357});
    const done = (ok: boolean) => {s.destroy(); resolve(ok);};
    s.once('connect', () => done(true));
    s.once('error', () => done(false));
    s.setTimeout(500, () => done(false));
  }));
  // macOS: 페이지의 메뉴를 시스템 메뉴바에 둔다. 켜짐·꺼짐만 바뀌었으면 열려 있는 메뉴가 닫히지 않게 그 값만 고친다
  let menuShape = '';
  ipcMain.on('menu:set', (_e, menus: MenuSpec[]) => {
    if (process.platform !== 'darwin') return;
    const shape = JSON.stringify(menus.map((m) => [m.title, m.items.map((i) => [i.label, i.keys, i.sep])]));
    if (shape !== menuShape) {
      menuShape = shape;
      Menu.setApplicationMenu(Menu.buildFromTemplate(macMenuTemplate(menus, (id, byKey) => {
        if (!win.isDestroyed()) win.webContents.send('menu:pick', id, byKey);
      })));
      return;
    }
    const now = Menu.getApplicationMenu();
    menus.forEach((m, mi) => m.items.forEach((it, i) => {
      const item = now?.getMenuItemById(`${mi}.${i}`);
      if (item) item.enabled = it.enabled;
    }));
  });
  ipcMain.on('window:title', (_e, title: string) => win.setTitle(String(title)));
  ipcMain.on('app:quit', () => app.quit());
  ipcMain.on('window:devtools', () => win.webContents.toggleDevTools());
  ipcMain.handle('engine:start', () => engine.start());
  ipcMain.handle('engine:switch', (_e, kind: string, work: WorkToCarry | null) => engine.switchTo(kind === 'native' ? 'native' : 'wasm', work));
  ipcMain.handle('engine:needs-web-data', () => engine.needsWebData());
  ipcMain.handle('engine:import-web-data', (_e, files: {rel: string; bytes: Uint8Array}[]) => engine.importWebData(files));
  ipcMain.handle('engine:take-carried', () => engine.takeCarried());
  ipcMain.handle('engine:carried-opened', (_e, ok: unknown) => engine.carriedOpened(ok === true));
  let shown: string | null = null;  // 지금 보는 씬의 파일
  const folder = () => projectFolder(shown);
  ipcMain.on('engine:document', (_e, target: unknown, file: unknown) => {
    const before = folder();
    engine.document = typeof target === 'string' ? target : null;
    shown = typeof file === 'string' ? file : null;
    if (folder() !== before) win.webContents.send('terminal:folder', folder());
  });
  registerTerminal(win, folder);
  // 네이티브 호스트에 막고 묻기: 명령·목록·변경 묶음, 그리고 엔진 파일 자리 안 파일 읽기·쓰기
  ipcMain.on('host:sync', (e, op: string, ...args: unknown[]) => {
    try {
      const h = engine.host;
      if (!h) throw new Error('네이티브 엔진이 켜져 있지 않음');
      const p = () => h.resolve(String(args[0]));
      let value: unknown;
      switch (op) {
        case 'call': {
          const run = () => h.call(String(args[0]), args[1], String(args[2] ?? 'editor'));
          value = freeze ? freeze.around(String(args[0]), run) : run();
          break;
        }
        case 'list': value = h.request({list: true}); break;
        case 'changes': value = h.request({changes: true}); break;
        case 'fs.mkdirTree': mkdirSync(p(), {recursive: true}); break;
        case 'fs.writeFile': writeFileSync(p(), args[1] as Uint8Array); break;
        case 'fs.readFile': value = new Uint8Array(readFileSync(p())); break;
        case 'fs.readdir': value = readdirSync(p()); break;
        case 'fs.isDir': value = statSync(p()).isDirectory(); break;
        case 'fs.stamp': {const s = statSync(p()); value = `${s.size}:${s.mtimeMs}`; break;}
        case 'fs.exists': value = existsSync(p()); break;
        default: throw new Error(`모르는 일: ${op}`);
      }
      e.returnValue = {ok: true, value};
    } catch (err) {
      e.returnValue = {ok: false, error: (err as Error).message};
    }
  });
  ipcMain.handle('host:frame', (_e, w: number, h: number, ratio: number, dt: number, input: unknown[]) =>
    engine.host ? hostFrame(engine.host, w, h, ratio, dt, input) : {error: '네이티브 엔진이 켜져 있지 않음'});
}

/** AI 연결 창: 사람이 고른 도구의 설정에 MCP 서버를 더한다. 자리와 내용은 main이 정하고 페이지는 도구 이름만 준다 */
function registerAiTools(win: BrowserWindow, server: string) {
  const tokenFile = defaultTokenFile();
  const home = process.env.PRISM_AI_HOME;  // 검사용: 쓰는 사람의 설정을 건드리지 않는다
  const tools = new AiTools({home: home ?? app.getPath('home'), appData: home ? path.join(home, 'appData') : app.getPath('appData'), platform: process.platform}, {server, tokenFile});
  const snippet = JSON.stringify({mcpServers: {prism: {command: 'node', args: [server, '--token-file', tokenFile]}}}, null, 2);
  const ours = (e: Electron.IpcMainInvokeEvent) => {if (e.senderFrame !== win.webContents.mainFrame) throw new Error('에디터 페이지에서만 쓸 수 있음');};
  ipcMain.handle('ai:list', (e) => {ours(e); return {tools: tools.list(), snippet};});
  ipcMain.handle('ai:set', (e, id: unknown, on: unknown) => {ours(e); tools.set(id, on === true);});
}

/** 터미널 창. 셸을 다루는 말은 에디터 페이지에서 온 것만 듣는다(미리보기 iframe은 안 됨) */
function registerTerminal(win: BrowserWindow, folder: () => string) {
  const send = (...a: [string, ...unknown[]]) => {if (!win.isDestroyed()) win.webContents.send(...a);};
  const shells = terminals = new Terminals({
    load: () => loadPty(app.isPackaged ? path.join(process.resourcesPath, 'node-pty') : path.join(appRoot, 'node_modules', 'node-pty')),
    folder, onData: (id, text) => send('terminal:data', id, text), onExit: (id, code) => send('terminal:exit', id, code),
  });
  const ours = (e: Electron.IpcMainEvent | Electron.IpcMainInvokeEvent) => e.senderFrame === win.webContents.mainFrame;
  ipcMain.handle('terminal:open', (e, cols: unknown, rows: unknown, title: unknown) => {
    if (!ours(e)) throw new Error('에디터 페이지에서만 열 수 있음');
    return shells.open(cols, rows, title);
  });
  ipcMain.handle('terminal:list', (e) => ours(e) ? {folder: folder(), sessions: shells.list()} : {folder: '', sessions: []});
  ipcMain.on('terminal:write', (e, id: unknown, text: unknown) => {if (ours(e)) shells.write(id, text);});
  ipcMain.on('terminal:resize', (e, id: unknown, cols: unknown, rows: unknown) => {if (ours(e)) shells.resize(id, cols, rows);});
  ipcMain.on('terminal:ack', (e, id: unknown, n: unknown) => {if (ours(e)) shells.ack(id, n);});
  ipcMain.on('terminal:close', (e, id: unknown) => {if (ours(e)) shells.close(id);});
  win.on('closed', () => shells.closeAll());
}

/** 자동 업데이트: 켜고 조금 뒤, 그다음 6시간마다 본다. 소스에서 켠 앱에는 없다 */
const updateFile = () => path.join(app.getPath('userData'), 'update.json');
function startUpdates(win: BrowserWindow) {
  let auto = true;
  try {auto = (JSON.parse(readFileSync(updateFile(), 'utf8')) as {auto?: boolean}).auto !== false;} catch { /* 처음이면 켬 */ }
  // 검사용 주소는 이 컴퓨터 안의 서버만 받는다
  const test = process.env.PRISM_UPDATE_FEED;
  const updater = new Updater({
    version: app.getVersion(), target: findTarget(app.getPath('exe')), dir: path.join(app.getPath('userData'), 'updates'), auto,
    feed: test?.startsWith('http://127.0.0.1:') ? test : undefined,
    get: (url) => net.fetch(url, {cache: 'no-store'}),
    relaunch: (exe) => app.relaunch(exe ? {execPath: exe, args: process.argv.slice(1)} : undefined),
    quit: () => app.quit(),
    changed: (s) => {if (!win.isDestroyed()) win.webContents.send('update:state', s);},
  });
  ipcMain.handle('update:get', () => updater.state);
  ipcMain.on('update:check', () => void updater.check());
  ipcMain.on('update:apply', () => void updater.apply());
  ipcMain.on('update:page', () => void shell.openExternal(RELEASES_PAGE));
  ipcMain.on('update:auto', (_e, on: unknown) => {
    updater.setAuto(on === true);
    writeFileSync(updateFile(), JSON.stringify({auto: updater.state.auto}));
  });
  const tick = () => {if (updater.state.auto) void updater.check(true);};
  setTimeout(tick, 5000);
  setInterval(tick, 6 * 3600_000);
  app.on('will-quit', () => {if (leaving()) updater.onQuit();});  // 엔진 호스트가 끝난 뒤에 (윈도우는 켜진 실행 파일을 못 바꾼다)
}

/** 시험용: 창과 독 아이콘을 보이지 않고 초점도 뺏지 않는다. 창이 안 보여도 그리기는 그대로 돈다 */
const hidden = process.env.PRISM_EDITOR_HIDDEN === '1';
if (hidden && process.platform === 'darwin') app.setActivationPolicy('accessory');

async function createWindow() {
  protocol.handle('prism', (req) => {
    const file = resolveAppUrl(req.url, pageDir, engineDir);
    if (!file || !existsSync(file)) return new Response('없음', {status: 404});
    return net.fetch(pathToFileURL(file).toString());
  });
  const place = {packaged: app.isPackaged, resources: process.resourcesPath, appRoot, home: app.getPath('home'), appImage: process.env.APPIMAGE};
  try {placeMcpServer(place);} catch (e) {console.warn('MCP 서버를 홈 폴더에 두지 못함', e);}
  const win = new BrowserWindow({
    width: 1600, height: 900, minWidth: 960, minHeight: 600, title: 'Prism Editor', backgroundColor: '#191919', show: !hidden,
    icon: process.platform === 'linux' ? appIcon : undefined,  // 맥·윈도우는 실행 파일의 아이콘을 쓴다
    webPreferences: {preload: path.join(__dirname, 'preload.cjs'), contextIsolation: true, sandbox: true, nodeIntegration: false, backgroundThrottling: !hidden,
      // MCP 다리: AI 클라이언트가 띄운 mcp/server.mjs --token-file <같은 파일>에 127.0.0.1로 붙는다
      additionalArguments: [`--prism-mcp=${Number(process.env.PRISM_MCP_PORT) || 7357}:${readOrCreateToken(defaultTokenFile())}`,
        `--prism-mcp-add=${encodeURIComponent(JSON.stringify(mcpAddCommands(mcpServerFile(place), defaultTokenFile())))}`,
        ...(app.isPackaged ? ['--prism-updates'] : [])]},
  });
  // 페이지 밖으로 나가는 이동과 새 창은 막는다
  win.webContents.on('will-navigate', (e, url) => {if (!url.startsWith('prism://app/')) e.preventDefault();});
  win.webContents.setWindowOpenHandler(() => ({action: 'deny'}));
  mainWindow = win;
  buildMenu(win);
  // 메뉴가 없으면 개발자 도구 단축키도 없어진다
  if (process.platform !== 'darwin') win.webContents.on('before-input-event', (e, k) => {
    if (k.type !== 'keyDown' || !k.control || !k.shift || k.alt || k.code !== 'KeyI') return;
    e.preventDefault();
    win.webContents.toggleDevTools();
  });
  registerIpc(win);
  registerAiTools(win, mcpServerFile(place));
  registerExport(win, {players: app.isPackaged ? path.join(process.resourcesPath, 'players') : path.join(appRoot, 'players'), engine: engineDir, icon: appIcon,
    page: path.join(appRoot, 'dist', 'player'), licenses: path.join(appRoot, 'dist', 'player', 'licenses')}, chosen);
  watchFreezes(win);
  if (app.isPackaged) startUpdates(win);
  await win.loadURL('prism://app/index.html');
}

if (!firstInstance) app.quit();
else app.whenReady().then(() => {
  if (!app.isPackaged && !hidden) app.dock?.setIcon(appIcon);  // 소스에서 켜면 Electron 아이콘이라 바꿔 둔다
  return createWindow();
});
app.on('window-all-closed', () => app.quit());
