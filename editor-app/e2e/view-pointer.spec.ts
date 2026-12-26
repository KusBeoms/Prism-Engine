// 3D 뷰 조작: 오른쪽 끌기 동안 마우스 잡아 두기, 트랙패드 스크롤(이동)·Shift(시점)·벌리기(확대).
import {test, expect, type Page} from '@playwright/test';
import {call, launch, newUserData} from './helpers.js';

interface State {world: number[]; pointer: string; menu: number}
const state = (page: Page) => call(page, 'view.state') as Promise<State>;
const locked = (page: Page) => page.evaluate(() => document.pointerLockElement === document.querySelector('.pr-view canvas'));
const moved = (a: number[], b: number[]) => Math.hypot(...a.map((v, i) => v - b[i]));

test('오른쪽 끌기는 마우스를 잡아 두고 둘러보고, 트랙패드 손짓이 카메라를 움직인다', async () => {
  const {app, page} = await launch(newUserData());
  // 헤드리스 크롬은 포인터 잠금을 거절한다(WrongDocumentError). 잠금만 흉내 내고 거는 때·푸는 때·엔진에 가는 값을 본다
  await page.evaluate(() => {
    let held: Element | null = null;
    const change = (e: Element | null) => {held = e; document.dispatchEvent(new Event('pointerlockchange'));};
    Object.defineProperty(document, 'pointerLockElement', {configurable: true, get: () => held});
    HTMLCanvasElement.prototype.requestPointerLock = function () {change(this); return Promise.resolve();};
    document.exitPointerLock = () => change(null);
  });
  await call(page, 'city.new', {from: 'empty', size: 200});
  const box = (await page.locator('.pr-view canvas').boundingBox())!;
  const x = box.x + box.width / 2, y = box.y + box.height / 2;
  await page.mouse.move(x, y);
  await page.waitForTimeout(600);

  // 끌기 전에는 잡지 않는다 (짧은 클릭은 메뉴)
  await page.mouse.down({button: 'right'});
  expect(await locked(page)).toBe(false);
  await page.mouse.move(x + 10, y);
  await expect.poll(() => locked(page)).toBe(true);
  const s0 = await state(page);
  for (let i = 1; i <= 5; i++) await page.mouse.move(x + 10 + i * 12, y);
  await expect.poll(async () => moved((await state(page)).world, s0.world)).toBeGreaterThan(0.01);
  await page.mouse.up({button: 'right'});
  await expect.poll(() => locked(page)).toBe(false);
  await page.waitForTimeout(300);
  expect((await state(page)).menu).toBe(s0.menu);

  // 트랙패드: 가로·세로가 함께 오는 잔 픽셀
  await page.mouse.move(x, y);
  await page.waitForTimeout(300);
  const s1 = await state(page);
  await page.mouse.wheel(-23, -11);
  await expect.poll(async () => moved((await state(page)).world, s1.world)).toBeGreaterThan(0.01);
  expect((await state(page)).pointer).toBe('trackpad');
  const s2 = await state(page);
  await page.keyboard.down('Shift');
  await page.mouse.wheel(-23, -11);
  await page.keyboard.up('Shift');
  await expect.poll(async () => moved((await state(page)).world, s2.world)).toBeGreaterThan(0.01);
  await app.close();
});
