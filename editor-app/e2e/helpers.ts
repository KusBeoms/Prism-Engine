// 창 검사 공용: 에디터 띄우기, 명령 부르기, 대화 상자 바꾸기, 화면 사진
// 같은 검사 묶음을 두 화면에서 돈다: PRISM_E2E_TARGET=electron(기본, Electron 창) 또는 browser(브라우저 판, Chromium WebGPU).
// 브라우저 판에서는 파일 열기 = 파일 고르기, 저장 = 내려받기라서 stubDialogs가 그 둘을 디스크 경로로 잇는다.
import {_electron as electron, chromium, type BrowserContext, type Download, type ElectronApplication, type FileChooser, type Page} from '@playwright/test';
import {existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {inflateRawSync} from 'node:zlib';
import {fileURLToPath} from 'node:url';
import {defaultTokenFile, readOrCreateToken} from '../src/main/mcp-token.js';
import {startWebServer, type WebServer} from '../src/main/web-server.js';

export const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const engineDir = process.env.PRISM_ENGINE_DIR ?? path.resolve(root, '..', 'build', 'web', 'engine', 'apps', 'viewer');
const shotDir = process.env.PRISM_SHOT_DIR;
export const target: 'electron' | 'browser' = process.env.PRISM_E2E_TARGET === 'browser' ? 'browser' : 'electron';
export const isBrowser = target === 'browser';
const swiftshader = process.env.PRISM_WEBGPU_SWIFTSHADER ?? (process.platform === 'darwin' ? '0' : '1');
/** 소프트웨어로 그린다: 한 장에 몇 초가 걸려 실시간 조작을 못 한다 */
export const isSoft = isBrowser || swiftshader === '1';

const made: string[] = [];
process.on('exit', () => {
  for (const dir of made) {
    try {
      rmSync(dir, {recursive: true, force: true});
    } catch {}  // 아직 쥐고 있는 프로세스가 있으면 둔다 (윈도우)
  }
});
/** 시험용 임시 폴더. 검사가 끝나면 스스로 지운다 */
export function tempDir(prefix: string): string {
  const dir = mkdtempSync(path.join(tmpdir(), prefix));
  made.push(dir);
  return dir;
}
export const newUserData = () => tempDir('prism-editor-');

/** 띄운 에디터 하나. electron은 Electron 판에서만 있다 */
export interface Session {
  page: Page;
  electron?: ElectronApplication;
  close(): Promise<void>;
  /** 브라우저 판: 지금 잇는 파일 고르기·내려받기 처리 */
  files?: {open: string | null; save: string | null};
}

let server: WebServer | null = null;
// 브라우저 판 WebGPU: 소프트웨어(SwiftShader) Vulkan으로 돈다(engine/tests/web/run_viewer_check.mjs와 같은 깃발). 맥에는 Vulkan이 없어 Metal로 돈다
const WEBGPU_ARGS = process.platform === 'darwin' ? ['--enable-unsafe-webgpu'] : ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-vulkan=swiftshader',
  '--use-webgpu-adapter=swiftshader', '--use-angle=swiftshader', '--disable-vulkan-surface'];

// 소프트웨어 GPU에서는 3D 뷰를 절반 해상도로 그린다. 제 해상도로는 느린 CI에서 한 장에 6초가 걸려 클릭·끌기가 시간을 넘긴다.
// 엔진은 프레임마다 devicePixelRatio를 읽는다. 창 크기와 HTML 화면은 그대로다. 제 해상도 그림은 run_viewer_check.mjs가 본다.
const halfView = () => Object.defineProperty(window, 'devicePixelRatio', {value: 0.5, configurable: true});

async function launchBrowser(userData: string): Promise<{ctx: BrowserContext; page: Page}> {
  server ??= await startWebServer(path.join(root, 'dist', 'app'), engineDir);
  const port = Number(process.env.PRISM_MCP_PORT) || 7357;
  const token = readOrCreateToken(process.env.PRISM_MCP_TOKEN_FILE ?? path.join(userData, 'mcp-token'));
  // 배치는 localStorage에 남으므로 userData 폴더를 브라우저 프로필로 써서 다시 켜도 남게 한다
  const ctx = await chromium.launchPersistentContext(userData, {channel: 'chromium', args: WEBGPU_ARGS,
    viewport: {width: 1600, height: 900}, acceptDownloads: true});
  const page = ctx.pages()[0] ?? await ctx.newPage();
  await page.addInitScript(halfView);
  await page.goto(`${server.url}index.html?mcpToken=${encodeURIComponent(token)}&mcpPort=${port}`);
  return {ctx, page};
}

/** files: 운영체제에서 두 번 눌러 켠 것처럼 실행 인자로 넘길 파일 (Electron만) */
export async function launch(userData: string, files: string[] = []): Promise<{app: Session; page: Page}> {
  let session: Session;
  if (isBrowser) {
    const {ctx, page} = await launchBrowser(userData);
    session = {page, close: () => ctx.close(), files: {open: null, save: null}};
    page.on('filechooser', (fc: FileChooser) => {if (session.files!.open) void fc.setFiles(session.files!.open);});
    page.on('download', async (d: Download) => {
      const to = session.files!.save ?? session.files!.open;
      if (!to) return;
      // 씬 파일은 고른 경로로, 에셋은 그 옆 <이름>.assets/ 폴더로
      const name = d.suggestedFilename();
      const out = /\.(prism|pscene)$/.test(name) ? to : path.join(path.dirname(to), `${path.basename(to, '.pscene')}.assets`, name);
      mkdirSync(path.dirname(out), {recursive: true});
      await d.saveAs(out);
    });
  } else {
    const args = [path.join(root, 'dist', 'main', 'main.cjs'), ...files];
    if (process.getuid?.() === 0) args.unshift('--no-sandbox');
    const app = await electron.launch({
      args, cwd: root,
      // 네이티브 엔진의 자료실·설정도 임시 폴더에: 쓰는 사람의 것을 건드리지 않는다
      env: {...process.env, PRISM_HOME: process.env.PRISM_HOME ?? path.join(userData, 'prism'), PRISM_ENGINE_DIR: engineDir, PRISM_EDITOR_USER_DATA: userData,
        PRISM_MCP_TOKEN_FILE: process.env.PRISM_MCP_TOKEN_FILE ?? path.join(userData, 'mcp-token'),
        PRISM_WEBGPU_SWIFTSHADER: swiftshader,
        // 맥에서는 쓰는 사람 화면에 창을 띄우지 않는다. 보면서 고치려면 PRISM_E2E_SHOW=1
        PRISM_EDITOR_HIDDEN: process.platform === 'darwin' && process.env.PRISM_E2E_SHOW !== '1' ? '1' : '0'},
    });
    session = {page: await app.firstWindow(), electron: app, close: () => app.close()};
    if (swiftshader === '1') {
      await session.page.addInitScript(halfView);  // 다시 불러올 때
      await session.page.evaluate(halfView);       // 이미 뜬 첫 화면
    }
  }
  const page = session.page;
  // 누르기·입력은 Playwright 기본 제한이 30초다. CI의 소프트웨어 GPU에서는 셰이더를 준비하는 동안 화면이 그보다 오래 멈추기도 한다
  page.setDefaultTimeout(90_000);
  page.on('console', (m) => {if (!m.text().startsWith('[engine]')) console.log(`[page] ${m.text()}`);});
  page.on('pageerror', (e) => console.log(`[page error] ${e.stack ?? e.message}`));
  // 3D 뷰 명령(view.*)은 그래픽 장치가 뜬 뒤에 등록된다. 그때까지 기다린다
  await page.waitForFunction(() => {
    const ed = (globalThis as any).prismEditor;
    return ed?.lastStamp?.() != null && ed.engine.list().some((c: any) => c.name === 'view.frame');
  }, null, {timeout: 120_000});
  return {app: session, page};
}

export const call = (page: Page, name: string, args: unknown = {}) =>
  page.evaluate(([n, a]) => (globalThis as any).prismEditor.engine.call(n, a), [name, args] as const);

/** 3D 그림을 보지 않는 검사: 소프트웨어 GPU에서는 3D 뷰를 아주 작고 거칠게 그려, 프레임을 기다리는 단계가 시간을 넘기지 않게 한다 */
export async function drawSmall(page: Page) {
  if (!isSoft) return;
  await call(page, 'render.quality', {profile: 'low'});
  await page.evaluate(() => Object.defineProperty(window, 'devicePixelRatio', {value: 0.1, configurable: true}));
}

export async function treeNames(page: Page): Promise<string[]> {
  const t = await call(page, 'scene.tree') as {nodes: {name: string; children: unknown[]}[]};
  const out: string[] = [];
  const walk = (n: any) => {out.push(n.name); n.children.forEach(walk);};
  t.nodes.forEach(walk);
  return out;
}

/** 열기·저장 대화 상자가 고를 경로. 브라우저 판은 파일 고르기와 내려받기를 그 경로로 잇는다 */
export async function stubDialogs(app: Session, open: string | null, save: string | null) {
  if (!app.electron) {
    app.files = {open, save};
    return;
  }
  await app.electron.evaluate(({dialog}, [o, s]) => {
    dialog.showOpenDialog = (async () => ({canceled: !o, filePaths: o ? [o] : []})) as any;
    dialog.showSaveDialog = (async () => ({canceled: !s, filePath: s ?? undefined})) as any;
  }, [open, save] as const);
}

/** 저장된 파일의 글. 프로젝트(.prism)는 ZIP이라 안의 파일을 모두 풀어 잇는다. 없거나 아직 덜 써졌으면 빈 글 */
export function savedText(file: string): string {
  if (!existsSync(file)) return '';
  const b = readFileSync(file);
  if (b.toString('latin1', 0, 2) !== 'PK') return b.toString('utf8');
  const end = b.lastIndexOf(Buffer.from('PK\x05\x06', 'latin1'));
  if (end < 0) return '';
  let out = '';
  for (let i = 0, at = b.readUInt32LE(end + 16); i < b.readUInt16LE(end + 10); ++i) {
    const local = b.readUInt32LE(at + 42);
    const start = local + 30 + b.readUInt16LE(local + 26) + b.readUInt16LE(local + 28);
    const data = b.subarray(start, start + b.readUInt32LE(at + 20));
    out += (b.readUInt16LE(at + 10) === 8 ? inflateRawSync(data) : data).toString('utf8') + '\n';
    at += 46 + b.readUInt16LE(at + 28) + b.readUInt16LE(at + 30) + b.readUInt16LE(at + 32);
  }
  return out;
}

/** 보여 줄 그림을 남긴다. 검사가 아니므로, CI의 소프트웨어 GPU가 느려 못 찍으면 알리고 넘어간다 */
export async function shot(page: Page, name: string) {
  if (!shotDir) return;
  mkdirSync(shotDir, {recursive: true});
  try {
    await page.screenshot({path: path.join(shotDir, name), timeout: 90_000});
  } catch (e) {
    if ((e as Error).name !== 'TimeoutError') throw e;
    console.warn(`그림을 못 남김(90초 넘김): ${name}`);
  }
}

/** 메뉴 항목 고르기. macOS Electron은 시스템 메뉴바, 그 밖은 창 위 띠의 HTML 메뉴. item은 항목 이름의 일부(앞의 것부터) */
export async function clickMenu(app: Session, page: Page, title: string, item: string) {
  if (process.platform !== 'darwin' || !app.electron) {
    await page.locator('.pr-menu-title', {hasText: title}).click();
    await page.locator('.pr-menu-item', {hasText: item}).first().click();
    return;
  }
  await app.electron.evaluate(({Menu, BrowserWindow}, [t, i]) => {
    const it = Menu.getApplicationMenu()?.items.find((m) => m.label === t)?.submenu?.items.find((x) => x.label.includes(i));
    if (!it) throw new Error(`시스템 메뉴바에 없음: ${t} > ${i}`);
    if (!it.enabled) throw new Error(`꺼진 메뉴: ${t} > ${i}`);
    it.click({}, BrowserWindow.getAllWindows()[0]);
  }, [title, item] as const);
}
