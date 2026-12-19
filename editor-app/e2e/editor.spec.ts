// 1단계 통과 기준: 씬 열기·저장·되돌리기가 되고, 탭을 끌어 옮긴 배치가 다시 켜도 남는다.
// 엔진 파일 자리: PRISM_ENGINE_DIR(없으면 ../build/web/engine/apps/viewer). 화면 사진은 PRISM_SHOT_DIR에 남긴다.
import {test, expect, _electron as electron, type ElectronApplication, type Page} from '@playwright/test';
import {mkdtempSync, readFileSync, existsSync, mkdirSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {fileURLToPath} from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const engineDir = process.env.PRISM_ENGINE_DIR ?? path.resolve(root, '..', 'build', 'web', 'engine', 'apps', 'viewer');
const shotDir = process.env.PRISM_SHOT_DIR;
const userData = mkdtempSync(path.join(tmpdir(), 'prism-editor-'));
const work = mkdtempSync(path.join(tmpdir(), 'prism-work-'));

async function launch(): Promise<{app: ElectronApplication; page: Page}> {
  const args = [path.join(root, 'dist', 'main', 'main.cjs')];
  if (process.getuid?.() === 0) args.unshift('--no-sandbox');
  const app = await electron.launch({
    args, cwd: root,
    env: {...process.env, PRISM_ENGINE_DIR: engineDir, PRISM_EDITOR_USER_DATA: userData,
      PRISM_WEBGPU_SWIFTSHADER: process.env.PRISM_WEBGPU_SWIFTSHADER ?? '1'},
  });
  const page = await app.firstWindow();
  page.on('console', (m) => console.log(`[page] ${m.text()}`));
  page.on('pageerror', (e) => console.log(`[page error] ${e.message}`));
  await page.setViewportSize({width: 1600, height: 900}).catch(() => {});
  // 엔진이 뜨고 첫 변경 묶음이 올 때까지
  await page.waitForFunction(() => (globalThis as any).prismEditor?.lastStamp?.() != null, null, {timeout: 120_000});
  return {app, page};
}

const call = (page: Page, name: string, args: unknown = {}) =>
  page.evaluate(([n, a]) => (globalThis as any).prismEditor.engine.call(n, a), [name, args] as const);
const treeNames = async (page: Page) => {
  const t = await call(page, 'scene.tree') as {nodes: {name: string; children: unknown[]}[]};
  const out: string[] = [];
  const walk = (n: any) => {out.push(n.name); n.children.forEach(walk);};
  t.nodes.forEach(walk);
  return out;
};
async function stubDialogs(app: ElectronApplication, open: string | null, save: string | null) {
  await app.evaluate(({dialog}, [o, s]) => {
    dialog.showOpenDialog = (async () => ({canceled: !o, filePaths: o ? [o] : []})) as any;
    dialog.showSaveDialog = (async () => ({canceled: !s, filePath: s ?? undefined})) as any;
  }, [open, save] as const);
}
async function shot(page: Page, name: string) {
  if (!shotDir) return;
  mkdirSync(shotDir, {recursive: true});
  await page.screenshot({path: path.join(shotDir, name)});
}

test('창 틀, 엔진 캔버스, 열기·저장·되돌리기, 배치 남기기', async () => {
  let {app, page} = await launch();

  // 창 틀: 메뉴·툴바·기본 창들과 3D 뷰 캔버스
  for (const title of ['3D 뷰', '인스펙터', '아웃라이너', '에셋'])
    await expect(page.locator('.dv-tab', {hasText: title}).first()).toBeVisible();
  await expect(page.locator('.pr-menubar')).toContainText('파일');
  const box = await page.locator('#canvas').boundingBox();
  expect(box && box.width > 300 && box.height > 200).toBeTruthy();
  // 기본 배치 비율(왼쪽 23%, 오른쪽 28%, 아래 26%)에 가까운가
  const widthOf = async (title: string) => (await page.locator('.dv-groupview', {has: page.locator('.dv-tab', {hasText: title})}).first().boundingBox())!;
  const dockBox = (await page.locator('.pr-dock').boundingBox())!;
  const ratio = (v: number, total: number) => Math.round((v / total) * 100);
  console.log('비율', ratio((await widthOf('아웃라이너')).width, dockBox.width), ratio((await widthOf('인스펙터')).width, dockBox.width),
    ratio((await widthOf('에셋')).height, dockBox.height));
  expect(Math.abs(ratio((await widthOf('인스펙터')).width, dockBox.width) - 28)).toBeLessThanOrEqual(3);

  // 엔진이 3D 뷰를 그렸는가: 캔버스가 한 가지 색이 아니다
  const colors = await page.evaluate(() => new Promise<number>((resolve) => requestAnimationFrame(() => {
    const c = document.getElementById('canvas') as HTMLCanvasElement;
    const img = new Image();
    img.onload = () => {
      const t = document.createElement('canvas'); t.width = 64; t.height = 36;
      const g = t.getContext('2d')!; g.drawImage(img, 0, 0, 64, 36);
      const d = g.getImageData(0, 0, 64, 36).data; const set = new Set<number>();
      for (let i = 0; i < d.length; i += 4) set.add((d[i] >> 4) << 8 | (d[i + 1] >> 4) << 4 | (d[i + 2] >> 4));
      resolve(set.size);
    };
    img.src = c.toDataURL();
  })));
  console.log('캔버스 색 수(16단계)', colors);
  expect(colors).toBeGreaterThan(8);

  // 노드 만들기 → 아웃라이너에 보임(변경 토픽) → 다른 이름으로 저장
  await call(page, 'scene.create', {name: 'E2E 상자', shape: 'box'});
  await expect(page.locator('.pr-row', {hasText: 'E2E 상자'})).toBeVisible();
  await expect(page.locator('.pr-component-header').first()).toBeVisible();
  const scenePath = path.join(work, 'e2e.pscene');
  await stubDialogs(app, null, scenePath);
  await page.locator('.pr-menu-title', {hasText: '파일'}).click();
  await page.locator('.pr-menu-item', {hasText: '다른 이름으로 저장'}).click();
  await expect.poll(() => existsSync(scenePath)).toBeTruthy();
  expect(readFileSync(scenePath, 'utf8')).toContain('E2E 상자');
  await shot(page, 'editor-stage1.png');

  // 되돌리기: 창(캔버스 밖)에서 Ctrl+Z
  await page.locator('.pr-menubar').click({position: {x: 400, y: 5}});
  await page.keyboard.press('Control+z');
  await expect(page.locator('.pr-row', {hasText: 'E2E 상자'})).toHaveCount(0);
  expect(await treeNames(page)).not.toContain('E2E 상자');
  await page.keyboard.press('Control+Shift+z');
  await expect(page.locator('.pr-row', {hasText: 'E2E 상자'})).toBeVisible();

  // 탭 끌어 옮기기: "되돌리기 기록" 탭을 인스펙터 창 아래쪽으로
  const tab = page.locator('.dv-tab', {hasText: '되돌리기 기록'});
  const inspectorBody = page.locator('.dv-groupview', {has: page.locator('.dv-tab', {hasText: '인스펙터'})}).locator('.dv-content-container');
  const ib = (await inspectorBody.boundingBox())!;
  await tab.dragTo(inspectorBody, {targetPosition: {x: ib.width / 2, y: ib.height - 10}});
  const sameGroup = () => page.evaluate(() => {
    const api = (globalThis as any).prismEditor.dock.api;
    return api.getPanel('history').group.id === api.getPanel('inspector').group.id;
  });
  const groupsAfterDrag = await page.evaluate(() => (globalThis as any).prismEditor.dock.api.groups.length);
  console.log('끈 뒤 묶음 수', groupsAfterDrag, '인스펙터와 같은 묶음', await sameGroup());
  const historyGroupId = await page.evaluate(() => (globalThis as any).prismEditor.dock.api.getPanel('history').group.id);
  const projectGroupId = await page.evaluate(() => (globalThis as any).prismEditor.dock.api.getPanel('project').group.id);
  expect(historyGroupId).not.toBe(projectGroupId);  // 아래 독에서 빠져나왔다
  const layoutBefore = await page.evaluate(async () => {
    const ed = (globalThis as any).prismEditor; await ed.dock.flush();
    return ed.dock.api.panels.map((p: any) => `${p.id}@${p.group.api.location.type}:${p.group.panels.map((q: any) => q.id).join(',')}`).sort();
  });
  await app.close();

  // 다시 켜면 같은 배치
  ({app, page} = await launch());
  const layoutAfter = await page.evaluate(() => (globalThis as any).prismEditor.dock.api.panels
    .map((p: any) => `${p.id}@${p.group.api.location.type}:${p.group.panels.map((q: any) => q.id).join(',')}`).sort());
  expect(layoutAfter).toEqual(layoutBefore);

  // 저장한 파일 열기
  await stubDialogs(app, scenePath, null);
  await page.locator('.pr-menu-title', {hasText: '파일'}).click();
  await page.locator('.pr-menu-item', {hasText: '열기'}).click();
  await expect(page.locator('.pr-row', {hasText: 'E2E 상자'})).toBeVisible();
  // 고쳐서 저장(같은 경로) → 파일에 새 이름
  await call(page, 'scene.create', {name: 'E2E 두번째', shape: 'sphere'});
  await page.locator('.pr-menubar').click({position: {x: 400, y: 5}});
  await page.keyboard.press('Control+s');
  await expect.poll(() => readFileSync(scenePath, 'utf8').includes('E2E 두번째')).toBeTruthy();
  await app.close();
});
