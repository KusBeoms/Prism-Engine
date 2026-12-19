// 창 검사 공용: 에디터 띄우기, 명령 부르기, 대화 상자 바꾸기, 화면 사진
import {_electron as electron, type ElectronApplication, type Page} from '@playwright/test';
import {mkdirSync, mkdtempSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {fileURLToPath} from 'node:url';

export const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const engineDir = process.env.PRISM_ENGINE_DIR ?? path.resolve(root, '..', 'build', 'web', 'engine', 'apps', 'viewer');
const shotDir = process.env.PRISM_SHOT_DIR;

export const newUserData = () => mkdtempSync(path.join(tmpdir(), 'prism-editor-'));

export async function launch(userData: string): Promise<{app: ElectronApplication; page: Page}> {
  const args = [path.join(root, 'dist', 'main', 'main.cjs')];
  if (process.getuid?.() === 0) args.unshift('--no-sandbox');
  const app = await electron.launch({
    args, cwd: root,
    env: {...process.env, PRISM_ENGINE_DIR: engineDir, PRISM_EDITOR_USER_DATA: userData,
      PRISM_MCP_TOKEN_FILE: process.env.PRISM_MCP_TOKEN_FILE ?? path.join(userData, 'mcp-token'),
      PRISM_WEBGPU_SWIFTSHADER: process.env.PRISM_WEBGPU_SWIFTSHADER ?? '1'},
  });
  const page = await app.firstWindow();
  page.on('console', (m) => {if (!m.text().startsWith('[engine]')) console.log(`[page] ${m.text()}`);});
  page.on('pageerror', (e) => console.log(`[page error] ${e.message}`));
  await page.waitForFunction(() => (globalThis as any).prismEditor?.lastStamp?.() != null, null, {timeout: 120_000});
  return {app, page};
}

export const call = (page: Page, name: string, args: unknown = {}) =>
  page.evaluate(([n, a]) => (globalThis as any).prismEditor.engine.call(n, a), [name, args] as const);

export async function treeNames(page: Page): Promise<string[]> {
  const t = await call(page, 'scene.tree') as {nodes: {name: string; children: unknown[]}[]};
  const out: string[] = [];
  const walk = (n: any) => {out.push(n.name); n.children.forEach(walk);};
  t.nodes.forEach(walk);
  return out;
}

export async function stubDialogs(app: ElectronApplication, open: string | null, save: string | null) {
  await app.evaluate(({dialog}, [o, s]) => {
    dialog.showOpenDialog = (async () => ({canceled: !o, filePaths: o ? [o] : []})) as any;
    dialog.showSaveDialog = (async () => ({canceled: !s, filePath: s ?? undefined})) as any;
  }, [open, save] as const);
}

export async function shot(page: Page, name: string) {
  if (!shotDir) return;
  mkdirSync(shotDir, {recursive: true});
  await page.screenshot({path: path.join(shotDir, name)});
}
