// 온라인: 에디터 둘이 진짜 중계 서버(net/relay.mjs)로 만나 서로의 선수가 움직이는 것을 본다
import type {AddressInfo} from 'node:net';
import {test, expect, type Page} from '@playwright/test';
// @ts-ignore 타입이 없는 서버 파일
import {startRelay} from '../../net/relay.mjs';
import {call, clickMenu, drawSmall, isSoft, launch, newUserData, shot} from './helpers.js';

type V3 = [number, number, number];
const LONG = process.env.CI ? 180_000 : 20_000;
const runners = async (page: Page) => {
  const {nodes} = await call(page, 'scene.find', {query: 'Runner'}) as {nodes: {id: number; name: string}[]};
  const out: V3[] = [];
  for (const n of nodes) out.push((await call(page, 'scene.node', {id: n.id}) as {components: {transform: {position: V3}}}).components.transform.position);
  return out.filter((p) => p[1] > 116);  // 본보기는 아래에 숨어 있다
};
const errors = async (page: Page) => (await call(page, 'script.status') as {errors: unknown[]}).errors;

test('온라인 공놀이: 둘이 한 방에서 서로 움직이는 것을 본다', async () => {
  test.setTimeout(isSoft ? 1_800_000 : 180_000);
  const server = await startRelay({port: 0});
  const url = `ws://localhost:${(server.address() as AddressInfo).port}`;
  const all = await Promise.all([launch(newUserData()), launch(newUserData())]);
  const [a, b] = all.map((x) => x.page);
  try {
    // 둘을 한꺼번에 소프트웨어로 그리면 한 장에 십수 초가 걸린다. 여기서는 연결을 보므로 3D 뷰를 작고 거칠게 그린다
    for (const p of [a, b]) await drawSmall(p);
    for (const {app, page} of all) {
      await clickMenu(app, page, '만들기', '예제 게임: 온라인 공놀이');
      await expect.poll(async () => (await call(page, 'script.list') as {files: {compiled: boolean}[]}).files.map((f) => f.compiled)).toEqual([true, true]);
      await call(page, 'net.server.set', {url});
      await page.evaluate(() => {HTMLCanvasElement.prototype.requestPointerLock = async () => {};});
      await page.locator('.pr-play button').first().click();
      await expect(page.frameLocator('iframe.pr-game-ui').locator('#host')).toBeVisible({timeout: LONG});
    }
    const [hudA, hudB] = [a, b].map((p) => p.frameLocator('iframe.pr-game-ui'));

    await hudB.locator('#code').fill('ZZZZZZ');  // 없는 방
    await hudB.locator('#join').click();
    await expect(hudB.locator('#note')).toContainText('방', {timeout: LONG});

    await hudA.locator('#host').click();
    await expect(hudA.locator('#room')).toHaveText(/^[2-9A-HJ-NP-Z]{6}$/, {timeout: LONG});
    await hudB.locator('#code').fill((await hudA.locator('#room').textContent())!.toLowerCase());
    await hudB.locator('#code').press('Enter');
    for (const h of [hudA, hudB]) await expect(h.locator('#people')).toHaveText('2', {timeout: LONG});
    for (const p of [a, b]) await expect.poll(async () => (await runners(p)).length, {timeout: LONG}).toBe(2);
    await shot(a, 'online-host.png');

    // 저마다 앞으로 걸으면 상대 화면에서도 그 선수가 간다. 방장은 왼쪽(x -4), 손님은 오른쪽(x 4)
    for (const [mover, other, side] of [[a, b, -1], [b, a, 1]] as const) {
      const z = async (p: Page) => (await runners(p)).find((r) => Math.sign(r[0]) === side)![2];
      const from = await z(other);
      await mover.locator('canvas').first().focus();
      await mover.keyboard.down('KeyS');
      await expect.poll(async () => await z(other) - from, {timeout: LONG}).toBeGreaterThan(1.5);
      await mover.keyboard.up('KeyS');
      await expect.poll(async () => Math.abs(await z(mover) - await z(other)), {timeout: LONG}).toBeLessThan(0.05);  // 멈추면 같은 자리
    }
    await shot(b, 'online-guest.png');
    for (const p of [a, b]) expect(await errors(p)).toEqual([]);

    // 플레이를 끝내면 방에서 나가고, 남은 사람은 까닭을 본다
    await a.locator('.pr-play button').first().click();
    await expect(hudB.locator('#note')).toContainText('방이 끝남', {timeout: LONG});
    expect(await call(a, 'net.info')).toMatchObject({phase: 'off'});
    await expect.poll(async () => (await runners(b)).length, {timeout: LONG}).toBeLessThan(2);
  } catch (e) {
    // 가끔만 떨어지는 검사다: 어느 쪽이 멈췄는지 남긴다
    for (const p of [a, b]) for (const name of ['play.state', 'script.status', 'net.info', 'ui.state.get'])
      console.log(p === a ? '방장' : '손님', name, JSON.stringify(await call(p, name).catch(String)));
    throw e;
  } finally {
    await Promise.all(all.map((x) => x.app.close()));
    server.close();
  }
});
