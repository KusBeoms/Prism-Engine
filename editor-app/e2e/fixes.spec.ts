// 작은 고장이 다시 나지 않는지: 고른 노드에 맞는 오른쪽 클릭 메뉴, 떼어 낸 3D 뷰 캔버스, 작업 공간 탭 강조, 재질 타일 그림.
import {test, expect, type Page} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

const commandsOf = (page: Page) => page.locator('.pr-context-menu [data-command]')
  .evaluateAll((l) => l.map((x) => (x as HTMLElement).dataset.command));

test('오른쪽 클릭 메뉴, 3D 뷰 닫기, 작업 공간 강조, 재질 그림', async () => {
  const {app, page} = await launch(newUserData());
  const errors: string[] = [];
  page.on('pageerror', (e) => errors.push(e.message));

  // 메뉴: 상자에는 광원·물·불·프리팹 명령이 없고, 광원에는 메시·재질 명령이 없다
  await call(page, 'scene.create', {name: '그냥 상자', shape: 'box'});
  await call(page, 'scene.create', {name: '그냥 등', shape: 'light'});
  await page.locator('.pr-vrow:visible', {hasText: '그냥 상자'}).click({button: 'right'});
  await expect(page.locator('.pr-context-menu')).toBeVisible();
  const box = await commandsOf(page);
  expect(box).toEqual(expect.arrayContaining(['scene.delete', 'material.assign', 'mesh.info']));
  for (const no of ['light.unit', 'water.preset', 'fire.ignite', 'prefab.apply', 'array.apply', 'mesh.unmerge']) expect(box).not.toContain(no);
  await shot(page, 'editor-context-menu-box.png');
  await page.keyboard.press('Escape');
  await page.locator('.pr-vrow:visible', {hasText: '그냥 등'}).click({button: 'right'});
  const light = await commandsOf(page);
  expect(light).toContain('light.unit');
  expect(light).not.toContain('material.assign');
  await page.keyboard.press('Escape');

  // 코드로 작업 공간을 바꿔도 위쪽 탭 강조가 따라온다
  const pressed = page.locator('.pr-workspaces button[aria-pressed="true"]');
  await expect(pressed).toHaveText('편집');
  await page.evaluate(() => (globalThis as any).prismEditor.dock.switchWorkspace('city'));
  await expect(pressed).toHaveText('도시');
  await page.evaluate(() => (globalThis as any).prismEditor.dock.switchWorkspace('edit'));
  await expect(pressed).toHaveText('편집');

  // 3D 뷰를 닫은 채 마우스를 움직이고 눌러도 오류가 없고, 다시 열면 그린다
  await page.evaluate(() => {const d = (globalThis as any).prismEditor.dock.api; d.removePanel(d.getPanel('scene'));});
  await expect(page.locator('.pr-view canvas')).toHaveCount(0);
  await page.mouse.move(700, 300);
  await page.mouse.move(740, 340, {steps: 5});
  await page.mouse.click(740, 340);
  await page.evaluate(() => (globalThis as any).prismEditor.dock.resetLayout());
  await expect(page.locator('.pr-view canvas')).toBeVisible();
  expect(errors).toEqual([]);

  // 재질 타일: 바탕색이 흰색이어도 바탕색 그림이 보인다
  await page.evaluate(async () => {
    const c = Object.assign(document.createElement('canvas'), {width: 512, height: 512});
    const g = c.getContext('2d')!;
    for (let i = 0; i < 64; i++) {g.fillStyle = (i + (i >> 3)) % 2 ? '#b5452c' : '#6a2417'; g.fillRect(i % 8 * 64, (i >> 3) * 64, 64, 64);}
    const blob = await new Promise<Blob>((r) => c.toBlob((b) => r(b!), 'image/png'));
    const e = (globalThis as any).prismEditor.engine;
    e.fs.mkdirTree(`${e.fsRoot}/work/fix`);
    e.fs.writeFile(`${e.fsRoot}/work/fix/tile.png`, new Uint8Array(await blob.arrayBuffer()));
    e.call('material.create', {name: '벽돌 그림', base_color: [1, 1, 1], base_map: `${e.fsRoot}/work/fix/tile.png`});
    e.call('material.create', {name: '없는 그림', base_color: [1, 1, 1], base_map: `${e.fsRoot}/work/fix/none.png`});
  });
  const thumb = (name: string) => page.locator('.pr-asset-tile', {hasText: name}).locator('.pr-asset-thumb');
  await expect(thumb('벽돌 그림')).toHaveClass(/map/);
  expect(await thumb('벽돌 그림').evaluate((e) => (e as HTMLElement).style.backgroundImage)).toContain('data:image/png');
  await expect(thumb('없는 그림')).toHaveText('그림 없음');
  await shot(page, 'editor-material-thumbs.png');
  await app.close();
});
