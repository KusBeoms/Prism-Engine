// 프로젝트 파일(.prism): 씬 둘과 재질·메시·2D 화면을 파일 하나로 저장하고, 에셋 자료실이 빈 새 폴더에서 열어 같은지 본다.
// 연 파일의 스크립트는 사람이 켜기 전에 돌지 않고, 깨진 파일은 까닭을 알리고 지금 씬을 그대로 둔다.
import {test, expect, type Page} from '@playwright/test';
import {existsSync, mkdtempSync, readFileSync, statSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {call, clickMenu, isBrowser, launch, newUserData, shot, stubDialogs, treeNames} from './helpers.js';

const magic = (f: string) => existsSync(f) ? readFileSync(f).subarray(0, 2).toString() : '';
const active = async (page: Page) => (await call(page, 'scene.tree', {depth: 1}) as {scene: string}).scene;
const scenes = async (page: Page) => (await call(page, 'file.status') as {scenes: {name: string; path: string; dirty: boolean}[]}).scenes;

test('프로젝트 하나로 저장하고 빈 자료실에서 연다', async () => {
  const work = mkdtempSync(path.join(tmpdir(), 'prism-project-'));
  const file = path.join(work, '거리.prism');
  let {app, page} = await launch(newUserData());
  const first = await active(page);
  const box = await call(page, 'scene.create', {name: '빨간 상자', shape: 'box'}) as {id: number};
  await call(page, 'ui.screen.add', {name: 'hud'});
  await call(page, 'scene.new', {name: '둘째'});
  await call(page, 'scene.create', {name: '공', shape: 'sphere'});
  await stubDialogs(app, null, file);
  await clickMenu(app, page, '파일', '다른 이름으로 저장');
  await expect.poll(() => magic(file)).toBe('PK');  // 표준 ZIP
  await expect.poll(async () => (await scenes(page)).filter((s) => s.path.endsWith('.prism') && !s.dirty).length).toBe(2);
  expect(box.id).toBeGreaterThan(0);
  await app.close();

  // 다른 컴퓨터처럼: 새 사용자 폴더(자료실도 비었다). Electron은 파일을 두 번 눌러 켠다
  ({app, page} = await launch(newUserData(), isBrowser ? [] : [file]));
  if (isBrowser) {
    await stubDialogs(app, file, null);
    await clickMenu(app, page, '파일', '열기');
  }
  await expect.poll(async () => (await scenes(page)).filter((s) => s.path.endsWith('.prism')).map((s) => s.name).sort()).toEqual([first, '둘째'].sort());
  expect((await scenes(page)).filter((s) => s.dirty)).toEqual([]);
  expect(await treeNames(page)).toContain('공');
  await call(page, 'scene.open', {name: first});
  expect(await treeNames(page)).toContain('빨간 상자');
  await expect(page.locator('.pr-row:visible', {hasText: '빨간 상자'})).toBeVisible();

  // 2D 화면은 보이지만 스크립트는 사람이 켜야 돈다
  await page.locator('.pr-workspaces button', {hasText: '2D 화면'}).click();
  const bench = page.locator('.pr-ui-bench');
  const frame = page.frameLocator('.pr-ui-bench .pr-ui-frame');
  await expect(bench.locator('.pr-ui-trust')).toBeVisible();
  await expect(bench.locator('.pr-ui-node', {hasText: 'main#hud'})).toBeVisible();
  await call(page, 'ui.state.set', {key: 'score', value: 7});
  await page.waitForTimeout(500);
  await expect(frame.locator('#score')).toHaveText('0');
  expect((await scenes(page)).filter((s) => s.dirty)).toEqual([]);  // 보기만 해서는 바뀌지 않는다
  await shot(page, 'editor-project-scripts.png');
  await bench.locator('button', {hasText: '스크립트 켜기'}).click();
  await expect(bench.locator('.pr-ui-trust')).toBeHidden();
  await expect(frame.locator('#score')).toHaveText('7');

  // 고쳐서 그냥 저장하면 같은 파일이 바뀐다
  const before = readFileSync(file);
  await call(page, 'scene.create', {name: '새 기둥', shape: 'cylinder'});
  if (isBrowser) await stubDialogs(app, null, file);
  await page.locator('.pr-status').click({position: {x: 5, y: 5}});
  await page.keyboard.press('Control+s');
  await expect.poll(() => !readFileSync(file).equals(before)).toBe(true);
  await expect.poll(async () => (await scenes(page)).some((s) => s.dirty)).toBe(false);

  // 이 씬만: 글 파일 .pscene
  const alone = path.join(work, '하나.pscene');
  await stubDialogs(app, null, alone);
  await clickMenu(app, page, '파일', '이 씬만 저장');
  await expect.poll(() => existsSync(alone) ? readFileSync(alone, 'utf8') : '').toContain('새 기둥');

  // 깨진 파일: 알리고 지금 씬은 그대로
  const bad = path.join(work, '깨짐.prism');
  writeFileSync(bad, readFileSync(file).subarray(0, statSync(file).size >> 1));
  const names = await treeNames(page), count = (await scenes(page)).length;
  if (app.electron) {  // 켜 둔 채 다른 파일을 두 번 누름
    await app.electron.evaluate(({app: a}, f) => {a.emit('second-instance', {}, [], '/', {files: [f]});}, bad);
  } else {
    await stubDialogs(app, bad, null);
    await clickMenu(app, page, '파일', '열기');
  }
  await expect(page.locator('.pr-status')).toContainText(/file\.open|열기:/);
  await shot(page, 'editor-project-bad.png');
  expect(await treeNames(page)).toEqual(names);
  expect((await scenes(page)).length).toBe(count);
  await app.close();
});
