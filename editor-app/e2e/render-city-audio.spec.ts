// 그리기·도시·소리 패널: 방식·품질 단추, 고른 도로의 단면·차선과 건물 스타일, 바탕 소리·잔향 칸.
import {test, expect, type Page} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

const position = async (page: Page) => ((await call(page, 'edit.history')) as {position: number}).position;
const workspace = async (page: Page, name: string, tab: string) => {
  await page.locator('.pr-workspaces button', {hasText: name}).click();
  await page.locator('.dv-tab', {hasText: tab}).first().click();
};
/** 막대를 a에서 b까지 끈다 */
async function drag(page: Page, sel: ReturnType<Page['locator']>, a: number, b: number) {
  await sel.scrollIntoViewIfNeeded();
  const box = (await sel.boundingBox())!;
  const y = box.y + box.height / 2;
  await page.mouse.move(box.x + box.width * a, y);
  await page.mouse.down();
  for (const t of [0.3, 0.6, 1]) await page.mouse.move(box.x + box.width * (a + (b - a) * t), y);
  await page.mouse.up();
}

test('그리기 패널: 방식·품질 단추와 값 칸', async () => {
  const {app, page} = await launch(newUserData());
  await workspace(page, '조명', '광원·그리기');
  const p = page.locator('.pr-render');
  await expect(p.locator('button[data-value="raster"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(p.locator('[data-key="rt_reflections"]')).toBeHidden();
  await p.locator('button[data-value="raytracing"]').click();
  expect(((await call(page, 'render.mode')) as {mode: string}).mode).toBe('raytracing');
  await expect(p.locator('[data-key="rt_reflections"]')).toBeVisible();
  await p.locator('button[data-value="high"]').click();
  const m = (await call(page, 'render.mode')) as {quality: string};
  expect(m.quality).toBe('high');
  await expect(p.locator('button[data-value="high"]')).toHaveAttribute('aria-pressed', 'true');
  await p.locator('button[data-value="raster"]').click();
  // 사진은 가벼운 설정에서: CI의 소프트웨어 GPU는 레이트레이싱 + 높음으로 한 장에 90초를 넘긴다
  await p.locator('button[data-value="web"]').click();
  await shot(page, 'editor-render.png');
  await p.locator('button[data-value="high"]').click();
  await expect(p.locator('[data-key="tonemap"] option').nth(2)).toHaveText('중립');
  // 자동 노출 칸은 켰을 때만
  const auto = p.locator('[data-key="auto_exposure"] input');
  await auto.setChecked(false);
  await expect(p.locator('[data-key="auto_key"]')).toBeHidden();
  const before = await position(page);
  await drag(page, p.locator('[data-key="bloom"] input[type="range"]'), 0.2, 0.7);
  expect(await position(page)).toBe(before + 1);
  await app.close();
});

test('도시 패널: 고른 도로의 단면·차선, 고른 건물의 스타일', async () => {
  const {app, page} = await launch(newUserData());
  await call(page, 'city.new', {from: 'empty', size: 400});
  const road = ((await call(page, 'city.road.add', {pts: [[-150, 0], [150, 0]], profile: '2lane'})) as {road: string}).road;
  await workspace(page, '도시', '도시·지형');
  const p = page.locator('.pr-city');
  await expect(p.locator('[data-key="profile"]')).toBeHidden();
  await p.locator('button[data-tool="road_edit"]').click();
  await expect(p.locator('button[data-tool="road_edit"]')).toHaveAttribute('aria-pressed', 'true');

  await expect(page.locator('.pr-vt select[title="도시 편집 도구"]')).toHaveValue('road_edit');

  // 3D 뷰(또는 AI)가 도로를 고르면 패널이 따라간다
  await call(page, 'view.city', {road});
  const profile = p.locator('[data-key="profile"] select');
  await expect(profile).toHaveValue('"2lane"');
  await expect(profile.locator('option:checked')).toHaveText('2차선');
  await profile.selectOption('"4lane"');
  const info = async () => (await call(page, 'city.road.info', {road})) as Record<string, unknown>;
  expect((await info()).profile).toBe('4lane');
  // 막대는 놓을 때 한 번만 도시를 다시 짓는다
  const before = await position(page);
  await drag(page, p.locator('[data-key="sidewalk"] input[type="range"]'), 0.1, 0.6);
  expect(await position(page)).toBe(before + 1);
  const walk = (await info()).sidewalk as number;
  expect(walk).toBeGreaterThan(5);
  await expect(p.locator('[data-key="sidewalk"] input[type="number"]')).toHaveValue(String(walk));
  await p.locator('[data-key="one_way"] input').check();
  expect((await info()).one_way).toBe(true);
  await shot(page, 'editor-city.png');
  await p.locator('button', {hasText: '도로 지우기'}).click();
  await expect(profile).toBeHidden();
  await call(page, 'edit.undo');

  // 예시 도시의 건물 하나
  await call(page, 'city.new', {from: 'sample'});
  const id = await page.evaluate(() => {
    const e = (globalThis as any).prismEditor.engine;
    for (let x = -150; x <= 150; x += 4) for (let z = -150; z <= 150; z += 4) {
      const r = e.call('city.building.pick', {at: [x, z]});
      if (r.found) return r.building.id as string;
    }
    return '';
  });
  expect(id).not.toBe('');
  await call(page, 'view.city', {building: id});
  const style = p.locator('[data-key="style"] select');
  await expect(style).toBeVisible();
  await style.selectOption('"shop"');
  expect(((await call(page, 'city.building.info', {id})) as {style: string}).style).toBe('shop');
  await app.close();
});

test('소리 패널: 바탕 소리와 잔향', async () => {
  const {app, page} = await launch(newUserData());
  await workspace(page, '애니메이션', '소리');
  const p = page.locator('.pr-audio');
  const rain = p.locator('[data-command="audio.ambience.set"][data-key="rain"]');
  await p.locator('[data-key="follow_weather"] input').setChecked(false);
  await expect(rain).not.toHaveClass(/locked/);
  const before = await position(page);
  await drag(page, rain.locator('input[type="range"]'), 0.1, 0.8);
  expect(await position(page)).toBe(before + 1);
  expect(((await call(page, 'audio.ambience.info')) as {rain: number}).rain).toBeGreaterThan(0.5);
  // 날씨를 켜고 따르게 하면 손 칸은 잠긴다
  await call(page, 'weather.preset', {name: 'rain', seconds: 0});
  await p.locator('[data-key="follow_weather"] input').setChecked(true);
  await expect(rain).toHaveClass(/locked/);
  await p.locator('[data-key="reverb"] input').setChecked(false);
  await expect(p.locator('[data-key="reverb_gain"]')).toHaveClass(/locked/);
  await expect(p.locator('[data-key="ground"] option').nth(1)).toHaveText('콘크리트');
  // 물을 놓으면 가까이에서 들리는 것에 나오고, 물 소리 크기는 날씨를 따르는 동안에도 바꾼다
  await call(page, 'water.river', {points: [[-20, 0, 5], [20, 0, 5]], name: '개울'});
  await expect(p.locator('.pr-audio-nature')).toContainText('개울 (강)');
  await drag(page, p.locator('[data-key="water_gain"] input[type="range"]'), 0.5, 0);
  await expect(p.locator('.pr-audio-nature')).not.toContainText('개울');
  // 전체 크기는 기록에 남지 않는다
  const at = await position(page);
  await drag(page, p.locator('[data-command="audio.set"] input[type="range"]'), 0.25, 0.5);
  expect(await position(page)).toBe(at);
  expect(((await call(page, 'audio.info')) as {master: number}).master).toBeGreaterThan(1.5);
  await p.locator('button', {hasText: '소리 만들기'}).click();
  await expect(p.locator('.pr-fx-list button')).toHaveCount(1);
  await shot(page, 'editor-audio.png');
  await app.close();
});
