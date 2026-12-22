// 3D 뷰 오른쪽 클릭 메뉴(HTML)와 설정 기록 묶기.
import {test, expect, type Page} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

const selection = async (page: Page) => ((await call(page, 'selection.get')) as {ids: number[]}).ids;

test('3D 뷰 오른쪽 클릭: 누른 노드의 명령 메뉴, 끌면 메뉴 없이 둘러본다', async () => {
  test.setTimeout(420_000);
  const {app, page} = await launch(newUserData());
  await call(page, 'city.new', {from: 'empty', size: 200});
  const {id} = (await call(page, 'scene.create', {name: '메뉴 상자', shape: 'box'})) as {id: number};
  await call(page, 'selection.set', {ids: [id]});
  await call(page, 'view.frame');
  await call(page, 'selection.clear');
  const canvas = page.locator('.pr-view canvas');
  const box = (await canvas.boundingBox())!;
  const x = box.x + box.width / 2, y = box.y + box.height / 2;
  const menu = page.locator('.pr-context-menu');
  // 카메라가 노드로 가고 마우스 아래 노드를 읽어야 한다. 아직이면 다시 누른다.
  // 누름 하나에 프레임이 여덟 장쯤 든다. 소프트웨어 GPU는 한 장이 몇 초일 수 있어 넉넉히 기다리고, 안 열리면 까닭을 가릴 값을 남긴다
  await page.evaluate(() => {
    const g = globalThis as any;
    g.framesSeen = 0;
    const count = () => {g.framesSeen++; requestAnimationFrame(count);};
    requestAnimationFrame(count);
  });
  const state = () => page.evaluate(() => {
    const g = globalThis as any;
    return {frames: g.framesSeen as number, menu: g.prismEditor.engine.tryCall('view.state').result?.menu as number};
  });
  const openMenu = () => expect(async () => {
    const t = Date.now(), a = await state();
    await page.keyboard.press('Escape');
    await page.mouse.move(x, y);
    await page.waitForTimeout(600);
    await page.mouse.click(x, y, {button: 'right', delay: 60});
    const open = await menu.waitFor({timeout: 45_000}).then(() => true, () => false);
    const b = await state();
    console.log(`메뉴 ${open ? '열림' : '안 열림'} ${Date.now() - t} ms, 프레임 ${b.frames - a.frames}장, 엔진 메뉴 ${a.menu}→${b.menu}, 고른 노드 ${await selection(page)}`);
    expect(open).toBe(true);
    expect(await selection(page)).toEqual([id]);
  }).toPass({timeout: 150_000});
  await openMenu();
  await shot(page, 'editor-view-menu.png');
  expect(await selection(page)).toEqual([id]);
  await page.keyboard.press('Escape');
  await expect(menu).toHaveCount(0);

  // 끌면 둘러보기다
  await page.mouse.move(x, y);
  await page.mouse.down({button: 'right'});
  for (let i = 1; i <= 5; i++) await page.mouse.move(x + i * 12, y);
  await page.waitForTimeout(100);
  await page.mouse.up({button: 'right'});
  await page.waitForTimeout(600);
  await expect(menu).toHaveCount(0);

  // 메뉴에서 바로 부른다
  await call(page, 'view.frame');
  await openMenu();
  await menu.locator('[data-command="scene.duplicate"]').click();
  await expect(menu).toHaveCount(0);
  await expect.poll(async () => (await selection(page))[0]).not.toBe(id);
  await app.close();
});

test('프레임이 느려도(한 장 0.7초) 오른쪽 클릭 메뉴가 열린다', async () => {
  const {app, page} = await launch(newUserData());
  await page.evaluate(() => {
    const raf = globalThis.requestAnimationFrame.bind(globalThis);
    globalThis.requestAnimationFrame = (f) => setTimeout(() => raf(f), 700) as unknown as number;
  });
  const box = (await page.locator('.pr-view canvas').boundingBox())!;
  const x = box.x + box.width / 2, y = box.y + box.height / 2;
  await page.mouse.move(x, y);
  await page.waitForTimeout(3000);
  await page.mouse.click(x, y, {button: 'right', delay: 60});
  await expect(page.locator('.pr-context-menu')).toBeVisible();
  await app.close();
});

test('같은 설정을 이어서 바꾸면 기록 한 줄', async () => {
  const {app, page} = await launch(newUserData());
  const at = async () => ((await call(page, 'edit.history')) as {position: number}).position;
  const before = await at();
  for (const v of [0.1, 0.2, 0.3]) await call(page, 'render.settings', {bloom: v});
  expect(await at()).toBe(before + 1);
  await call(page, 'render.settings', {vignette: 0.3});
  expect(await at()).toBe(before + 2);
  await app.close();
});
