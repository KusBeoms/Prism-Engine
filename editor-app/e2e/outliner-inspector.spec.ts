// 2단계(핵심 창) 아웃라이너·인스펙터: 고르기, 이름 바꾸기, 숨기기, 부모 바꾸기, 찾기, 스키마 칸 고치기·끌기와 되돌리기,
// 노드 10만 개에서 보이는 줄만 그리는지와 줄 그리기 시간.
import {test, expect, type Page} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

const outliner = (page: Page) => page.locator('.pr-vlist');
const row = (page: Page, name: string) => outliner(page).locator('.pr-vrow:visible', {has: page.locator('.pr-name', {hasText: name})});
const nodeId = async (page: Page, name: string) =>
  ((await call(page, 'scene.find', {query: name})) as {nodes: {id: number; name: string}[]}).nodes.find((n) => n.name === name)!.id;
const comp = async (page: Page, id: number, c: string) =>
  ((await call(page, 'scene.node', {id})) as {components: Record<string, Record<string, unknown>>}).components[c];
const historyPos = async (page: Page) => ((await call(page, 'edit.history', {limit: 1})) as {position: number}).position;

test('아웃라이너·인스펙터로 기본 편집', async () => {
  const {app, page} = await launch(newUserData());
  await call(page, 'scene.create', {name: '부모 상자', shape: 'box', position: [0, 0, 0]});
  await call(page, 'scene.create', {name: '아이 구', shape: 'sphere', position: [2, 0, 0]});
  await expect(row(page, '아이 구')).toBeVisible();

  // 고르기 → 인스펙터에 변환 블록
  await row(page, '아이 구').locator('.pr-name').click();
  const kid = await nodeId(page, '아이 구');
  expect(((await call(page, 'selection.get')) as {ids: number[]}).ids).toEqual([kid]);
  const transform = page.locator('.pr-component[data-component="transform"]');
  await expect(transform).toBeVisible();

  // 위치 X 칸에 5 → scene.set, 되돌리기로 원래 값
  const xInput = transform.locator('[data-key="position"]').locator('input').first();
  await xInput.fill('5');
  await xInput.press('Enter');
  await expect.poll(async () => ((await comp(page, kid, 'transform')).position as number[])[0]).toBe(5);
  await call(page, 'edit.undo');
  await expect.poll(async () => ((await comp(page, kid, 'transform')).position as number[])[0]).toBe(2);
  await expect(xInput).toHaveValue('2');

  // 축 글자(X)를 끌면 값이 바뀌고 기록은 한 칸만 는다
  const before = await historyPos(page);
  const axis = transform.locator('[data-key="position"]').locator('.pr-axis').first();
  const box = (await axis.boundingBox())!;
  await page.mouse.move(box.x + 3, box.y + 5);
  await page.mouse.down();
  for (let i = 1; i <= 5; ++i) await page.mouse.move(box.x + 3 + i * 20, box.y + 5);
  await page.mouse.up();
  await expect.poll(async () => ((await comp(page, kid, 'transform')).position as number[])[0]).toBeGreaterThan(2);
  expect(await historyPos(page)).toBe(before + 1);

  // F2로 이름 바꾸기
  await outliner(page).focus();
  await page.keyboard.press('F2');
  // 이름을 치는 동안 다른 곳(MCP)에서 씬이 바뀌어도 입력 칸은 남는다
  await page.keyboard.type('새 이');
  await call(page, 'scene.create', {name: '끼어든 상자', shape: 'box', select: false});
  await page.waitForTimeout(500);
  await page.keyboard.type('름 구');
  await page.keyboard.press('Enter');
  await expect(row(page, '새 이름 구')).toBeVisible();

  // 눈 → 숨김
  await row(page, '새 이름 구').hover();
  await row(page, '새 이름 구').locator('.pr-eye').click();
  await expect.poll(async () => ((await call(page, 'node.state', {ids: [kid]})) as {nodes: {hidden: boolean}[]}).nodes[0].hidden).toBe(true);
  await row(page, '새 이름 구').locator('.pr-eye').click();

  // 끌어 놓아 부모 바꾸기
  await row(page, '새 이름 구').dragTo(row(page, '부모 상자'));
  const parent = await nodeId(page, '부모 상자');
  await expect.poll(async () => ((await call(page, 'scene.node', {id: kid})) as {parent: number}).parent).toBe(parent);
  await expect(row(page, '부모 상자')).toHaveAttribute('aria-expanded', 'true');

  // 컴포넌트 붙이기·떼기 (끌어 놓기가 고른 것을 바꿨을 수 있어 다시 고른다)
  await row(page, '새 이름 구').locator('.pr-name').click();
  const add = page.locator('.pr-add');
  const option = await add.locator('option').nth(1).getAttribute('value');
  await add.selectOption(option!);
  await expect(page.locator(`.pr-component[data-component="${option}"]`)).toBeVisible();
  await page.locator(`.pr-component[data-component="${option}"] .pr-icon-button`).click();
  await expect(page.locator(`.pr-component[data-component="${option}"]`)).toHaveCount(0);

  // 찾기: 이름으로 걸러 조상과 함께 보인다
  await page.locator('.pr-search[placeholder^="찾기"]').fill('새 이름');
  await expect(outliner(page).locator('.pr-vrow:visible')).toHaveCount(2);
  await page.locator('.pr-search[placeholder^="찾기"]').fill('');
  await shot(page, 'editor-stage2-outliner-inspector.png');
  await app.close();
});

test('노드 10만 개: 보이는 줄만 그리고 스크롤 한 번 그리기가 짧다', async () => {
  const {app, page} = await launch(newUserData());
  // 3D 뷰가 노드 10만 개를 소프트웨어 GPU로 그리지 않게 플레이 뷰 탭으로 가린다(아웃라이너만 잰다)
  await page.locator('.dv-tab', {hasText: '플레이 뷰'}).click();
  await call(page, 'scene.create', {name: '많은 상자', shape: 'box'});
  const t0 = Date.now();
  for (let i = 0; i < 17; ++i) {
    await call(page, 'selection.all');
    await call(page, 'scene.duplicate');
  }
  await call(page, 'selection.clear');
  const count = ((await call(page, 'scene.find', {query: '많은 상자', limit: 1})) as {count: number}).count;
  console.log(`노드 ${count}개 만들기 ${Date.now() - t0}ms`);
  expect(count).toBeGreaterThanOrEqual(100_000);
  const o = () => page.evaluate(() => {
    const el = document.querySelector('.pr-vlist')!.closest('.pr-panel') as any;
    return {rows: el.prismOutliner.rows(), drawn: el.prismOutliner.drawn(), drawMs: el.prismOutliner.drawMs(), reloadMs: el.prismOutliner.reloadMs()};
  });
  await expect.poll(async () => (await o()).rows, {timeout: 60_000}).toBeGreaterThanOrEqual(100_000);
  const times = await page.evaluate(async () => {
    const list = document.querySelector('.pr-vlist') as HTMLElement;
    const el = list.closest('.pr-panel') as any;
    const out: number[] = [];
    for (let i = 1; i <= 60; ++i) {
      list.scrollTop = (list.scrollHeight - list.clientHeight) * (i / 60);
      await new Promise((r) => requestAnimationFrame(() => r(null)));
      out.push(el.prismOutliner.drawMs());
    }
    return out;
  });
  const info = await o();
  // 느린 CI에서는 다른 일이 끼어 한두 번 튄다. 가장 느린 세 번을 뺀 값(95%)으로 본다
  const max = Math.max(...times), p95 = [...times].sort((a, b) => a - b)[Math.floor(times.length * 0.95) - 1], avg = times.reduce((a, b) => a + b, 0) / times.length;
  console.log(`줄 ${info.rows}개, DOM 줄 ${info.drawn}개, 스크롤 그리기 평균 ${avg.toFixed(2)}ms 95% ${p95.toFixed(2)}ms 최대 ${max.toFixed(2)}ms, 나무 다시 읽기 ${info.reloadMs.toFixed(0)}ms`);
  expect(info.drawn).toBeLessThan(200);
  expect(p95).toBeLessThan(16);
  await app.close();
});

test('빈 씬으로 열리고, 도시를 아웃라이너에서 통째로 골라 지운다', async () => {
  const {app, page} = await launch(newUserData());
  const own = async () => ((await call(page, 'city.info')) as {own: boolean}).own;
  expect(await own()).toBe(false);
  await expect(row(page, '도시')).toHaveCount(0);
  await shot(page, 'editor-empty-scene.png');
  await call(page, 'city.new', {from: 'sample'});
  await expect(row(page, '도시')).toBeVisible();
  await shot(page, 'editor-city-row.png');
  await row(page, '도시').locator('.pr-name').click();
  await expect(row(page, '도시')).toHaveAttribute('aria-selected', 'true');
  await expect(page.locator('button', {hasText: '도시 지우기'}).first()).toBeVisible();
  await shot(page, 'editor-city-selected.png');
  await outliner(page).focus();
  await page.keyboard.press('Delete');
  await expect(row(page, '도시')).toHaveCount(0);
  expect(await own()).toBe(false);
  await call(page, 'edit.undo');
  await expect(row(page, '도시')).toBeVisible();
  await app.close();
});
