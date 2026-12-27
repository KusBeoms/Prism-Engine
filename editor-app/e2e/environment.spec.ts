// 환경 패널: 시간 막대·날씨 단추·값 칸이 엔진 명령을 부르고, 막대를 한 번 끈 것은 되돌리기 한 번에 돌아간다.
// MCP(origin "mcp")로 바꾼 값도 패널에 바로 보인다.
import {test, expect} from '@playwright/test';
import {call, launch, newUserData, shot, isSoft} from './helpers.js';

test('환경 패널: 시간 막대, 날씨 단추, 값 칸', async () => {
  const {app, page} = await launch(newUserData());
  await page.locator('.pr-workspaces button', {hasText: '조명'}).click();
  await page.locator('.dv-tab', {hasText: '환경·날씨'}).first().click();
  const env = page.locator('.pr-env');
  await expect(env).toBeVisible();
  const position = async () => ((await call(page, 'edit.history')) as {position: number}).position;

  // 시간 막대를 끌면 시각이 바뀌고 기록은 한 줄
  const before = await position();
  const bar = env.locator('.pr-env-time');
  await expect(env.locator('.pr-env-clock')).toHaveText('12:00');  // 시계 글자가 차야 막대 자리가 굳는다
  const box = (await bar.boundingBox())!;
  await page.mouse.move(box.x + box.width * 0.5, box.y + box.height / 2);
  await page.mouse.down();
  for (const f of [0.6, 0.7, 0.75]) await page.mouse.move(box.x + box.width * f, box.y + box.height / 2);
  await page.mouse.up();
  const t = await call(page, 'time.get') as {clock: boolean; hour: number};
  expect(t.clock).toBe(true);
  expect(t.hour).toBeGreaterThan(17);
  expect(t.hour).toBeLessThan(19);
  expect(await position()).toBe(before + 1);
  await expect(env.locator('.pr-env-clock')).toHaveText(/^1[78]:\d\d$/);
  await call(page, 'edit.undo');
  expect((await call(page, 'time.get') as {clock: boolean}).clock).toBe(false);
  await expect(env.locator('.pr-env-clock')).toHaveText('12:00');

  // 볼륨 구름을 켜면 구름 그림자 지도가 돌고, 세기를 0으로 두면 꺼진다
  await call(page, 'render.quality', {profile: 'web'});
  await call(page, 'render.settings', {clouds: true, cloud_volumetric: true, sun_elevation: 50});
  const shadowed = async () => ((await call(page, 'render.info')) as {sky: {cloud_shadow: boolean}}).sky.cloud_shadow;
  await expect.poll(shadowed).toBe(true);
  const shade = env.locator('[data-key="cloud_shadow"] input[type="number"]');
  await shade.fill('0');
  await shade.press('Enter');
  await expect.poll(shadowed).toBe(false);

  // 비가 오면 가림 지도와 튀는 물방울이 돌고, 물방울만 끌 수 있다
  await call(page, 'render.settings', {rain: 0.8});
  const wet = async () => ((await call(page, 'render.info')) as {sky: {rain_cover: boolean; rain_splashes: number}}).sky;
  await expect.poll(async () => (await wet()).rain_cover && (await wet()).rain_splashes > 0).toBe(true);
  // 비를 켜 둔 채 기온만 영하로 내리면 눈, 올리면 다시 비 (날씨를 꺼 두어도)
  const temperature = env.locator('[data-key="temperature"] input[type="number"]');
  await expect(env.locator('.pr-env-falling')).toHaveText('지금 내리는 것: 비');
  await temperature.fill('-5');
  await temperature.press('Enter');
  await expect(env.locator('.pr-env-falling')).toHaveText('지금 내리는 것: 눈');
  await expect.poll(async () => (await wet()).rain_splashes).toBe(0);
  await temperature.fill('12');
  await temperature.press('Enter');
  await expect(env.locator('.pr-env-falling')).toHaveText('지금 내리는 것: 비');
  await expect.poll(async () => (await wet()).rain_splashes > 0).toBe(true);
  await env.locator('[data-key="rain_splashes"] input[type="checkbox"]').click();
  await expect.poll(async () => (await wet()).rain_splashes).toBe(0);

  // 날씨 단추: 켜지고 눌린 채로 보이며, 날씨가 정하는 구름 칸은 잠긴다
  await env.locator('input[aria-label="바뀌는 시간(초)"]').fill('0');
  const density = env.locator('[data-key="cloud_density"]');
  await expect(density).not.toHaveClass(/locked/);
  await env.locator('button', {hasText: '뇌우'}).click();
  expect((await call(page, 'weather.get') as {preset: string; enabled: boolean})).toMatchObject({preset: 'thunderstorm', enabled: true});
  await expect(env.locator('button[data-preset="thunderstorm"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(density).toHaveClass(/locked/);

  // 값 칸: 숫자를 치면 명령이 불리고, MCP가 바꾼 값도 보인다
  const wind = env.locator('[data-command="wind.set"][data-key="speed"] input[type="number"]');
  await wind.fill('12');
  await wind.press('Enter');
  expect((await call(page, 'wind.get') as {speed: number}).speed).toBe(12);
  await page.evaluate(() => (globalThis as any).prismEditor.engine.callAs('wind.set', {speed: 7}, 'mcp'));
  await expect(wind).toHaveValue('7');

  // 시간 흐르기: 씬을 고치지 않아도 시계가 간다
  await env.locator('select[aria-label="시간 빠르기"]').selectOption('3600');
  await env.locator('.pr-env-run').click();
  const from = await env.locator('.pr-env-clock').textContent();
  await expect(env.locator('.pr-env-clock')).not.toHaveText(from!, {timeout: isSoft ? 60_000 : 10_000});  // 시계는 프레임이 돌아야 간다
  await env.locator('.pr-env-run').click();
  await shot(page, 'editor-environment.png');
  await app.close();
});
