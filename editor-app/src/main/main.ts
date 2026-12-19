// Electron main: 창, 운영체제 메뉴, 파일 읽기·쓰기, 배치 저장, 페이지·엔진 파일 내주기(prism://app/).
// 페이지는 contextIsolation·sandbox를 켜고 nodeIntegration을 끈 채로 띄운다. 파일은 사용자가 대화 상자에서 고른
// 씬 파일과 그 옆 <이름>.assets/ 폴더만 다룬다.
import {app, BrowserWindow, dialog, ipcMain, Menu, net, protocol, type MenuItemConstructorOptions} from 'electron';
import {promises as fsp, existsSync} from 'node:fs';
import * as path from 'node:path';
import {pathToFileURL} from 'node:url';
import {connect} from 'node:net';
import {isInside, resolveAppUrl, sceneWriteTargets} from './paths.js';
import {defaultTokenFile, readOrCreateToken} from './mcp-token.js';

const appRoot = path.resolve(__dirname, '..', '..');          // editor-app/
const pageDir = path.join(appRoot, 'dist', 'app');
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
/** 이번 실행에서 사용자가 대화 상자로 고른 씬 파일들. 여기 있는 곳에만 쓴다. */
const chosen = new Set<string>();

function send(win: BrowserWindow | null, action: string) {
  win?.webContents.send('menu', action);
}

function buildMenu(win: BrowserWindow) {
  const item = (label: string, action: string, accelerator?: string): MenuItemConstructorOptions =>
    ({label, accelerator, click: () => send(win, action)});
  const template: MenuItemConstructorOptions[] = [
    ...(process.platform === 'darwin' ? [{role: 'appMenu' as const}] : []),
    {label: '파일', submenu: [
      item('새 씬', 'file.new', 'CmdOrCtrl+N'), item('열기…', 'file.open', 'CmdOrCtrl+O'), {type: 'separator'},
      item('저장', 'file.save', 'CmdOrCtrl+S'), item('다른 이름으로 저장…', 'file.saveAs', 'CmdOrCtrl+Shift+S'),
      {type: 'separator'}, item('모델 가져오기…', 'file.import'), item('모델 내보내기…', 'file.export'),
      {type: 'separator'}, process.platform === 'darwin' ? {role: 'close'} : {role: 'quit', label: '끝내기'},
    ]},
    // 되돌리기는 엔진 기록 하나를 쓴다. 글 입력 칸의 잘라내기·붙이기는 운영체제 역할 그대로.
    {label: '편집', submenu: [
      item('되돌리기', 'edit.undo', 'CmdOrCtrl+Z'), item('다시 하기', 'edit.redo', 'CmdOrCtrl+Shift+Z'), {type: 'separator'},
      {role: 'cut', label: '잘라내기'}, {role: 'copy', label: '복사'}, {role: 'paste', label: '붙여넣기'},
    ]},
    {label: '창', submenu: [item('배치 되돌리기', 'layout.reset'), {type: 'separator'},
      {role: 'toggleDevTools', label: '개발자 도구'}, {role: 'minimize', label: '최소화'}]},
  ];
  Menu.setApplicationMenu(Menu.buildFromTemplate(template));
}

async function readSceneSet(scenePath: string) {
  const dir = path.dirname(scenePath);
  const name = path.basename(scenePath);
  const files = [{rel: name, bytes: new Uint8Array(await fsp.readFile(scenePath))}];
  const assets = path.join(dir, `${name.replace(/\.pscene$/, '')}.assets`);
  const walk = async (abs: string, rel: string) => {
    for (const e of await fsp.readdir(abs, {withFileTypes: true})) {
      const a = path.join(abs, e.name), r = `${rel}/${e.name}`;
      if (e.isDirectory()) await walk(a, r);
      else if (e.isFile()) files.push({rel: r, bytes: new Uint8Array(await fsp.readFile(a))});
    }
  };
  if (existsSync(assets)) await walk(assets, path.basename(assets));
  return {path: scenePath, name, files};
}

function registerIpc(win: BrowserWindow) {
  ipcMain.handle('layout:load', async () => {
    try {return JSON.parse(await fsp.readFile(layoutFile(), 'utf8'));} catch {return null;}
  });
  ipcMain.handle('layout:save', async (_e, layout: unknown) => {
    await fsp.mkdir(path.dirname(layoutFile()), {recursive: true});
    await fsp.writeFile(layoutFile(), JSON.stringify(layout));
  });
  ipcMain.handle('file:pick-open', async () => {
    const r = await dialog.showOpenDialog(win, {properties: ['openFile'], filters: [{name: 'Prism 씬', extensions: ['pscene']}]});
    if (r.canceled || !r.filePaths[0]) return null;
    const p = path.resolve(r.filePaths[0]);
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
    const r = await dialog.showSaveDialog(win, {defaultPath: path.basename(String(suggested || 'scene.pscene')),
      filters: [{name: 'Prism 씬', extensions: ['pscene']}]});
    if (r.canceled || !r.filePath) return null;
    let p = path.resolve(r.filePath);
    if (!p.endsWith('.pscene')) p += '.pscene';
    chosen.add(p);
    return p;
  });
  ipcMain.handle('file:write', async (_e, target: string, files: {rel: string; bytes: Uint8Array}[]) => {
    const scene = path.resolve(String(target));
    if (!chosen.has(scene)) throw new Error('대화 상자로 고른 파일에만 쓸 수 있음');
    for (const f of files) {
      const out = sceneWriteTargets(scene, String(f.rel));
      if (!out || !isInside(path.dirname(scene), out)) throw new Error(`씬 파일과 에셋 폴더 밖에는 쓰지 않음: ${f.rel}`);
      await fsp.mkdir(path.dirname(out), {recursive: true});
      await fsp.writeFile(out, Buffer.from(f.bytes));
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
  ipcMain.on('window:title', (_e, title: string) => win.setTitle(String(title)));
}

async function createWindow() {
  protocol.handle('prism', (req) => {
    const file = resolveAppUrl(req.url, pageDir, engineDir);
    if (!file || !existsSync(file)) return new Response('없음', {status: 404});
    return net.fetch(pathToFileURL(file).toString());
  });
  const win = new BrowserWindow({
    width: 1600, height: 900, minWidth: 960, minHeight: 600, title: 'Prism Editor', backgroundColor: '#191919',
    webPreferences: {preload: path.join(__dirname, 'preload.cjs'), contextIsolation: true, sandbox: true, nodeIntegration: false,
      // MCP 다리: AI 클라이언트가 띄운 mcp/server.mjs --token-file <같은 파일>에 127.0.0.1로 붙는다
      additionalArguments: [`--prism-mcp=${Number(process.env.PRISM_MCP_PORT) || 7357}:${readOrCreateToken(defaultTokenFile())}`]},
  });
  // 페이지 밖으로 나가는 이동과 새 창은 막는다
  win.webContents.on('will-navigate', (e, url) => {if (!url.startsWith('prism://app/')) e.preventDefault();});
  win.webContents.setWindowOpenHandler(() => ({action: 'deny'}));
  buildMenu(win);
  registerIpc(win);
  await win.loadURL('prism://app/index.html');
}

app.whenReady().then(createWindow);
app.on('window-all-closed', () => app.quit());
