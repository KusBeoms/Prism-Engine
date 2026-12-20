// 7단계: 2D 화면 창. 창에서 화면을 더하면 MCP(origin "mcp")로 더한 것과 같은 결과이고, 같은 되돌리기 기록에 남는다.
import {test, expect} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

test('2D 화면 창과 MCP가 같은 명령·같은 기록', async () => {
  const {app, page} = await launch(newUserData());
  await page.locator('.pr-workspaces button', {hasText: '2D 화면'}).click();
  const panel = page.locator('.dv-tab', {hasText: '2D 화면'}).first();
  await expect(panel).toBeVisible();
  // 창에서 화면 만들기
  const add = page.locator('.pr-feature-item[data-command="ui.screen.add"]');
  await add.locator('.pr-feature-cmd').click();
  await add.locator('.pr-feature-form input[type="text"]').first().fill('hud');
  await add.locator('button', {hasText: '실행'}).click();
  const list = async () => JSON.stringify(await call(page, 'ui.screen.list'));
  const byPanel = await list();
  expect(byPanel).toContain('"hud"');
  await expect(page.locator('.pr-feature-block[data-command="ui.screen.list"]')).toContainText('1개');
  // 되돌리고 MCP로 같은 일
  await call(page, 'edit.undo');
  expect(await list()).not.toContain('"hud"');
  const r = await page.evaluate(() => (globalThis as any).prismEditor.engine.callAs('ui.screen.add', {name: 'hud'}, 'mcp'));
  expect(r.ok).toBe(true);
  expect(await list()).toBe(byPanel);
  // 게임 상태 값
  await call(page, 'ui.state.set', {key: 'score', value: 42});
  expect(JSON.stringify(await call(page, 'ui.state.get', {key: 'score'}))).toContain('42');
  await shot(page, 'editor-stage7-ui-screens.png');
  await app.close();
});
