// 1단계 통과 기준: 씬 열기·저장·되돌리기가 되고, 탭을 끌어 옮긴 배치가 다시 켜도 남는다.
// 엔진 파일 자리: PRISM_ENGINE_DIR(없으면 ../build/web/engine/apps/viewer). 화면 사진은 PRISM_SHOT_DIR에 남긴다.
import {test, expect} from '@playwright/test';
import * as path from 'node:path';
import {call, clickMenu, isBrowser, launch as launchWith, newUserData, savedText, shot, stubDialogs, treeNames, tempDir} from './helpers.js';

const userData = newUserData();
const work = tempDir('prism-work-');
const launch = () => launchWith(userData);

test('창 틀, 엔진 캔버스, 열기·저장·되돌리기, 배치 남기기', async () => {
  let {app, page} = await launch();

  // 창 틀: 메뉴·툴바·기본 창들과 3D 뷰 캔버스
  for (const title of ['3D 뷰', '인스펙터', '아웃라이너', '에셋'])
    await expect(page.locator('.dv-tab', {hasText: title}).first()).toBeVisible();
  // 메뉴: macOS Electron은 시스템 메뉴바에만, 그 밖은 창 위 띠에
  if (process.platform === 'darwin' && !isBrowser) {
    await expect(page.locator('.pr-menubar')).toHaveCount(0);
    const titles = () => app.electron!.evaluate(({Menu}) => Menu.getApplicationMenu()!.items.map((m) => m.label));
    await expect.poll(async () => (await titles()).slice(1)).toEqual(['파일', '편집', '만들기', '창', '도움말']);
    const dup = () => app.electron!.evaluate(({Menu}) => Menu.getApplicationMenu()!.items.find((m) => m.label === '편집')!
      .submenu!.items.find((i) => i.label === '복제')!.enabled);
    expect(await dup()).toBe(false);  // 고른 것이 없으면 꺼짐
    await call(page, 'scene.create', {name: '메뉴 상자', shape: 'box'});
    await expect.poll(dup).toBe(true);
    await call(page, 'edit.undo');
  } else {
    await expect(page.locator('.pr-menubar')).toContainText('파일');
    // 윈도·리눅스: 창 기본 메뉴 줄은 없다 (메뉴가 두 줄로 겹치지 않게)
    if (app.electron) expect(await app.electron.evaluate(({Menu}) => Menu.getApplicationMenu())).toBeNull();
  }
  const box = await page.locator('#canvas').boundingBox();
  expect(box && box.width > 300 && box.height > 200).toBeTruthy();
  // 기본 배치 비율(왼쪽 23%, 오른쪽 28%, 아래 26%)에 가까운가
  const widthOf = async (title: string) => (await page.locator('.dv-groupview', {has: page.locator('.dv-tab', {hasText: title})}).first().boundingBox())!;
  const dockBox = (await page.locator('.pr-dock').boundingBox())!;
  const ratio = (v: number, total: number) => Math.round((v / total) * 100);
  console.log('비율', ratio((await widthOf('아웃라이너')).width, dockBox.width), ratio((await widthOf('인스펙터')).width, dockBox.width),
    ratio((await widthOf('에셋')).height, dockBox.height));
  expect(Math.abs(ratio((await widthOf('인스펙터')).width, dockBox.width) - 28)).toBeLessThanOrEqual(3);

  // 엔진이 3D 뷰를 그렸는가: 캔버스가 한 가지 색이 아니다
  // 캔버스 그림 크기는 엔진이 다음 프레임에 창 크기에 맞춘다(처음은 300×150). 맞춘 뒤에 읽는다
  await page.waitForFunction(() => (document.getElementById('canvas') as HTMLCanvasElement).width > 300);
  const colors = await page.evaluate(() => new Promise<number>((resolve) => requestAnimationFrame(() => {
    const c = document.getElementById('canvas') as HTMLCanvasElement;
    const img = new Image();
    img.onload = () => {
      const t = document.createElement('canvas'); t.width = 64; t.height = 36;
      const g = t.getContext('2d')!; g.drawImage(img, 0, 0, 64, 36);
      const d = g.getImageData(0, 0, 64, 36).data; const set = new Set<number>();
      for (let i = 0; i < d.length; i += 4) set.add((d[i] >> 4) << 8 | (d[i + 1] >> 4) << 4 | (d[i + 2] >> 4));
      resolve(set.size);
    };
    img.src = c.toDataURL();
  })));
  console.log('캔버스 색 수(16단계)', colors);
  expect(colors).toBeGreaterThan(8);

  // 노드 만들기 → 아웃라이너에 보임(변경 토픽) → 다른 이름으로 저장
  await call(page, 'scene.create', {name: 'E2E 상자', shape: 'box'});
  await expect(page.locator('.pr-row:visible', {hasText: 'E2E 상자'})).toBeVisible();
  await expect(page.locator('.pr-component-header').first()).toBeVisible();
  // 브라우저 판의 저장은 늘 프로젝트(.prism)로 내려받는다
  const scenePath = path.join(work, isBrowser ? 'e2e.prism' : 'e2e.pscene');
  await stubDialogs(app, null, scenePath);
  await clickMenu(app, page, '파일', '다른 이름으로 저장');
  // 파일은 빈 채로 먼저 생긴다. 내용이 써질 때까지 본다
  await expect.poll(() => savedText(scenePath)).toContain('E2E 상자');
  await shot(page, 'editor-stage1.png');

  // 되돌리기: 창(캔버스 밖)에서 Ctrl+Z
  await page.locator('.pr-status').click({position: {x: 5, y: 5}});
  await page.keyboard.press('Control+z');
  await expect(page.locator('.pr-row:visible', {hasText: 'E2E 상자'})).toHaveCount(0);
  expect(await treeNames(page)).not.toContain('E2E 상자');
  await page.keyboard.press('Control+Shift+z');
  await expect(page.locator('.pr-row:visible', {hasText: 'E2E 상자'})).toBeVisible();

  // 탭 끌어 옮기기: "되돌리기 기록" 탭을 인스펙터 창 아래쪽으로
  const tab = page.locator('.dv-tab', {hasText: '되돌리기 기록'});
  const inspectorBody = page.locator('.dv-groupview', {has: page.locator('.dv-tab', {hasText: '인스펙터'})}).locator('.dv-content-container');
  const ib = (await inspectorBody.boundingBox())!;
  await tab.dragTo(inspectorBody, {targetPosition: {x: ib.width / 2, y: ib.height - 10}});
  const sameGroup = () => page.evaluate(() => {
    const api = (globalThis as any).prismEditor.dock.api;
    return api.getPanel('history').group.id === api.getPanel('inspector').group.id;
  });
  const groupsAfterDrag = await page.evaluate(() => (globalThis as any).prismEditor.dock.api.groups.length);
  console.log('끈 뒤 묶음 수', groupsAfterDrag, '인스펙터와 같은 묶음', await sameGroup());
  const historyGroupId = await page.evaluate(() => (globalThis as any).prismEditor.dock.api.getPanel('history').group.id);
  const projectGroupId = await page.evaluate(() => (globalThis as any).prismEditor.dock.api.getPanel('project').group.id);
  expect(historyGroupId).not.toBe(projectGroupId);  // 아래 독에서 빠져나왔다
  const layoutBefore = await page.evaluate(async () => {
    const ed = (globalThis as any).prismEditor; await ed.dock.flush();
    return ed.dock.api.panels.map((p: any) => `${p.id}@${p.group.api.location.type}:${p.group.panels.map((q: any) => q.id).join(',')}`).sort();
  });
  await app.close();

  // 다시 켜면 같은 배치
  ({app, page} = await launch());
  const layoutAfter = await page.evaluate(() => (globalThis as any).prismEditor.dock.api.panels
    .map((p: any) => `${p.id}@${p.group.api.location.type}:${p.group.panels.map((q: any) => q.id).join(',')}`).sort());
  expect(layoutAfter).toEqual(layoutBefore);

  // 저장한 파일 열기
  await stubDialogs(app, scenePath, null);
  await clickMenu(app, page, '파일', '열기');
  await expect(page.locator('.pr-row:visible', {hasText: 'E2E 상자'})).toBeVisible();
  // 고쳐서 저장(같은 경로) → 파일에 새 이름
  await call(page, 'scene.create', {name: 'E2E 두번째', shape: 'sphere'});
  await page.locator('.pr-status').click({position: {x: 5, y: 5}});
  await page.keyboard.press('Control+s');
  await expect.poll(() => savedText(scenePath).includes('E2E 두번째')).toBeTruthy();
  await app.close();
});
