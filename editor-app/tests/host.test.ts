// 네이티브 호스트 다리와 이번 실행의 엔진 고르기: 묻고 답하기, 그림, 못 뜰 때와 도중에 죽을 때 웹 엔진으로 돌아가기, 하던 작업 옮기기.
// 진짜 prism_editor_host 대신 같은 말을 하는 가짜 호스트(node 스크립트)로 본다. 윈도우의 관은 호스트가 만들어 이 가짜로는 못 본다(host_check.mjs --pipes가 본다).
import {afterAll, beforeAll, describe, expect, it} from 'vitest';
import {chmodSync, existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {EngineSession, type SessionOptions} from '../src/main/engine-session.js';
import {exitReason, HostProcess} from '../src/main/host.js';
import {inputOf} from '../src/app/native-engine.js';

const fake = `#!${process.execPath}
const fs = require('node:fs');
const a = process.argv.slice(2);
if (a.includes('--rescue')) {
  const [from, to] = a.slice(a.indexOf('--rescue') + 1);
  if (fs.readFileSync(from, 'utf8') === 'bad') {console.error('[host] 읽을 수 없음'); process.exit(1);}
  fs.writeFileSync(to, 'PK' + fs.readFileSync(from, 'utf8'));
  process.exit(0);
}
if (process.env.FAKE_FAIL) {console.error('[host] 그래픽 장치를 쓰지 못함: 시험'); process.exit(3);}
const arg = (k) => a[a.indexOf(k) + 1];
const fin = fs.openSync(arg('--in'), 'r');
const fout = fs.openSync(arg('--out'), 'w');
const fdone = fs.openSync(arg('--frame-out'), 'w');
const done = (o) => fs.writeSync(fdone, JSON.stringify(o) + '\\n');
let buf = Buffer.alloc(0), seq = 0;
const out = (o) => fs.writeSync(fout, JSON.stringify(o) + '\\n');
for (;;) {
  const b = Buffer.alloc(4096);
  const n = fs.readSync(fin, b, 0, b.length, null);
  if (n <= 0) break;
  buf = Buffer.concat([buf, b.subarray(0, n)]);
  let i;
  while ((i = buf.indexOf(10)) >= 0) {
    const m = JSON.parse(buf.subarray(0, i).toString());
    buf = buf.subarray(i + 1);
    if (m.call === 'die') {if (m.args.work) fs.writeFileSync(arg('--journal'), m.args.work); process.kill(process.pid, 'SIGKILL'); for (;;);}
    else if (m.call) out({id: m.id, reply: m.call === 'bad' ? {ok: false, error: '안 됨'} : {ok: true, result: {echo: m.args, origin: m.origin}}});
    else if (m.list) out({id: m.id, reply: [{name: 'scene.create'}]});
    else if (m.changes) out({id: m.id, reply: null});
    else if (m.frame) {
      const w = m.frame.width, h = m.frame.height, head = Buffer.alloc(16);
      head.write('PRFM', 0, 'latin1'); head.writeUInt32LE(++seq, 4); head.writeUInt32LE(w, 8); head.writeUInt32LE(h, 12);
      const px = Buffer.alloc(w * h * 4, 7);
      done({id: m.id, reply: {ok: true, seq, width: w, height: h, inputs: (m.input || []).length}});
      const all = Buffer.concat([head, px]);
      for (let at = 0; at < all.length;) try {at += fs.writeSync(3, all, at);} catch (e) {if (e.code !== 'EAGAIN') throw e;}
    } else if (m.quit) { out({id: m.id, reply: {ok: true}}); process.exit(0); }
  }
}
`;

const base = mkdtempSync(path.join(tmpdir(), 'prism-host-test-'));
const exe = path.join(base, 'fake-host.cjs');
writeFileSync(exe, fake);
chmodSync(exe, 0o755);
afterAll(() => rmSync(base, {recursive: true, force: true}));
const posix = describe.skipIf(process.platform === 'win32');

posix('네이티브 호스트 다리 (가짜 호스트)', () => {
  let host: HostProcess;
  beforeAll(async () => {host = await HostProcess.start(exe);});
  afterAll(() => host.stop());

  it('명령은 막고 답을 받는다 (origin을 넘긴다)', () => {
    expect(host.call('scene.create', {shape: 'box'}, 'mcp')).toEqual({ok: true, result: {echo: {shape: 'box'}, origin: 'mcp'}});
    expect(host.call('bad', {}, 'editor')).toEqual({ok: false, error: '안 됨'});
    expect(host.request({list: true})).toEqual([{name: 'scene.create'}]);
    expect(host.request({changes: true})).toBeNull();
  });

  it('관보다 큰 요청과 답도 잘리지 않고, 여러 번 묻고 답해도 차례가 맞는다', () => {
    const big = '가'.repeat(300_000);
    expect((host.call('x', {big}, 'editor') as {result: {echo: {big: string}}}).result.echo.big).toBe(big);
    for (let i = 0; i < 50; ++i) expect((host.call('x', {i}, 'editor') as {result: {echo: {i: number}}}).result.echo.i).toBe(i);
  });

  it('그림은 막지 않고 받는다: 겹쳐 불러도 차례대로, 그 사이 명령도 된다', async () => {
    const two = [host.frame(4, 3, 1, 0.016, [{t: 'move', x: 1, y: 2}]), host.frame(8, 2, 1, 0.016, [])];
    expect(host.call('x', {i: 1}, 'editor')).toMatchObject({ok: true});
    const [a, b] = await Promise.all(two);
    if ('error' in a || 'error' in b) throw new Error('그림을 받지 못함');
    expect([a.width, a.height, a.seq, a.pixels.length]).toEqual([4, 3, 1, 4 * 3 * 4]);
    expect([b.width, b.height, b.seq, b.pixels[0]]).toEqual([8, 2, 2, 7]);
  });

  it('파일 자리 밖 경로는 막는다', () => {
    expect(host.resolve(path.join(host.root, 'work/1/a.pscene'))).toBe(path.join(host.root, 'work', '1', 'a.pscene'));
    expect(() => host.resolve(path.join(host.root, '../out'))).toThrow();
    expect(() => host.resolve('/etc/passwd')).toThrow();
  });

  it('못 띄우면 기다리지 않고 까닭을 던진다', async () => {
    await expect(HostProcess.start(path.join(base, '없음'))).rejects.toThrow('실행하지 못함');
    process.env.FAKE_FAIL = '1';
    try {await expect(HostProcess.start(exe)).rejects.toThrow('그래픽 장치를 쓰지 못함: 시험');} finally {delete process.env.FAKE_FAIL;}
    expect(exitReason(127, null, 'x: error while loading shared libraries: libvulkan.so.1')).toContain('라이브러리');
    expect(exitReason(null, 'SIGSEGV', '')).toContain('SIGSEGV');
  });
});

posix('이번 실행의 엔진', () => {
  const make = (over: Partial<SessionOptions> = {}) => {
    const userData = mkdtempSync(path.join(base, 'user-'));
    const seen = {lost: '', reloads: 0};
    const s = new EngineSession({userData, fallback: 'native', findExe: () => exe, isChosen: (f) => f === '/집/도시.prism',
      onLost: (why) => {seen.lost = why;}, reload: () => {++seen.reloads;}, ...over});
    return {s, seen, userData};
  };
  const until = async (ok: () => boolean) => {for (let i = 0; !ok(); ++i) {if (i > 400) throw new Error('시간 초과'); await new Promise((r) => setTimeout(r, 10));}};

  it('기본값보다 저장한 설정이, 그보다 PRISM_ENGINE이 앞선다', () => {
    const {s, userData} = make();
    expect(s.wanted()).toBe('native');
    writeFileSync(path.join(userData, 'engine.json'), '{"engine":"wasm"}');
    expect(s.wanted()).toBe('wasm');
    process.env.PRISM_ENGINE = 'native';
    try {expect(s.wanted()).toBe('native');} finally {delete process.env.PRISM_ENGINE;}
  });

  it('호스트가 없거나 못 뜨면 까닭과 함께 웹 엔진으로', async () => {
    const none = await make({findExe: () => null}).s.start();
    expect(none).toMatchObject({kind: 'wasm', note: expect.stringContaining('들어 있지 않음')});
    process.env.FAKE_FAIL = '1';
    try {
      expect(await make().s.start()).toMatchObject({kind: 'wasm', note: expect.stringContaining('그래픽 장치를 쓰지 못함')});
    } finally {delete process.env.FAKE_FAIL;}
  });

  it('도중에 죽으면 적어 둔 작업을 살려 웹 엔진으로 옮긴다', async () => {
    const {s, seen} = make();
    expect((await s.start()).kind).toBe('native');
    s.document = '/집/도시.prism';
    expect(() => s.host!.call('die', {work: '하던 일'}, 'editor')).toThrow();
    await until(() => seen.reloads === 1);
    expect(seen.lost).toContain('SIGKILL');
    expect(await s.start()).toMatchObject({kind: 'wasm', note: expect.stringContaining('멈춰 웹 엔진으로 바꿈')});
    const work = (await s.takeCarried())!;
    expect(work).toMatchObject({path: '/집/도시.prism', name: '도시.prism', dirty: true});
    expect(Buffer.from(work.files[0].bytes).toString()).toBe('PK하던 일');
    expect(s.carriedOpened(true)).toBeNull();
    expect(existsSync(work.kept!)).toBe(true);  // 되살린 것은 파일로도 남긴다
    expect(await s.takeCarried()).toBeNull();
  });

  it('되살리지 못하면 적어 둔 것을 지우지 않고 자리를 알린다', async () => {
    const {s, seen} = make();
    await s.start();
    const journal = s.host!.journal;
    expect(() => s.host!.call('die', {work: 'bad'}, 'editor')).toThrow();
    await until(() => seen.reloads === 1);
    expect(await s.start()).toMatchObject({kind: 'wasm', note: expect.stringContaining(journal)});
    expect(existsSync(journal)).toBe(true);
    rmSync(path.dirname(journal), {recursive: true, force: true});
  });

  it('사람이 바꾸면 하던 작업을 옮기고, 고른 엔진을 기억한다', async () => {
    const {s, seen, userData} = make({fallback: 'wasm'});
    expect((await s.start()).kind).toBe('wasm');
    await s.switchTo('native', {bytes: Buffer.from('작업'), target: '/몰래/고르지 않은.prism', dirty: true});
    expect(seen.reloads).toBe(1);
    expect((await s.start()).kind).toBe('native');
    const work = (await s.takeCarried())!;
    expect(work.path).toBe('');  // 사람이 고른 적 없는 파일에는 잇지 않는다
    expect(readFileSync(work.placed!, 'utf8')).toBe('작업');
    // 열지 못했으면 남은 자리를 알린다
    const left = s.carriedOpened(false)!;
    expect(readFileSync(left, 'utf8')).toBe('작업');
    expect(JSON.parse(readFileSync(path.join(userData, 'engine.json'), 'utf8'))).toEqual({engine: 'native'});
    await s.close();
  });

  it('웹 엔진의 자료는 한 번만, 없는 파일만, 폴더 안에만 옮긴다', () => {
    const {s} = make();
    const dir = mkdtempSync(path.join(base, 'data-'));
    writeFileSync(path.join(dir, 'settings.json'), '있던 것');
    expect(s.needsWebData()).toBe(true);
    const b = Buffer.from('새것');
    expect(s.importWebData([{rel: 'settings.json', bytes: b}, {rel: 'assets/a.pmesh', bytes: b}, {rel: '../밖', bytes: b}], dir)).toBe(1);
    expect(readFileSync(path.join(dir, 'settings.json'), 'utf8')).toBe('있던 것');
    expect(readFileSync(path.join(dir, 'assets/a.pmesh'), 'utf8')).toBe('새것');
    expect(existsSync(path.join(dir, '../밖'))).toBe(false);
    expect(s.needsWebData()).toBe(false);
  });
});

describe('캔버스 입력 → 호스트 입력 사건', () => {
  const canvas = {getBoundingClientRect: () => ({left: 10, top: 20})};
  it('마우스·휠·키를 캔버스 기준 논리 픽셀로', () => {
    expect(inputOf({type: 'pointermove', clientX: 15, clientY: 25} as unknown as Event, canvas)).toEqual({t: 'move', x: 5, y: 5});
    expect(inputOf({type: 'pointerdown', button: 2, clientX: 10, clientY: 20} as unknown as Event, canvas))
      .toEqual({t: 'button', b: 2, down: true, x: 0, y: 0});
    expect(inputOf({type: 'wheel', deltaMode: 1, deltaX: 0, deltaY: 3} as unknown as Event, canvas)).toMatchObject({t: 'wheel', dx: 0, dy: 99, lines: true});
    expect(inputOf({type: 'wheel', deltaMode: 0, deltaX: 0, deltaY: -3, wheelDeltaX: 0, wheelDeltaY: 120, ctrlKey: true, shiftKey: false, metaKey: false, timeStamp: 5} as unknown as Event, canvas))
      .toEqual({t: 'wheel', dx: 0, dy: -3, wx: 0, wy: 120, lines: false, ctrl: true, shift: false, meta: false, time: 5});
    expect(inputOf({type: 'keydown', code: 'KeyW', ctrlKey: false, shiftKey: true, altKey: false, metaKey: false} as unknown as Event, canvas))
      .toEqual({t: 'key', code: 'KeyW', down: true, ctrl: false, shift: true, alt: false, meta: false});
    // 글자 키는 글자도 같이 보낸다 (Ctrl·Cmd와 함께면 단축키라 뺀다)
    expect(inputOf({type: 'keydown', code: 'Digit5', key: '5'} as unknown as Event, canvas)).toMatchObject({s: '5'});
    expect(inputOf({type: 'keydown', code: 'KeyZ', key: 'z', ctrlKey: true} as unknown as Event, canvas)).toMatchObject({s: undefined});
    expect(inputOf({type: 'click'} as unknown as Event, canvas)).toBeNull();
  });
});
