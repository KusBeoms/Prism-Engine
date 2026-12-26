// 3단계 전용 창: 타임라인(애니메이션), 셀 지도(도시), 성능 그래프(성능). 모두 엔진 명령만 부른다.
import {test, expect} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

test('타임라인·셀 지도·성능 그래프', async () => {
  const {app, page} = await launch(newUserData());
  // 성능 그래프: 숫자 판 다섯 개와 프레임 막대
  await page.locator('.pr-workspaces button', {hasText: '성능'}).click();
  await expect(page.locator('.dv-tab', {hasText: '성능 그래프'}).first()).toBeVisible();
  await expect(page.locator('.pr-tile')).toHaveCount(5);
  await shot(page, 'editor-stage3-perf-graph.png');

  // 셀 지도: 셀 수가 보이고, 셀을 내리면 올린 셀 수가 준다
  await page.locator('.pr-workspaces button', {hasText: '도시'}).click();
  await page.locator('.dv-tab', {hasText: '셀 지도'}).first().click();
  const cells = await call(page, 'world.cells') as {cells: {key: string; state: string}[]};
  expect(cells.cells.length).toBeGreaterThan(0);
  const stats = page.locator('.pr-panel-toolbar .pr-badge', {hasText: '올림'}).first();
  await expect(stats).toContainText('셀');
  await shot(page, 'editor-stage3-cell-map.png');

  // 충돌 층: 층을 더하고 표의 칸을 끄면 두 층이 지나간다
  await page.evaluate(() => (globalThis as any).prismEditor.dock.api.addPanel(
    {id: 'f-physics', component: 'f-physics', title: '물리', floating: {width: 460, height: 480}}));
  await page.getByPlaceholder('층 이름').fill('유령');
  await page.getByRole('button', {name: '층 더하기', exact: true}).click();
  const pair = page.locator('.pr-layer-table input[title="유령 · 기본"]');
  await expect(pair).toBeChecked();
  await pair.uncheck();
  const layers = async () => await call(page, 'physics.layer.list') as {layers: string[]; off: string[][]};
  await expect.poll(async () => (await layers()).off).toEqual([['유령', '기본']]);
  await shot(page, 'editor-physics-layers.png');
  await call(page, 'edit.undo');
  await expect(pair).toBeChecked();
  await page.evaluate(() => (globalThis as any).prismEditor.dock.api.getPanel('f-physics').api.close());

  // 타임라인: 상자를 애니메이터로 만들고, 눈금을 누르면 재생 헤드가 그 시각으로
  await page.locator('.pr-workspaces button', {hasText: '애니메이션'}).click();
  await page.locator('.dv-tab', {hasText: '타임라인'}).first().click();
  const made = await call(page, 'scene.create', {name: '움직이는 상자', shape: 'box'}) as {id: number};
  await call(page, 'selection.set', {ids: [made.id], mode: 'replace'});
  await page.locator('button', {hasText: '애니메이터 만들기'}).click();
  await expect(page.locator('.pr-panel-toolbar .pr-badge', {hasText: '클립'})).toBeVisible();
  const canvas = page.locator('.pr-panel:has(button:text("키 찍기")) canvas.pr-graph');
  const box = (await canvas.boundingBox())!;
  await page.mouse.click(box.x + 72 + (box.width - 84) / 2.2 * 0.5, box.y + 10);  // 0.5초쯤
  const info = await call(page, 'anim.info') as {time: number};
  expect(info.time).toBeGreaterThan(0);
  // 사건: 이름을 적고 두면 재생 헤드 자리에 생기고, 한 번 더 누르면 지워진다. 시작할 때 재생할 클립도 고른다
  type Info = {clips: {name: string; events: {time: number; name: string}[]}[]; autoplay: string};
  const anim = async () => await call(page, 'anim.info') as Info;
  await page.getByPlaceholder('사건 이름').fill('step');
  await page.locator('button', {hasText: '사건 두기'}).click();
  await expect.poll(async () => (await anim()).clips[0]!.events.map((e) => e.name)).toEqual(['step']);
  await page.locator('select[title*="autoplay"]').selectOption({index: 1});
  await expect.poll(async () => (await anim()).autoplay).toBe((await anim()).clips[0]!.name);
  await shot(page, 'editor-stage3-timeline.png');
  await page.locator('button', {hasText: '사건 두기'}).click();
  await expect.poll(async () => (await anim()).clips[0]!.events.length).toBe(0);
  await app.close();
});
