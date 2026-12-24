// 앱으로 내보내기 창: 설정(되돌리기), 저장하고 브라우저 판으로 내보내기, 덮어쓰지 않기, AI의 부탁은 창만 연다.
// 내보낸 게임을 켜 보는 것은 e2e/exported.mjs, 다른 운영체제의 묶음 구성은 tests/export.test.ts
import {test, expect} from '@playwright/test';
import {existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {call, clickMenu, isBrowser, launch, newUserData, shot, stubDialogs} from './helpers.js';

test('설정을 정해 브라우저 판으로 내보낸다', async () => {
  const work = mkdtempSync(path.join(tmpdir(), 'prism-export-')), out = path.join(work, '결과');
  mkdirSync(out);
  const {app, page} = await launch(newUserData());
  await call(page, 'scene.create', {name: '상자', shape: 'box'});
  await clickMenu(app, page, '파일', '앱으로 내보내기');
  const panel = page.locator('.pr-export');
  const name = panel.locator('[data-key="name"] input');
  await name.fill('첫 게임');
  await name.press('Enter');
  const settings = async () => await call(page, 'game.settings.get') as {name: string; icon: string};
  await expect.poll(async () => (await settings()).name).toBe('첫 게임');
  await call(page, 'edit.undo');
  await expect(name).toHaveValue('');
  await call(page, 'edit.redo');
  await expect(name).toHaveValue('첫 게임');
  const go = panel.locator('button.primary');
  if (isBrowser) {
    await expect(panel).toContainText('브라우저 판 에디터에서는 내보낼 수 없습니다');
    await expect(go).toBeDisabled();
    await app.close();
    return;
  }

  await panel.locator('input[type=file]').setInputFiles(path.resolve('icons/icon.png'));
  await expect.poll(async () => (await settings()).icon).toContain('icon.png');
  // 이 컴퓨터에 플레이어가 있든 없든 같은 것을 보게 브라우저 판만 고른다
  const boxes = panel.locator('.pr-export-targets label');
  await expect(boxes).toHaveCount(5);
  for (const b of await boxes.locator('input:enabled').all()) await b.uncheck();
  await expect(go).toBeDisabled();
  await boxes.filter({hasText: '브라우저'}).locator('input').check();
  const project = path.join(work, '내 비밀 이름.prism');
  await stubDialogs(app, out, project);
  await go.click();
  await expect(panel.locator('.pr-export-status')).toHaveText('내보냈습니다', {timeout: 120_000});
  await expect(panel.locator('.pr-export-result')).toContainText('웹 서버');
  await shot(page, 'editor-export.png');
  const web = path.join(out, '첫 게임-1.0.0-web');
  expect(JSON.parse(readFileSync(path.join(web, 'game/game.json'), 'utf8'))).toMatchObject({name: '첫 게임', version: '1.0.0'});
  expect(existsSync(path.join(web, 'engine/prism_viewer.wasm'))).toBe(true);
  expect(readFileSync(path.join(web, 'game/game.prism')).includes(work)).toBe(false);
  expect((await call(page, 'game.export.status') as {state: string}).state).toBe('done');

  // 한 번 더: 앞의 것을 두고 옆에 만든다
  await go.click();
  await expect.poll(() => readdirSync(out).sort(), {timeout: 120_000}).toEqual(['첫 게임-1.0.0-web', '첫 게임-1.0.0-web (2)']);

  // AI: 부탁만 된다. 시작은 사람이 누른다
  await expect(go).toBeEnabled();
  const ask = await page.evaluate(() => (globalThis as any).prismEditor.engine.callAs('game.export', {targets: ['web']}, 'mcp'));
  expect(ask.ok).toBe(true);
  await expect(page.locator('.pr-status')).toContainText('AI가 앱으로 내보내기를 부탁했습니다');
  await page.waitForTimeout(1500);
  expect((await call(page, 'game.export.status') as {state: string}).state).toBe('asked');
  expect(readdirSync(out)).toHaveLength(2);
  await app.close();
});
