// 멈춤 기록: 화면을 일부러 막고, 막혀 있는 동안 로그 파일에 까닭이 남는지 본다 (Electron만)
import {expect, test} from '@playwright/test';
import {execFileSync} from 'node:child_process';
import {existsSync, mkdtempSync, readFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {call, clickMenu, isBrowser, launch, newUserData, root} from './helpers.js';

test('막힌 동안에도 도는 명령이 남고, 풀린 뒤 걸린 시간이 남는다', async () => {
  test.skip(isBrowser, '로그 파일은 Electron에만 있다');
  test.setTimeout(180_000);
  const dir = newUserData();
  const {app, page} = await launch(dir);
  const file = path.join(dir, 'logs', 'freeze.log');
  const text = () => existsSync(file) ? readFileSync(file, 'utf8') : '';
  await expect.poll(text).toMatch(/켜짐 \S+, Electron/);

  // 엔진이 부르는 것과 같은 길로 시작만 알린 채 화면을 6.5초 막는다
  // (evaluate 안에서 막으면 브라우저가 긴 일로 세지 않아 타이머로 넘긴다)
  await page.evaluate(() => void setTimeout(() => {
    (globalThis as any).prismHost.markCommand('test.stuck', -1);
    const end = performance.now() + 6500;
    while (performance.now() < end) { /* 막음 */ }
    (globalThis as any).prismHost.markCommand('test.stuck', 6500);
  }));
  await expect.poll(text, {timeout: 6000, intervals: [100]}).toMatch(/명령 도는 중 test\.stuck/);
  await expect.poll(text, {timeout: 6000, intervals: [100]}).toMatch(/화면 답 없음 \S+째, 도는 명령 test\.stuck/);
  expect(text()).not.toContain('느린 명령 test.stuck');  // 여기까지는 아직 막혀 있다
  await expect.poll(text).toMatch(/느린 명령 test\.stuck 6500 ms/);
  await expect.poll(text).toMatch(/화면 다시 답함/);
  await expect.poll(text).toMatch(/화면 막힘 6\d\d\d ms/);

  // 엔진이 중단된 때와 같은 오류: 글은 빼고 종류만
  await page.evaluate(() => void setTimeout(() => {throw new WebAssembly.RuntimeError('Aborted(비밀글)');}));
  await expect.poll(text).toMatch(/화면 오류 RuntimeError \(엔진 중단\)/);
  expect(text()).not.toContain('비밀글');

  // 진짜 엔진 명령: 2.5 km 도시를 넣자마자 요약을 물으면 도시를 다 만들 때까지 막힌다. 넣은 값은 남지 않는다
  await call(page, 'scene.create', {name: '비밀이름'});
  const gen = path.join(mkdtempSync(path.join(tmpdir(), 'prism-city-')), 'city.json');
  execFileSync('python3', [path.resolve(root, '..', 'tools', 'bench', 'city_gen.py'), '--size', '2500', '--out', gen]);
  const scene = (await call(page, 'scene.list') as {active: string}).active;
  await page.evaluate(([scene, city]) => {  // 한 번에 불러 사이에 프레임이 끼지 않게 (프레임이 먼저 만들면 안 느리다)
    const e = (globalThis as any).prismEditor.engine;
    e.call('city.put', {scene, city});
    e.call('city.info');
  }, [scene, JSON.parse(readFileSync(gen, 'utf8'))] as const);
  const slow = await call(page, 'perf.slow') as {threshold_ms: number; commands: {name: string; ms: number}[]};
  expect(slow.threshold_ms).toBe(500);
  for (const c of slow.commands) expect(text()).toContain(`느린 명령 ${c.name} ${Math.round(c.ms)} ms`);
  expect(slow.commands.map((c) => c.name).join()).toContain('city.info');
  expect(text()).not.toContain('비밀이름');

  // 도움말 > 로그 폴더 열기: 그 폴더를 연다
  await app.electron!.evaluate(({shell}) => {
    shell.openPath = (async (p: string) => {(globalThis as any).openedPath = p; return '';}) as any;
  });
  await clickMenu(app, page, '도움말', '로그 폴더 열기');
  await expect.poll(() => app.electron!.evaluate(() => (globalThis as any).openedPath)).toBe(path.join(dir, 'logs'));
  await app.close();
  expect(text()).toMatch(/ 꺼짐\n$/);
});

test('화면 프로세스가 끝나면 까닭과 코드가 남는다', async () => {
  test.skip(isBrowser, '로그 파일은 Electron에만 있다');
  const dir = newUserData();
  const {app} = await launch(dir);
  await app.electron!.evaluate(({BrowserWindow}) => BrowserWindow.getAllWindows()[0].webContents.forcefullyCrashRenderer());
  await expect.poll(() => readFileSync(path.join(dir, 'logs', 'freeze.log'), 'utf8')).toMatch(/화면 프로세스 끝남: (crashed|killed), 코드 -?\d+/);
  await app.close();
});
