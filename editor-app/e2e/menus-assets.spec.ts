// 2단계 나머지: 만들기 메뉴, 도움말 메뉴, 명령 찾기(Ctrl+K, 입력 칸이 있는 명령), 엔진 키맵 단축키(Ctrl+D), 창 메뉴로 닫은 창 다시 열기,
// 에셋 브라우저(프리팹 타일, 두 번 눌러 놓기, 폴더로 옮기기, 재질을 아웃라이너 줄에 놓아 입히기).
import {test, expect, type Page} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

const menu = async (page: Page, title: string, item: string) => {
  await page.locator('.pr-menu-title', {hasText: title}).click();
  await page.locator('.pr-menu-item', {hasText: item}).first().click();
};
const names = async (page: Page) => {
  const t = await call(page, 'scene.tree') as {nodes: {name: string; children: unknown[]}[]};
  const out: string[] = [];
  const walk = (n: any) => {out.push(n.name); n.children.forEach(walk);};
  t.nodes.forEach(walk);
  return out;
};

test('메뉴·명령 찾기·단축키·에셋 브라우저', async () => {
  const {app, page} = await launch(newUserData());
  // 만들기 메뉴
  await menu(page, '만들기', '원기둥');
  await expect(page.locator('.pr-vrow:visible', {hasText: '원기둥'})).toBeVisible();

  // Ctrl+D(엔진 키맵): 3D 뷰 밖(아웃라이너)에서도 복제
  await page.locator('.pr-vrow:visible', {hasText: '원기둥'}).click();
  await page.keyboard.press('Control+d');
  await expect.poll(async () => (await names(page)).filter((n) => n.startsWith('원기둥')).length).toBe(2);

  // 명령 찾기: 입력이 필요한 명령(scene.new)은 스키마 칸이 뜬다
  await page.keyboard.press('Control+k');
  await expect(page.locator('.pr-palette')).toBeVisible();
  await page.locator('.pr-palette-input').fill('새 씬');
  await page.locator('.pr-palette-row', {hasText: 'scene.new'}).click();
  await page.locator('.pr-palette-form input').first().fill('팔레트 씬');
  await page.locator('.pr-palette-form button', {hasText: '실행'}).click();
  await expect(page.locator('.pr-palette')).toHaveCount(0);
  await expect.poll(async () => ((await call(page, 'scene.tree', {depth: 1})) as {scene: string}).scene).toBe('팔레트 씬');

  // 창 메뉴: 닫은 인스펙터를 다시 연다
  await page.locator('.dv-tab', {hasText: '인스펙터'}).locator('.dv-default-tab-action').click();
  await expect(page.locator('.dv-tab', {hasText: '인스펙터'})).toHaveCount(0);
  await menu(page, '창', '인스펙터');
  await expect(page.locator('.dv-tab', {hasText: '인스펙터'})).toBeVisible();

  // 도움말 메뉴: 에디터 도움말 창이 뜨고 두 판(Electron·브라우저)과 디버그 화면을 설명한다
  await menu(page, '도움말', '에디터 도움말');
  await expect(page.locator('.pr-help-panel')).toContainText('브라우저 판');
  await expect(page.locator('.pr-help-panel')).toContainText('--edit-panels');

  // 에셋: 상자로 프리팹을 만들면 타일이 생기고, 두 번 누르면 씬에 하나 더 놓인다
  await call(page, 'scene.create', {name: '에셋 상자', shape: 'box'});
  await call(page, 'prefab.create', {name: '테스트 프리팹'});
  const tile = page.locator('.pr-asset-tile', {hasText: '테스트 프리팹'});
  await expect(tile).toBeVisible();
  const before = (await names(page)).length;
  await tile.dblclick();
  await expect.poll(async () => (await names(page)).length).toBeGreaterThan(before);

  // 새 폴더에 옮기기
  await page.locator('.pr-panel-toolbar button', {hasText: '새 폴더'}).click();
  await page.keyboard.type('가구');
  await page.keyboard.press('Enter');
  const folderRow = page.locator('.pr-asset-folders .pr-row', {hasText: '가구'});
  await expect(folderRow).toBeVisible();
  await tile.dragTo(folderRow);
  await expect.poll(async () => ((await call(page, 'asset.list', {})) as {items: {name: string; folder: string}[]}).items
    .find((i) => i.name === '테스트 프리팹')?.folder).toBe('가구');

  // 재질 타일을 아웃라이너 줄에 놓으면 그 노드에 입힌다
  await call(page, 'material.create', {name: '빨강'});
  await page.locator('.pr-asset-folders .pr-row').first().click();  // 전체
  const mat = page.locator('.pr-asset-tile', {hasText: '빨강'});
  await expect(mat).toBeVisible();
  await mat.dragTo(page.locator('.pr-vrow:visible', {hasText: '에셋 상자'}).first());
  const boxId = ((await call(page, 'scene.find', {query: '에셋 상자'})) as {nodes: {id: number}[]}).nodes[0].id;
  await expect.poll(async () => JSON.stringify(await call(page, 'material.slots', {id: boxId}))).toContain('빨강');
  await shot(page, 'editor-stage2-menus-assets.png');
  await app.close();
});
