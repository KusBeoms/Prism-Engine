// 게임: 예제 게임을 만들어 플레이 단추로 시작하고, 진짜 키로 걷고 뛰어 별을 다 모아 끝낸다.
// 스크립트 창에서 고치기, 인스펙터의 공개 값, 오류 알림, .prism에 담아 다시 열면 막혀 있다가 사람이 켜기.
import * as path from 'node:path';
import {test, expect, type Page} from '@playwright/test';
import {call, clickMenu, isSoft, launch, newUserData, shot, stubDialogs, tempDir} from './helpers.js';

type V3 = [number, number, number];
const state = async (page: Page) => (await call(page, 'ui.state.get') as {values: Record<string, any>}).values;
const nodes = async (page: Page, name: string) =>
  ((await call(page, 'scene.find', {query: name})) as {nodes: {id: number; name: string}[]}).nodes.filter((n) => n.name === name);
const place = async (page: Page, id: number) => (await call(page, 'scene.node', {id}) as {components: {transform: {position: V3}}}).components.transform.position;
const play = (page: Page) => page.locator('.pr-play button').first();

/** 검사가 이 컴퓨터를 쓰는 사람의 마우스를 가두지 않게 한다 (갇히지 않으면 게임은 마우스 움직임을 받지 않는다) */
const noLock = (page: Page) => page.evaluate(() => {HTMLCanvasElement.prototype.requestPointerLock = async () => {};});

/** 누를 키만 바꿔 누른다 */
function pad(page: Page) {
  const held = new Set<string>();
  return async (want: string[]) => {
    for (const k of [...held]) if (!want.includes(k)) {await page.keyboard.up(k); held.delete(k);}
    for (const k of want) if (!held.has(k)) {await page.keyboard.down(k); held.add(k);}
  };
}

/** 카메라는 -z를 보고 있다: W 앞, S 뒤, A 왼쪽, D 오른쪽. 섬 사이 틈(-32 ~ -35)은 뛰어넘는다 */
async function walkTo(page: Page, keys: (k: string[]) => Promise<void>, id: number, to: [number, number], done: () => Promise<boolean>) {
  for (const end = Date.now() + (isSoft ? 600_000 : 60_000); Date.now() < end;) {
    if (await done()) return keys([]);
    const [x, , z] = await place(page, id);
    const dx = to[0] - x, dz = to[1] - z;
    const want: string[] = [];
    if (Math.abs(dx) > 0.3) want.push(dx < 0 ? 'KeyA' : 'KeyD');
    if (Math.abs(dz) > 0.3) want.push(dz < 0 ? 'KeyW' : 'KeyS');
    if (dz < 0 && z < -29 && z > -34) want.push('ShiftLeft', ...(z < -30.3 ? ['Space'] : []));
    await keys(want);
    if (isSoft) {  // 소프트웨어 렌더는 한 장에 몇 초가 걸려 실시간으로 못 몬다: 키가 들어간 뒤 게임 시간만 넘긴다
      await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
      await call(page, 'play.step', {frames: 4});
    } else await page.waitForTimeout(30);
  }
  throw new Error(`닿지 못함: ${to}, 지금 ${await place(page, id)}, ${JSON.stringify(await state(page))}`);
}

test('예제 게임을 키로 끝까지 한다', async () => {
  test.setTimeout(2_400_000);  // CI의 소프트웨어 렌더에서는 15분쯤 걸린다
  const {app, page} = await launch(newUserData());
  await noLock(page);
  await clickMenu(app, page, '만들기', '예제 게임');
  await expect.poll(async () => (await nodes(page, 'Star')).length).toBe(6);
  await expect.poll(async () => (await call(page, 'script.list') as {files: {compiled: boolean}[]}).files.map((f) => f.compiled)).toEqual([true, true, true]);
  await play(page).click();
  await expect.poll(async () => (await call(page, 'play.state') as {active: boolean; mode: string})).toMatchObject({active: true, mode: 'game'});
  const hud = page.frameLocator('iframe.pr-game-ui');
  await expect(hud.locator('#total')).toHaveText('6', {timeout: 30_000});
  await expect(hud.locator('#score')).toHaveText('0');
  await shot(page, 'game-start.png');

  const player = (await nodes(page, 'Player'))[0].id;
  const [, y0] = await place(page, player);
  expect(y0).toBeGreaterThan(119);
  const keys = pad(page);
  const stars: [number, number][] = [[-4, 2], [0, -4], [0, -13], [4, -25], [-4, -27], [0, -30]];
  for (const [i, s] of stars.entries()) {
    if (i === 3) await walkTo(page, keys, player, [0, -21.5], async () => (await place(page, player))[2] < -21);  // 좁은 다리는 곧게
    await walkTo(page, keys, player, s, async () => ((await state(page)).score ?? 0) > i);
  }
  await expect(hud.locator('#score')).toHaveText('6');
  await shot(page, 'game-stars.png');
  await walkTo(page, keys, player, [0, -39], async () => (await state(page)).done === true);
  await expect(hud.locator('#end')).toBeVisible();
  await shot(page, 'game-end.png');
  expect((await call(page, 'script.status') as {errors: unknown[]}).errors).toEqual([]);

  if (isSoft) await call(page, 'play.pause', {on: false});

  // 화면 단추로 다시 하기: 별이 다시 여섯
  await hud.locator('#again').click();
  await expect(hud.locator('#end')).toBeHidden();
  await expect.poll(async () => (await state(page)).score).toBe(0);
  expect(await nodes(page, 'Star')).toHaveLength(6);

  // 끝내면 편집하던 씬 그대로
  await play(page).click();
  await expect(page.locator('iframe.pr-game-ui')).toHaveCount(0);
  const at = await place(page, (await nodes(page, 'Player'))[0].id);
  expect(at.map((v) => Math.round(v * 1000) / 1000)).toEqual([0, 120.875, 4]);
  await app.close();
});

test('스크립트 창, 인스펙터 공개 값, 오류, .prism의 막힘과 켜기', async () => {
  test.setTimeout(600_000);
  const {app, page} = await launch(newUserData());
  const file = path.join(tempDir('prism-game-'), 'game.prism');
  const {id} = await call(page, 'scene.create', {name: 'Spinner', shape: 'box', position: [0, 60, 0]}) as {id: number};

  // 새로 만들어 붙이고 고친다
  await page.locator('.pr-workspaces button', {hasText: '게임'}).click();
  const bench = page.locator('.pr-script-bench');
  await bench.locator('select').selectOption('empty');
  await bench.locator('button', {hasText: '새로 만들기'}).click();
  await expect(bench.locator('.pr-ui-row[data-file="script.ts"]')).toBeVisible();
  await bench.locator('button', {hasText: '고른 노드에 붙이기'}).click();
  await expect.poll(async () => (await call(page, 'scene.node', {id}) as any).components.script?.file).toBe('script.ts');
  const write = async (text: string) => {
    const code = bench.locator('.pr-ui-codehost .monaco-editor').first();
    await expect(code).toBeVisible();
    await code.click();
    await page.keyboard.press('ControlOrMeta+a');
    await page.keyboard.insertText(text);
    await page.keyboard.press('ControlOrMeta+s');
  };
  await write('export const values = {speed: 2, label: "가"};\nexport default class extends Script {\n  update(dt: number) {\n    ui.set("speed", this.values.speed);\n  }\n}\n');
  await expect.poll(async () => (await call(page, 'script.list') as any).files[0]).toMatchObject({compiled: true, values: {speed: 2, label: '가'}});

  // 인스펙터: 공개 값이 칸이 되고, 바꾼 값만 노드에 남는다
  await call(page, 'selection.set', {ids: [id]});
  const speed = page.locator('[data-component="script"] [data-key="values.speed"] input');
  await expect(speed).toHaveValue('2');
  await speed.fill('5');
  await speed.press('Enter');
  await expect.poll(async () => (await call(page, 'scene.node', {id}) as any).components.script.values).toEqual({speed: 5});
  await shot(page, 'game-bench.png');
  await play(page).click();
  await expect.poll(async () => (await state(page)).speed).toBe(5);
  await play(page).click();

  // 오류: 목록에 줄 번호와 함께 보인다
  // 틀린 글은 바로, 도는 중 오류는 줄 번호와 함께. 여기서는 AI처럼 명령으로 쓴다(편집기의 자동 들여쓰기를 피한다)
  await call(page, 'script.file.set', {path: 'script.ts', text: 'const = ;'});
  await expect(bench.locator('.pr-script-error')).toContainText('script.ts');
  await call(page, 'edit.undo');
  await expect(bench.locator('.pr-script-error')).toHaveCount(0);
  await call(page, 'script.file.set', {path: 'script.ts', text: 'export default class extends Script {\n  start() {\n    const a: any = null;\n    a.b = 1;\n  }\n}\n'});
  await expect.poll(async () => (await call(page, 'script.get') as any).files['script.js'] ?? '').toContain('a.b = 1');
  await play(page).click();
  await expect(bench.locator('.pr-script-error')).toContainText('script.ts:4');
  await play(page).click();
  await call(page, 'edit.undo');

  // .prism에 담고 다시 열면 막혀 있다. 플레이를 누르면 묻는다
  await stubDialogs(app, file, file);
  await clickMenu(app, page, '파일', '다른 이름으로 저장');
  await expect.poll(async () => (await call(page, 'status.get') as any).dirty).toBe(false);
  await page.waitForTimeout(1000);  // 브라우저 판은 내려받기가 끝나야 한다
  await app.close();

  // 받은 사람: 새로 켠 에디터에서 연다
  const got = await launch(newUserData());
  await stubDialogs(got.app, file, null);
  await got.page.locator('.pr-workspaces button', {hasText: '게임'}).click();
  const trust = got.page.locator('.pr-script-bench');
  await clickMenu(got.app, got.page, '파일', '열기');
  await expect.poll(async () => (await call(got.page, 'script.list') as any).blocked, {timeout: 60_000}).toBe(true);
  await expect(trust.locator('.pr-ui-trust')).toBeVisible();
  await play(got.page).click();
  await got.page.locator('.pr-ask button', {hasText: '취소'}).click();
  expect((await call(got.page, 'play.state') as any).active).toBe(false);
  await play(got.page).click();
  await got.page.locator('.pr-ask button', {hasText: '켜고 시작'}).click();
  await expect.poll(async () => (await state(got.page)).speed).toBe(5);
  await expect(trust.locator('.pr-ui-trust')).toBeHidden();
  await got.app.close();
});
