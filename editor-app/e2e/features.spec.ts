// 3단계 기능 창과 작업 공간: 작업 공간 탭을 바꾸면 그 일의 기능 창이 열리고, 배치는 공간마다 남는다.
// 기능 창에서 명령을 부른 결과와 같은 명령을 MCP(origin "mcp")로 부른 결과가 같은 씬 JSON을 만든다.
import {test, expect, type Page} from '@playwright/test';
import {call, clickMenu, launch, newUserData, shot} from './helpers.js';

// 씬 상태 비교: 노드 나무와 레이어 표
const sceneJson = async (page: Page) => JSON.stringify([await call(page, 'scene.tree', {flags: true}), await call(page, 'layer.get')]);

test('작업 공간 탭과 기능 창', async () => {
  const userData = newUserData();
  let {app, page} = await launch(userData);
  for (const [ws, panel] of [['조명', '광원·그리기'], ['도시', '도시·지형'], ['애니메이션', '애니메이션'], ['성능', '성능']]) {
    await page.locator('.pr-workspaces button', {hasText: ws}).click();
    await expect(page.locator('.dv-tab', {hasText: panel}).first()).toBeVisible();
  }
  // 성능 창의 상태(perf.stats)가 보인다. 성능 공간은 성능 그래프가 앞에 있어 성능 탭을 누른다
  await page.locator('.dv-tab').filter({hasText: /^성능$/}).first().click();
  await expect(page.locator('.pr-feature-status .pr-feature-block[data-command="perf.stats"] .pr-kv')).toBeVisible();
  // 공간을 바꿔도 3D 뷰가 계속 그린다
  const canvasOk = await page.evaluate(() => !!document.querySelector('#canvas') && (document.querySelector('#canvas') as HTMLCanvasElement).width > 0);
  expect(canvasOk).toBe(true);

  // 조명 창에서 광원 만들기(만들기 메뉴 대신 light 묶음 명령은 놓인 광원을 다룬다): 광원을 만들고 light.list 상태에 보인다
  await page.locator('.pr-workspaces button', {hasText: '조명'}).click();
  await call(page, 'scene.create', {name: '창 광원', shape: 'light'});
  // 사람이 쓰는 칸이 앞에 있는 창은 상태 값과 명령 목록을 접어 둔다
  const lightPanel = page.locator('.pr-panel', {has: page.locator('.pr-render')});
  await lightPanel.locator('summary', {hasText: '자세한 값'}).click();
  await lightPanel.locator('summary', {hasText: '모든 명령'}).click();
  await expect(page.locator('.pr-feature-status .pr-feature-block[data-command="light.list"]')).toBeVisible();
  // 기능 창에서 명령 부르기: render.quality를 열어 실행 → 결과가 보인다
  const item = page.locator('.pr-feature-item[data-command="render.info"]');
  await item.locator('.pr-feature-cmd').click();
  await item.locator('button', {hasText: '보기'}).click();
  await expect(item.locator('.pr-feature-out')).not.toBeEmpty();
  // 값 이름은 영어 키가 아니라 명령 스키마(x-result)의 한국어 제목이다
  const names = await item.locator('.pr-feature-out > .pr-kv > dt').allInnerTexts();
  expect(names.length).toBeGreaterThan(5);
  expect(names.filter((n) => !/[가-힣]/.test(n))).toEqual([]);
  await shot(page, 'editor-stage3-features.png');

  // 같은 일을 창과 MCP로: 창에서 layer.add → 되돌림 → MCP로 layer.add → 씬 JSON이 같다
  await page.locator('.pr-workspaces button', {hasText: '편집'}).click();
  await clickMenu(app, page, '창', '레이어');
  const add = page.locator('.pr-feature-item[data-command="layer.add"]');
  await add.locator('.pr-feature-cmd').click();
  await add.locator('.pr-feature-form input[type="text"]').first().fill('배경');
  await add.locator('button', {hasText: '실행'}).click();
  const byPanel = await sceneJson(page);
  await call(page, 'edit.undo');
  const r = await page.evaluate(() => (globalThis as any).prismEditor.engine.callAs('layer.add', {name: '배경'}, 'mcp'));
  expect(r.ok).toBe(true);
  expect(await sceneJson(page)).toBe(byPanel);

  // 공간마다 배치가 남는다: 조명 공간에서 광원 창을 닫고 다시 켜도 닫힌 채
  await page.locator('.pr-workspaces button', {hasText: '조명'}).click();
  await page.locator('.dv-tab', {hasText: '광원·그리기'}).locator('.dv-default-tab-action').click();
  await page.evaluate(() => (globalThis as any).prismEditor.dock.flush());
  await app.close();
  ({app, page} = await launch(userData));
  await expect(page.locator('.pr-workspaces button[aria-pressed="true"]')).toHaveText('조명');
  await expect(page.locator('.dv-tab', {hasText: '광원·그리기'})).toHaveCount(0);
  await page.locator('.pr-workspaces button', {hasText: '도시'}).click();
  await expect(page.locator('.dv-tab', {hasText: '도시·지형'}).first()).toBeVisible();
  await app.close();
});
