// 지형 붓: 3D 뷰에서 끄는 동안 땅이 바로 솟고(미리보기, 기록은 그대로), 놓으면 되돌리기 하나로 남는다. Esc는 없던 일로.
import {test, expect} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

test('지형 붓을 끄는 동안 미리보기가 보이고 한 획이 되돌리기 하나다', async () => {
  const {app, page} = await launch(newUserData());
  await call(page, 'city.new', {});
  await call(page, 'viewer.camera.set', {target: [0, 0, 0], distance: 120, pitch: 50});
  await call(page, 'view.city', {tool: 'terrain'});
  const box = (await page.locator('#canvas').boundingBox())!;
  const x = box.x + box.width / 2, y = box.y + box.height / 2;
  const height = async () => ((await call(page, 'terrain.height', {x: 0, z: 0})) as {y: number}).y;
  const position = async () => ((await call(page, 'edit.history')) as {position: number}).position;
  const h0 = await height(), p0 = await position();
  const stroke = async () => {
    await page.mouse.move(x - 30, y);
    await page.waitForTimeout(200);
    await page.mouse.down();
    await page.mouse.move(x, y, {steps: 8});
    await expect.poll(height, {timeout: 15_000}).toBeGreaterThan(h0 + 0.2);  // 아직 누르고 있다
    expect(await position()).toBe(p0);
  };

  await stroke();
  await shot(page, 'brush-preview.png');
  await page.mouse.up();
  await expect.poll(position).toBe(p0 + 1);
  expect(await height()).toBeGreaterThan(h0 + 0.2);
  await call(page, 'edit.undo');
  expect(await height()).toBeCloseTo(h0, 3);

  await stroke();
  await page.keyboard.press('Escape');
  await expect.poll(height).toBeCloseTo(h0, 3);
  await page.mouse.up();
  expect(await position()).toBe(p0);
  await app.close();
});
