// @vitest-environment node
import {execFileSync} from 'node:child_process';
import {mkdtempSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {afterEach, beforeEach, expect, it} from 'vitest';
import {FreezeLog, type FreezeLogOptions} from '../src/main/freeze-log.js';

let dir = '';
let log: FreezeLog;
const make = (o: FreezeLogOptions = {}) => (log = new FreezeLog(dir, o));
const text = () => {try {return readFileSync(path.join(dir, 'freeze.log'), 'utf8');} catch {return '';}};
beforeEach(() => {dir = mkdtempSync(path.join(tmpdir(), 'prism-freeze-'));});
afterEach(() => {log.close(); rmSync(dir, {recursive: true, force: true});});

it('느린 명령만 이름과 시간으로 남긴다', () => {
  make();
  log.mark('terrain.brush', -1);
  log.mark('terrain.brush', 40);
  expect(text()).toBe('');
  log.mark('city.road.add', -1);
  log.mark('city.road.add', 812.4);
  expect(text()).toMatch(/^\S+Z 느린 명령 city\.road\.add 812 ms\n$/);
});

it('main이 막혀 있어도 감시 스레드가 도는 명령을 적는다', async () => {
  make({slowMs: 100});
  await new Promise((r) => setTimeout(r, 300));  // 스레드가 뜰 틈
  log.around('city.new', () => {const end = Date.now() + 700; while (Date.now() < end) { /* 막음 */ }});
  const lines = text().trim().split('\n');
  const running = lines.filter((l) => l.includes('명령 도는 중 city.new'));
  expect(running.length).toBeGreaterThanOrEqual(2);
  expect(running.length).toBeLessThanOrEqual(5);  // 100, 200, 400 ms (바쁜 기계에서는 더 오래 막힌다)
  expect(lines.at(-1)).toMatch(/느린 명령 city\.new \d{3,} ms/);
});

it('화면이 답하지 않으면 도는 명령이나 바로 앞 명령과 함께 적고, 풀리면 적는다', () => {
  make();
  expect(log.tick(2000, 10_000)).toBe(true);
  log.answered(2000, 10_005);
  expect(log.tick(2000, 12_000)).toBe(true);
  log.mark('terrain.brush', -1);
  for (const t of [14_000, 16_000, 18_000]) expect(log.tick(2000, t)).toBe(false);
  log.answered(2000, 19_000);
  log.mark('terrain.brush', 10);
  log.longTask(900);
  log.longTask(100);
  const t = text();
  expect(t.match(/화면 답 없음 \d\.0초째, 도는 명령 terrain\.brush/g)).toEqual([
    '화면 답 없음 2.0초째, 도는 명령 terrain.brush', '화면 답 없음 4.0초째, 도는 명령 terrain.brush']);
  expect(t).toContain('화면 다시 답함, 7.0초 만에');
  expect(t).toMatch(/화면 막힘 900 ms, 바로 앞 명령 terrain\.brush/);
  expect(t).not.toContain('100 ms');
});

it('잠자기로 타이머가 늦은 것은 화면 탓으로 적지 않는다', () => {
  make();
  log.tick(2000, 10_000);
  expect(log.tick(2000, 9_000_000)).toBe(true);
  expect(text()).toBe('');
});

it('이름이나 까닭 자리에 온 다른 글(경로, 씬 내용)은 적지 않는다', () => {
  make();
  log.mark('/Users/someone/비밀.prism', 900);
  log.mark({name: 'x'}, 900);
  log.gone('화면 프로세스', 'crashed\n/비밀', 5);
  const t = text();
  expect(t).not.toMatch(/Users|비밀|\//);
  expect(t).toContain('느린 명령 ? 900 ms');
  expect(t.trim().split('\n')).toHaveLength(3);
});

it('화면 오류는 종류만, 같은 것은 1분에 한 번만 적는다', () => {
  make();
  log.mark('city.put', -1);
  const oom = 'Uncaught RuntimeError: Aborted(Cannot enlarge memory arrays) at /Users/someone/비밀.prism';
  for (const t of [0, 16, 32, 61_000]) log.pageError(oom, t);
  log.pageError('Uncaught TypeError: 비밀 is not a function', 0);
  const lines = text().trim().split('\n');
  expect(lines).toHaveLength(3);
  expect(lines[0]).toMatch(/화면 오류 RuntimeError \(메모리 부족\), 도는 명령 city\.put$/);
  expect(text()).not.toMatch(/비밀|Users/);
});

/** 모든 일을 한 번씩 부른다. 하나라도 던지면 에디터 main이 죽는다 */
async function useAll(l: FreezeLog) {
  for (let i = 0; i < 50; ++i) l.write(`줄 ${i}`);
  l.mark('city.put', -1);
  l.mark('city.put', 900);
  expect(l.around('city.put', () => 7)).toBe(7);
  l.longTask(900);
  l.pageError('RuntimeError: Aborted');
  l.tick(2000, 10_000);
  l.tick(2000, 12_000);
  l.answered(2000, 15_000);
  l.gone('GPU 프로세스', 'crashed', 5);
  l.begin('city.put');  // 감시 스레드도 쓰기에 실패한다
  await new Promise((r) => setTimeout(r, 400));
  l.end('city.put', 400);
}

it('로그 폴더를 만들 수 없어도 던지지 않는다', async () => {
  writeFileSync(path.join(dir, 'file'), '');
  log = new FreezeLog(path.join(dir, 'file', 'logs'), {slowMs: 100});
  await useAll(log);
  expect(readFileSync(path.join(dir, 'file'), 'utf8')).toBe('');
});

// 진짜로 꽉 찬 디스크: 작은 디스크 그림을 붙여 끝까지 채운다
it.runIf(process.platform === 'darwin')('디스크가 가득 차도(ENOSPC) 던지지 않고, 자리가 나면 다시 적는다', async () => {
  const name = path.basename(dir), img = path.join(dir, 'd.dmg'), vol = path.join('/Volumes', name);
  execFileSync('hdiutil', ['create', '-size', '2m', '-fs', 'HFS+', '-volname', name, img], {stdio: 'ignore'});
  execFileSync('hdiutil', ['attach', '-nobrowse', img], {stdio: 'ignore'});
  try {
    log = new FreezeLog(path.join(vol, 'logs'), {slowMs: 100, maxBytes: 300, keep: 3});
    log.write('차기 전');
    let code = '';
    for (let size = 1 << 20, n = 0; size >= 1; n++)
      try {writeFileSync(path.join(vol, `fill${n}`), Buffer.alloc(size));} catch (e) {code = (e as {code: string}).code; size >>= 1;}
    expect(code).toBe('ENOSPC');
    await useAll(log);
    for (const f of readdirSync(vol)) if (f.startsWith('fill')) rmSync(path.join(vol, f));
    log.write('자리 남');
    expect(readFileSync(log.file, 'utf8')).toContain('자리 남');
  } finally {
    log.close();
    execFileSync('hdiutil', ['detach', '-force', vol], {stdio: 'ignore'});
  }
}, 60_000);

it('크기 상한을 넘으면 돌려 쓰고 오래된 것부터 버린다', () => {
  make({maxBytes: 1000, keep: 3});
  for (let i = 0; i < 200; ++i) log.write(`줄 ${i}`);
  expect(readdirSync(dir).sort()).toEqual(['freeze.1.log', 'freeze.2.log', 'freeze.log']);
  for (const f of readdirSync(dir)) expect(statSync(path.join(dir, f)).size).toBeLessThan(1100);
  expect(text()).toContain('줄 199');
  expect(readFileSync(path.join(dir, 'freeze.2.log'), 'utf8')).not.toContain('줄 0\n');
});
