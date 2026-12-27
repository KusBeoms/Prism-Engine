// 8단계 2D 화면 작업대: 새 화면 → 게임 화면 위 미리보기, 게임 상태 값이 미리보기에 보임, 요소를 골라 스타일 칸으로 CSS 고치기,
// 코드 칸에서 TS를 고치면 JS가 저절로 생김, 되돌리기, MCP로 화면을 만들고 미리보기 그림을 받기.
import {test, expect} from '@playwright/test';
import {call, drawSmall, launch, newUserData, shot} from './helpers.js';

const mcp = (page: import('@playwright/test').Page, name: string, args: unknown) =>
  page.evaluate(([n, a]) => (globalThis as any).prismEditor.engine.callAs(n, a, 'mcp'), [name, args] as const);

test('2D 화면 작업대와 MCP 미리보기 그림', async () => {
  const {app, page} = await launch(newUserData());
  await drawSmall(page);
  await page.locator('.pr-workspaces button', {hasText: '2D 화면'}).click();
  const bench = page.locator('.pr-ui-bench');
  await expect(bench).toBeVisible();
  // 누른 자리에서 바로 목록에 나온다: 그리기가 느려도 다음 프레임을 기다리지 않는다
  expect(await bench.locator('button', {hasText: '새 화면'}).evaluate((b: HTMLElement) => {
    b.click();
    return !!b.closest('.pr-ui-bench')!.querySelector('.pr-ui-row[data-screen="hud"]');
  })).toBe(true);
  for (const f of ['index.html', 'style.css', 'app.ts', 'app.js']) await expect(bench.locator(`.pr-ui-row[data-file="${f}"]`)).toBeVisible();

  // 미리보기: 처음 파일의 점수 줄이 보이고, 게임 상태 값이 들어간다
  const frame = page.frameLocator('.pr-ui-bench .pr-ui-frame');
  await expect(frame.locator('#score')).toHaveText('0');
  await call(page, 'ui.state.set', {key: 'score', value: 7});
  await expect(frame.locator('#score')).toHaveText('7');
  // 요소 나무에 main#hud가 있다
  await expect(bench.locator('.pr-ui-node', {hasText: 'main#hud'})).toBeVisible();

  // 미리보기에서 요소를 고르고 스타일 칸으로 글자 크기를 바꾼다 → style.css에 규칙
  await frame.locator('.score').dispatchEvent('click');  // 크기를 맞춘(scale) iframe은 좌표 누르기가 빗나가 사건으로 보낸다
  await expect(bench.locator('.pr-ui-right select').first()).toHaveValue('.score');
  const size = bench.locator('.pr-ui-style input[data-prop="font-size"]');
  await size.fill('28px');
  await size.press('Enter');
  await expect.poll(async () => (await call(page, 'ui.file.get', {name: 'hud', path: 'style.css'})).text).toContain('font-size: 28px');
  await expect.poll(() => frame.locator('.score').evaluate((e) => getComputedStyle(e).fontSize)).toBe('28px');
  await expect(bench.locator('.pr-ui-backdrop')).toHaveAttribute('src', /^data:image\/png/, {timeout: 120_000});  // 게임 화면 배경 (느린 CI 러너에서 40초를 넘긴 적이 있다)
  await shot(page, 'editor-stage8-ui-bench.png');
  // 되돌리면 빠진다 (스타일 칸도 같은 기록)
  await call(page, 'edit.undo');
  expect((await call(page, 'ui.file.get', {name: 'hud', path: 'style.css'})).text).not.toContain('font-size: 28px');

  // 코드 칸: app.ts를 고치면 app.js가 저절로 바뀐다
  await bench.locator('.pr-ui-tab', {hasText: 'app.ts'}).click();
  const code = bench.locator('.pr-ui-codehost .monaco-editor').first();
  await expect(code).toBeVisible();
  await code.click();
  await page.keyboard.press('ControlOrMeta+a');
  await page.keyboard.insertText("const msg: string = '안녕';\ndocument.body.dataset.msg = msg;\n");
  await page.keyboard.press('ControlOrMeta+s');
  await expect.poll(async () => (await call(page, 'ui.file.get', {name: 'hud', path: 'app.js'})).text).toContain("const msg = '안녕'");
  await expect.poll(() => frame.locator('body').getAttribute('data-msg')).toBe('안녕');

  // MCP: 화면을 만들고 미리보기 그림을 받는다 (에디터가 그린다)
  expect((await mcp(page, 'ui.screen.add', {name: 'menu'})).ok).toBe(true);
  expect((await mcp(page, 'ui.preview.capture', {name: 'menu', width: 640, height: 360})).ok).toBe(true);
  let got: {ready?: boolean; data?: string; mimeType?: string} = {};
  // 에디터가 게임 화면(소프트웨어 렌더)을 받아 그 위에 그린다. CI 러너는 로컬보다 몇 배 느려 넉넉히 기다린다
  const t0 = Date.now();
  await expect.poll(async () => {
    const r = await mcp(page, 'ui.preview.get', {name: 'menu'});
    got = r.result;
    return !!got.ready;
  }, {timeout: 60_000}).toBe(true);
  console.log('미리보기 그림까지 ms', Date.now() - t0);
  expect(got.mimeType).toBe('image/png');
  const [w, h, bright] = await page.evaluate(async (b64) => {
    const img = new Image();
    img.src = `data:image/png;base64,${b64}`;
    await img.decode();
    const c = document.createElement('canvas');
    c.width = img.width;
    c.height = img.height;
    const g = c.getContext('2d')!;
    g.drawImage(img, 0, 0);
    // 처음 화면의 흰 점수 글자가 그려졌는가 (왼쪽 위)
    const d = g.getImageData(0, 0, 200, 80).data;
    let n = 0;
    for (let i = 0; i < d.length; i += 4) if (d[i] > 220 && d[i + 1] > 220 && d[i + 2] > 220) ++n;
    return [img.width, img.height, n];
  }, got.data!);
  expect([w, h]).toEqual([640, 360]);
  expect(bright).toBeGreaterThan(20);
  // 작업대 목록에도 바로 보인다
  await expect(bench.locator('.pr-ui-row[data-screen="menu"]')).toBeVisible();
  await app.close();
});
