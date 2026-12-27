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
  await clickMenu(app, page, '만들기', '예제 게임: 하늘섬 별 모으기');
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

test('2인 미니 축구: 두 사람의 키, 골, 키 바꾸기와 저장', async () => {
  test.setTimeout(1_200_000);
  const {app, page} = await launch(newUserData());
  await noLock(page);
  await clickMenu(app, page, '만들기', '예제 게임: 2인 미니 축구');
  await expect.poll(async () => (await call(page, 'script.list') as {files: {compiled: boolean}[]}).files.map((f) => f.compiled)).toEqual([true, true]);
  await play(page).click();
  const hud = page.frameLocator('iframe.pr-game-ui');
  await expect.poll(async () => (await state(page)).keys, {timeout: 60_000}).toEqual({'kick': 'Space', 'p2-kick': 'Enter'});
  await expect(hud.locator('#a')).toHaveText('0');
  const errors = async () => (await call(page, 'script.status') as {errors: unknown[]}).errors;
  const keys = pad(page);
  const one = (await nodes(page, 'Player 1'))[0].id, two = (await nodes(page, 'Player 2'))[0].id, ball = (await nodes(page, 'Ball'))[0].id;
  const moved = async (want: string[], ok: () => Promise<boolean>) => {
    await keys(want);
    await expect.poll(ok, {timeout: 120_000}).toBe(true);
    await keys([]);
  };
  // 화살표는 2번만, WASD는 1번만 움직인다
  const [x1] = await place(page, one);
  await moved(['ArrowDown'], async () => (await place(page, two))[2] > 4);  // 공이 갈 길을 비킨다
  expect((await place(page, one))[0]).toBeCloseTo(x1, 3);

  // 설정에서 1번의 차기 키를 바꾸고 한 골 내기로
  await page.keyboard.press('KeyM', {delay: 200});
  await expect(hud.locator('#menu')).toBeVisible();
  await hud.locator('button[data-key="kick"]').click();
  await expect(hud.locator('button[data-key="kick"]')).toContainText('바꿀 키를 누르세요');
  await page.keyboard.press('KeyF', {delay: 200});
  await expect(hud.locator('button[data-key="kick"]')).toContainText('KeyF');
  await hud.locator('#limit').selectOption('1');
  await shot(page, 'soccer-menu.png');
  await hud.locator('#close').click();
  await expect(hud.locator('#menu')).toBeHidden();

  // 1번이 공을 몰고 오른쪽 골대로
  for (const end = Date.now() + (isSoft ? 600_000 : 60_000); (await state(page)).score?.[0] !== 1;) {
    if (Date.now() > end) throw new Error(`골을 못 넣음: 선수 ${await place(page, one)}, 공 ${await place(page, ball)}`);
    const [x, , z] = await place(page, one), [bx, , bz] = await place(page, ball);
    const want: string[] = [], behind = x < bx - 0.5;
    if (behind && Math.abs(bz - z) < 0.15) want.push('KeyD');
    else {  // 공 뒤로 돌아간다
      if (x > bx - 1.2) want.push('KeyA');
      const dz = bz - z + (behind ? 0 : z < bz ? -1 : 1);
      if (Math.abs(dz) > 0.1) want.push(dz < 0 ? 'KeyW' : 'KeyS');
    }
    await keys(want);
    if (isSoft) {
      await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r))));
      await call(page, 'play.step', {frames: want[0] === 'KeyD' ? 15 : 4});  // 곧게 몰 때는 성큼성큼 (그림 한 장이 몇 초인 CI)
    } else await page.waitForTimeout(30);
  }
  await keys([]);
  if (isSoft) await call(page, 'play.pause', {on: false});
  await shot(page, 'soccer-goal.png');
  await expect(hud.locator('#end')).toBeVisible({timeout: 120_000});
  await expect(hud.locator('#wins')).toContainText('1번 1승');
  expect(await errors()).toEqual([]);
  await play(page).click();
  await expect(page.locator('iframe.pr-game-ui')).toHaveCount(0);

  // 저장은 남고 편집하던 씬은 그대로다
  expect((await call(page, 'game.save.get', {slot: 'main'}) as {data: {wins: number[]}}).data.wins).toEqual([1, 0]);
  expect((await call(page, 'input.get') as {actions: Record<string, string[]>}).actions.kick).toEqual(['Space', 'Pad0']);
  await play(page).click();
  await expect.poll(async () => (await state(page)).keys, {timeout: 60_000}).toEqual({'kick': 'KeyF', 'p2-kick': 'Enter'});
  expect((await state(page)).limit).toBe(1);
  await app.close();
});

test('5대5 축구: 열 명이 부딪히지 않고 자리를 지키며 공을 쫓는다', async () => {
  test.setTimeout(1_200_000);
  const {app, page} = await launch(newUserData());
  await noLock(page);
  await clickMenu(app, page, '만들기', '예제 게임: 5대5 축구');
  await play(page).click();
  type Agents = {agents: {id: number; state: string; feet: V3}[]};
  await expect.poll(async () => (await call(page, 'nav.agents') as Agents).agents.length, {timeout: 60_000}).toBe(9);
  const ball = (await nodes(page, 'Ball'))[0].id, [x0, , z0] = await place(page, ball);
  if (isSoft) await call(page, 'play.step', {frames: 300});
  else await page.waitForTimeout(5000);
  const {agents} = await call(page, 'nav.agents') as Agents;
  const [x, , z] = await place(page, ball);
  expect(Math.hypot(x - x0, z - z0) + ((await state(page)).score as number[]).reduce((a, b) => a + b, 0)).toBeGreaterThan(0.5);
  for (const [i, a] of agents.entries()) for (const b of agents.slice(i + 1)) expect(Math.hypot(a.feet[0] - b.feet[0], a.feet[2] - b.feet[2])).toBeGreaterThan(0.5);
  for (const a of agents) expect(a.feet[1]).toBeGreaterThan(119.9);
  await shot(page, 'team.png');
  expect((await call(page, 'script.status') as {errors: unknown[]}).errors).toEqual([]);
  await app.close();
});

test('쫓아오는 적: 적이 벽을 돌아 찾아와 때린다', async () => {
  test.setTimeout(1_200_000);
  const {app, page} = await launch(newUserData());
  await noLock(page);
  await clickMenu(app, page, '만들기', '예제 게임: 쫓아오는 적');
  await play(page).click();
  await expect.poll(async () => (await state(page)).hp, {timeout: 60_000}).toBe(5);
  if (isSoft) for (let i = 0; i < 4; ++i) await call(page, 'play.step', {frames: 300});
  await expect.poll(async () => (await state(page)).hp, {timeout: 60_000}).toBeLessThan(5);
  await shot(page, 'hunt.png');
  expect((await call(page, 'script.status') as {errors: unknown[]}).errors).toEqual([]);
  await app.close();
});

test('도시 운전: 앞으로 몰면 첫 관문을 지나고, 치인 허수아비는 쓰러진다', async () => {
  test.setTimeout(1_200_000);
  const {app, page} = await launch(newUserData());
  await noLock(page);
  await clickMenu(app, page, '만들기', '예제 게임: 도시 운전');
  // 허수아비 하나를 첫 관문 앞에 둔다
  await call(page, 'scene.set', {ids: [(await nodes(page, 'Dummy'))[0].id], component: 'transform', value: {position: [20, 120, 22]}});
  await play(page).click();
  await expect.poll(async () => (await state(page)).total, {timeout: 60_000}).toBe(9);
  await call(page, 'input.send', {events: [['key', 'KeyW', 1]]});
  for (let i = 0; i < 400 && !((await state(page)).passed > 0); ++i) {
    if (isSoft) await call(page, 'play.step', {frames: 30});
    else await page.waitForTimeout(50);
    if ((await state(page)).hits > 0 && i % 10 === 0) await shot(page, 'drive.png');
  }
  expect(await state(page)).toMatchObject({passed: 1, hits: 1});
  await call(page, 'input.send', {events: [['release']]});
  expect((await call(page, 'script.status') as {errors: unknown[]}).errors).toEqual([]);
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

test('디버거: 줄 번호 옆을 눌러 멈추고, 한 줄씩 가고, 이어 간다', async () => {
  test.setTimeout(600_000);
  const {app, page} = await launch(newUserData());
  await page.locator('.pr-workspaces button', {hasText: '게임'}).click();
  await call(page, 'script.file.set', {path: 'a.ts', text: `export default class extends Script {
  hp: number = 5;
  update(dt: number) {
    const twice: number = this.hp * 2;
    ui.set('twice', twice);
    this.hp += 1;
  }
}
`});
  await call(page, 'scene.create', {name: 'Bug', shape: 'empty', components: {script: {file: 'a.ts'}}});
  const bench = page.locator('.pr-script-bench');
  await expect(bench.locator('.pr-ui-row[data-file="a.ts"]')).toBeVisible();
  await expect(bench.locator('.monaco-editor .view-line').nth(5)).toBeVisible({timeout: 60_000});
  await bench.locator('.monaco-editor .line-numbers', {hasText: /^4$/}).click();
  const debug = bench.locator('.pr-debug');
  await expect(debug).toBeVisible();
  await expect(bench.locator('.pr-code-point')).toHaveCount(1);
  await play(page).click();
  await expect(debug.locator('[role=status]')).toContainText('a.ts:4에서 멈춤', {timeout: 60_000});
  await expect(bench.locator('.pr-code-stopped')).toHaveCount(1);
  await expect(debug.locator('.pr-debug-vars')).toContainText('hp: 5');
  await debug.locator('[data-step=over]').click();
  await expect(debug.locator('[role=status]')).toContainText('a.ts:5에서 멈춤');
  await expect(debug.locator('.pr-debug-vars')).toContainText('twice10');
  await shot(page, 'game-debug.png');
  await bench.locator('.monaco-editor .line-numbers', {hasText: /^4$/}).click();  // 빼고 이어 간다
  await expect(bench.locator('.pr-code-point')).toHaveCount(0);
  await debug.locator('[data-step=continue]').click();
  await expect.poll(async () => (await state(page)).twice, {timeout: 60_000}).toBeGreaterThan(14);
  await play(page).click();
  await app.close();
});
