// 입자·물·불 패널: 고른 노드를 따라가는 칸, 여럿을 골랐을 때, 미리 설정, "터뜨리기·다시 시작" 단추.
// 막대를 한 번 끈 것은 기록 한 줄이고, MCP(origin "mcp")로 바꾼 값도 바로 보인다.
import {test, expect, type Page} from '@playwright/test';
import {call, clickMenu, launch, newUserData, shot} from './helpers.js';

const position = async (page: Page) => ((await call(page, 'edit.history')) as {position: number}).position;
const values = async (page: Page, id: number, component: string) =>
  ((await call(page, 'scene.node', {id})) as {components: Record<string, Record<string, unknown>>}).components[component];
const openTab = async (page: Page, title: string) => {
  await page.locator('.dv-tab', {hasText: title}).first().click();
};

test('입자 패널: 고른 방출기를 따라가고, 터뜨리기·다시 시작은 기록에 남지 않는다', async () => {
  const {app, page} = await launch(newUserData());
  await clickMenu(app, page, '창', '입자');
  await openTab(page, '입자');
  const panel = page.locator('.pr-effect[data-component="particle_emitter"]');
  await expect(panel).toContainText('씬에 입자 방출기가 없음');
  await expect(panel.locator('[data-key="rate"]')).toBeHidden();
  await expect(panel.locator('button', {hasText: '터뜨리기'})).toBeDisabled();

  // 만들면 골라지고 칸이 나온다
  await panel.locator('button', {hasText: '입자 방출기 만들기'}).click();
  const a = ((await call(page, 'selection.get')) as {ids: number[]}).ids[0];
  await expect(panel.locator('button[data-preset="smoke"]')).toHaveAttribute('aria-pressed', 'true');
  await panel.locator('button[data-preset="fire"]').click();
  expect((await values(page, a, 'particle_emitter')).preset).toBe('fire');

  // 막대 끌기 = 기록 한 줄
  const before = await position(page);
  const bar = panel.locator('[data-key="lifetime"] input[type="range"]');
  await bar.scrollIntoViewIfNeeded();
  const box = (await bar.boundingBox())!;
  await page.mouse.move(box.x + box.width * 0.3, box.y + box.height / 2);
  await page.mouse.down();
  for (const f of [0.4, 0.5, 0.6]) await page.mouse.move(box.x + box.width * f, box.y + box.height / 2);
  await page.mouse.up();
  expect((await values(page, a, 'particle_emitter')).lifetime as number).toBeGreaterThan(10);
  expect(await position(page)).toBe(before + 1);

  // 터뜨리기·다시 시작
  await panel.locator('button', {hasText: /^터뜨리기$/}).click();
  await panel.locator('button', {hasText: /^다시 시작$/}).click();
  expect(await position(page)).toBe(before + 1);

  // 둘을 고르면 다른 값은 —, 바꾸면 둘 다 바뀐다. MCP가 바꾼 값도 보인다
  const b = ((await call(page, 'scene.create', {shape: 'particle_emitter', name: '둘째'})) as {id: number}).id;
  const rate = panel.locator('[data-key="rate"] input[type="number"]');
  await call(page, 'scene.set', {ids: [b], component: 'particle_emitter', key: 'rate', value: 33});
  await expect(rate).toHaveValue('33');
  await call(page, 'selection.set', {ids: [a, b]});
  await expect(rate).toHaveValue('');
  await expect(rate).toHaveAttribute('placeholder', '—');
  await rate.fill('50');
  await rate.press('Enter');
  expect((await values(page, a, 'particle_emitter')).rate).toBe(50);
  expect((await values(page, b, 'particle_emitter')).rate).toBe(50);
  await page.evaluate((id) => (globalThis as any).prismEditor.engine.callAs('scene.set', {ids: [id], component: 'particle_emitter', key: 'rate', value: 7}, 'mcp'), b);
  await panel.locator('.pr-fx-list button', {hasText: '둘째'}).click();
  await expect(rate).toHaveValue('7');

  // 상자를 고르면 칸이 사라지고, 방출기와 상자를 함께 고르면 방출기만 따라간다
  const c = ((await call(page, 'scene.create', {shape: 'box'})) as {id: number}).id;
  await expect(rate).toBeHidden();
  await call(page, 'selection.set', {ids: [c, a]});
  await expect(rate).toHaveValue('50');
  await shot(page, 'editor-particles.png');
  await app.close();
});

test('물 패널과 불 패널', async () => {
  const {app, page} = await launch(newUserData());
  await page.locator('.pr-workspaces button', {hasText: '애니메이션'}).click();
  await page.locator('.dv-tab').filter({hasText: /^물$/}).first().click();
  const water = page.locator('.pr-effect[data-component="water"]');
  await water.locator('button', {hasText: '물 만들기'}).click();
  const w = ((await call(page, 'selection.get')) as {ids: number[]}).ids[0];
  await water.locator('button[data-preset="river"]').click();
  expect(await values(page, w, 'water')).toMatchObject({kind: 'river', preset: 'river'});
  // 고르기 칸은 한국어 이름을 보인다
  await expect(water.locator('[data-key="kind"] option:checked')).toHaveText('강');
  // 그리기를 꺼도 칸은 남아 다시 켤 수 있다
  const on = water.locator('[data-key="enabled"] input');
  await on.uncheck();
  await expect(on).toBeVisible();
  expect((await values(page, w, 'water')).enabled).toBe(false);
  await on.check();
  // 판 강을 곡선 강으로: 점 칸으로 물길을 휘고, 끼우고, 뺀다
  await water.locator('button', {hasText: '곡선 강으로 바꾸기'}).click();
  const rows = water.locator('.pr-river-point');
  await expect(rows).toHaveCount(3);
  const line = async () => ((await call(page, 'curve.info', {id: w})) as {points: number[][]}).points;
  const x = water.getByLabel('점 2 x');
  await x.fill('6');
  await x.press('Tab');
  expect((await line())[1][0]).toBe(6);
  await rows.nth(2).getByTitle('이 점 뒤에 점 끼우기').click();
  await expect(rows).toHaveCount(4);
  await rows.nth(3).getByTitle('이 점 빼기').click();
  await expect(rows).toHaveCount(3);
  const width = water.locator('[data-key="width"] input[type="number"]');
  await width.fill('5');
  await width.press('Enter');
  expect(await values(page, w, 'water')).toMatchObject({kind: 'river', width: 5});
  await shot(page, 'editor-water.png');

  await openTab(page, '불·폭발·자국');
  const fire = page.locator('.pr-effect[data-component="fire"]');
  await fire.locator('button', {hasText: '불 영역 만들기'}).click();
  type Info = {explosions: {size: number}[]; decals: {by_kind: Record<string, number>}; fires: {burning: number; burnt: number}[]};
  const info = async () => (await call(page, 'fx.info')) as Info;
  const undo = await position(page);
  await fire.locator('button', {hasText: '불 붙이기'}).click();
  expect((await info()).fires[0].burning).toBeGreaterThan(0);
  await expect(fire.locator('.pr-fx-list')).toContainText(/타는 칸 [1-9]/);
  // 폭발 크기 칸은 명령을 부르지 않고 단추의 인자만 바꾼다
  const size = fire.locator('[data-command="fx.explode"][data-key="size"] input[type="number"]');
  await size.fill('7');
  await size.press('Enter');
  expect((await info()).explosions).toHaveLength(0);
  await fire.locator('button', {hasText: /^터뜨리기$/}).click();
  expect((await info()).explosions[0].size).toBe(7);
  await shot(page, 'editor-fire.png');
  await fire.locator('button', {hasText: /^다시 시작$/}).click();
  expect((await info()).fires[0]).toMatchObject({burning: 0, burnt: 0});
  await fire.locator('button', {hasText: '모두 지우기'}).click();
  expect((await info()).explosions).toHaveLength(0);
  expect(await position(page)).toBe(undo);
  await app.close();
});
