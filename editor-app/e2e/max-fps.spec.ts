// 위 띠의 최대 FPS 단추: 누르면 화면 주사율을 기다리지 않고 이어 그리며 FPS를 보이고, 다시 누르면 원래대로.
// 웹 엔진은 두 판에서, 네이티브 엔진은 빌드(prism_editor_host)가 있을 때 Electron에서 본다.
import {writeFileSync} from 'node:fs';
import * as path from 'node:path';
import {expect, test, type Page} from '@playwright/test';
import {findHostExe} from '../src/main/host.js';
import {call, drawSmall, isBrowser, launch, newUserData, root, shot} from './helpers.js';

interface Rate {fps: number; frame_ms: number; uncapped: boolean; can_uncap: boolean}
const rate = (page: Page) => call(page, 'perf.rate') as Promise<Rate>;

/** ms 동안 엔진이 그린 프레임 수와 화면이 바뀐 수 */
const count = (page: Page, ms: number) => page.evaluate((wait) => new Promise<{drawn: number; shown: number}>((done) => {
  const drawn = () => (globalThis as any).prismEditor.engine.call('viewer.stats').frames as number;
  const from = drawn(), t0 = performance.now();
  let shown = 0;
  const tick = () => {
    ++shown;
    if (performance.now() - t0 < wait) requestAnimationFrame(tick);
    else done({drawn: drawn() - from, shown});
  };
  requestAnimationFrame(tick);
}), ms);

async function check(page: Page, name: string) {
  await drawSmall(page);
  const button = page.locator('.pr-fps');
  await expect(button).toHaveText('최대 FPS');
  await expect(button).toHaveAttribute('aria-pressed', 'false');
  await page.waitForTimeout(2000);  // 뜨는 동안의 느린 프레임이 지나가게
  await expect.poll(async () => (await rate(page)).fps, {timeout: 60_000}).toBeGreaterThan(0);
  const before = await rate(page);
  expect(before).toMatchObject({uncapped: false, can_uncap: true});
  await shot(page, `max-fps-${name}-off.png`);

  await button.click();
  await expect(button).toHaveAttribute('aria-pressed', 'true');
  await expect(button).toHaveText(/[\d.]+ FPS\d+\.\d ms/, {timeout: 60_000});
  expect((await rate(page)).uncapped).toBe(true);
  const on = await count(page, 3000), after = await rate(page);
  console.log(`${name}: 끔 ${before.fps} → 켬 ${after.fps} FPS (3초에 그린 것 ${on.drawn}, 화면 ${on.shown})`);
  // 화면 주기보다 빨리 그릴 수 있는 기계에서는 화면에 보인 것보다 많이 그린다
  if (after.frame_ms < 8) expect(on.drawn).toBeGreaterThan(on.shown * 1.3);
  await shot(page, `max-fps-${name}-on.png`);

  // 게임 시계는 진짜 시간대로 간다 (한 걸음 1/60초)
  const steps = async () => (await call(page, 'play.state') as {frames: number}).frames;
  await call(page, 'play.start', {mode: 'none'});
  const from = await steps(), t0 = Date.now();
  await page.waitForTimeout(3000);
  const moved = await steps() - from, real = (Date.now() - t0) / 1000 * 60;
  if (after.frame_ms < 200) expect(Math.abs(moved - real)).toBeLessThan(real * 0.25);
  await call(page, 'play.stop', {});

  await button.click();
  await expect(button).toHaveText('최대 FPS');
  expect((await rate(page)).uncapped).toBe(false);
  await page.waitForTimeout(500);
  const off = await count(page, 2000);
  expect(off.drawn).toBeLessThanOrEqual(off.shown * 1.3 + 3);
  // AI가 명령으로 켜도 단추가 따라간다
  await call(page, 'perf.uncap', {on: true});
  await expect(button).toHaveAttribute('aria-pressed', 'true');
}

test('웹 엔진: 최대 FPS 단추', async () => {
  const {app, page} = await launch(newUserData());
  await check(page, 'web');
  // 저장하지 않는다: 다시 읽으면 꺼져 있다
  await page.reload();
  await expect(page.locator('.pr-fps')).toHaveText('최대 FPS', {timeout: 120_000});
  await app.close();
});

test('네이티브 엔진: 최대 FPS 단추', async () => {
  test.skip(isBrowser || !findHostExe(root), '네이티브 엔진이 없음 (cmake --build --preset native --target prism_editor_host)');
  const data = newUserData();
  writeFileSync(path.join(data, 'engine.json'), '{"engine":"native"}');
  const {app, page} = await launch(data);
  await expect(page.locator('.pr-status-engine')).toContainText('네이티브');
  await check(page, 'native');
  await app.close();
});
