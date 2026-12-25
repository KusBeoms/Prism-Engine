// 엔진 고르기: 네이티브로 켜기, 도중에 죽으면 하던 작업째 웹 엔진으로, 사람이 바꿔도 작업이 그대로, 못 띄우면 까닭.
// 네이티브 빌드(prism_editor_host)와 그래픽 장치가 있어야 돈다. 브라우저 판에는 엔진 고르기가 없다.
import {test, expect, type Page} from '@playwright/test';
import {execFileSync} from 'node:child_process';
import {existsSync, mkdtempSync, readFileSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {findHostExe} from '../src/main/host.js';
import {call, clickMenu, isBrowser, launch, newUserData, root, shot, stubDialogs, treeNames} from './helpers.js';

const exe = isBrowser ? null : findHostExe(root);
test.skip(!exe, '네이티브 엔진이 없음 (cmake --build --preset native --target prism_editor_host)');
test.beforeAll(() => {delete process.env.PRISM_ENGINE;});  // 설정으로 고르는 길을 본다

const kind = (page: Page) => page.evaluate(() => (globalThis as {prismEditor?: {engine: {kind: string}; lastStamp(): unknown}}).prismEditor?.engine.kind).catch(() => null);
const until = (page: Page, k: string) => expect.poll(async () => await kind(page) === k && await page.evaluate(() => (globalThis as any).prismEditor.lastStamp() != null).catch(() => false), {timeout: 90_000}).toBe(true);
const status = (page: Page) => page.locator('.pr-status-engine');
const notes = (page: Page) => call(page, 'log.list', {limit: 30}).then((r) => JSON.stringify(r));
/** 이 에디터가 띄운 호스트만 (다른 에디터의 것을 건드리지 않게 부모로 찾는다) */
const hostPid = (parent: number) => Number(execFileSync('pgrep', ['-P', String(parent), '-f', 'prism_editor_host']).toString().trim().split('\n')[0]);
const native = (data = newUserData()) => {writeFileSync(path.join(data, 'engine.json'), '{"engine":"native"}'); return data;};

test('네이티브 엔진이 죽으면 하던 작업째 웹 엔진으로 간다', async () => {
  test.skip(process.platform === 'win32', 'pgrep이 없음');
  const file = path.join(mkdtempSync(path.join(tmpdir(), 'prism-switch-')), '거리.prism');
  const data = native();
  const {app, page} = await launch(data);
  await until(page, 'native');
  await expect(status(page)).toContainText('네이티브');
  await call(page, 'scene.create', {name: '저장한 상자', shape: 'box'});
  await stubDialogs(app, null, file);
  await clickMenu(app, page, '파일', '다른 이름으로 저장');
  await expect.poll(() => existsSync(file)).toBe(true);
  await call(page, 'scene.create', {name: '저장 안 한 공', shape: 'sphere'});
  await page.waitForTimeout(2500);  // 손을 멈추면 1초 안에 적어 둔다
  const saved = readFileSync(file);
  process.kill(hostPid(app.electron!.process().pid!), 'SIGKILL');
  await until(page, 'wasm');
  await expect.poll(() => treeNames(page)).toEqual(expect.arrayContaining(['저장한 상자', '저장 안 한 공']));
  await expect(status(page)).toContainText('웹');
  expect(await notes(page)).toContain('네이티브 엔진이 멈춰 웹 엔진으로 바꿈');
  expect(readFileSync(file).equals(saved)).toBe(true);  // 사람이 저장하기 전에는 파일을 건드리지 않는다
  await shot(page, 'engine-fallback.png');
  // 이어서 저장하면 같은 파일에
  await page.locator('.pr-status').click({position: {x: 5, y: 5}});
  await page.keyboard.press('Control+s');
  await expect.poll(() => readFileSync(file).equals(saved)).toBe(false);
  // 고른 설정은 그대로다: 다음에 켜면 다시 네이티브로
  expect(readFileSync(path.join(data, 'engine.json'), 'utf8')).toContain('native');
  await app.close();
});

test('엔진을 바꿔도 하던 작업이 남고 고른 엔진을 기억한다', async () => {
  const data = native();
  let {app, page} = await launch(data);
  await until(page, 'native');
  await call(page, 'scene.create', {name: '오가는 상자', shape: 'box'});
  const go = (action: string) => page.evaluate((a) => {void (globalThis as any).prismEditor.run(a);}, action);
  await go('engine.wasm');
  await until(page, 'wasm');
  await expect.poll(() => treeNames(page)).toContain('오가는 상자');
  await call(page, 'scene.create', {name: '웹에서 만든 공', shape: 'sphere'});
  await go('engine.native');
  await until(page, 'native');
  await expect.poll(() => treeNames(page)).toEqual(expect.arrayContaining(['오가는 상자', '웹에서 만든 공']));
  expect((await call(page, 'file.status') as {scenes: {dirty: boolean}[]}).scenes.some((s) => s.dirty)).toBe(true);
  await shot(page, 'engine-native.png');
  await app.close();
  expect(JSON.parse(readFileSync(path.join(data, 'engine.json'), 'utf8'))).toEqual({engine: 'native'});
});

test('네이티브를 못 띄우면 까닭을 알리고 웹 엔진으로 켠다', async () => {
  const bad = path.join(mkdtempSync(path.join(tmpdir(), 'prism-switch-')), 'prism_editor_host');
  writeFileSync(bad, '실행 파일이 아님');
  process.env.PRISM_HOST_EXE = bad;
  try {
    const {app, page} = await launch(native());
    await until(page, 'wasm');
    expect(await notes(page)).toContain('네이티브 엔진을 띄우지 못해 웹 엔진으로 켬');
    await app.close();
  } finally {
    delete process.env.PRISM_HOST_EXE;
  }
});

test('웹 엔진에서 만든 내 재질과 설정이 네이티브로 처음 켤 때 따라온다', async () => {
  const data = newUserData();
  writeFileSync(path.join(data, 'engine.json'), '{"engine":"wasm"}');
  let {app, page} = await launch(data);
  await until(page, 'wasm');
  await call(page, 'material.create', {name: '내 빨간 재질'});
  // IndexedDB(Emscripten IDBFS)에 적힐 때까지
  await expect.poll(() => page.evaluate(() => new Promise<boolean>((done) => {
    const open = indexedDB.open('/prism');
    open.onerror = () => done(false);
    open.onsuccess = () => {
      const all = open.result.transaction('FILE_DATA').objectStore('FILE_DATA').getAll();
      all.onerror = () => done(false);
      all.onsuccess = () => {
        open.result.close();
        done(all.result.some((f) => f.contents && new TextDecoder().decode(f.contents).includes('내 빨간 재질')));
      };
    };
  })), {timeout: 30_000}).toBe(true);
  await app.close();
  ({app, page} = await launch(native(data)));
  await until(page, 'native');
  expect(JSON.stringify(await call(page, 'asset.list', {}))).toContain('내 빨간 재질');
  await app.close();
});
