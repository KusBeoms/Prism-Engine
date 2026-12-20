// 4단계 네이티브 호스트 다리: main이 이름 있는 관(FIFO)으로 한 줄 JSON을 묻고 막고 답을 읽는다.
// 진짜 prism_editor_host(Vulkan) 대신 같은 말을 하는 가짜 호스트(node 스크립트)로 본다. 윈도에는 FIFO가 없어 건너뛴다.
import {afterAll, describe, expect, it} from 'vitest';
import {chmodSync, mkdtempSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {HostProcess} from '../src/main/host.js';
import {inputOf} from '../src/app/native-engine.js';

const fake = `#!${process.execPath}
const fs = require('node:fs');
const a = process.argv.slice(2);
const arg = (k) => a[a.indexOf(k) + 1];
const fin = fs.openSync(arg('--in'), 'r');
const fout = fs.openSync(arg('--out'), 'w');
let buf = '', seq = 0;
const out = (o) => fs.writeSync(fout, JSON.stringify(o) + '\\n');
for (;;) {
  const b = Buffer.alloc(4096);
  const n = fs.readSync(fin, b, 0, b.length, null);
  if (n <= 0) break;
  buf += b.toString('utf8', 0, n);
  let i;
  while ((i = buf.indexOf('\\n')) >= 0) {
    const m = JSON.parse(buf.slice(0, i));
    buf = buf.slice(i + 1);
    if (m.call) out({id: m.id, reply: m.call === 'bad' ? {ok: false, error: '안 됨'} : {ok: true, result: {echo: m.args, origin: m.origin}}});
    else if (m.list) out({id: m.id, reply: [{name: 'scene.create'}]});
    else if (m.changes) out({id: m.id, reply: null});
    else if (m.frame) {
      const w = m.frame.width, h = m.frame.height, head = Buffer.alloc(16);
      head.write('PRFM', 0, 'latin1'); head.writeUInt32LE(++seq, 4); head.writeUInt32LE(w, 8); head.writeUInt32LE(h, 12);
      const px = Buffer.alloc(w * h * 4, 7);
      fs.writeFileSync(arg('--frames'), Buffer.concat([head, px]));
      out({id: m.id, reply: {ok: true, seq, width: w, height: h, inputs: (m.input || []).length}});
    } else if (m.quit) { out({id: m.id, reply: {ok: true}}); process.exit(0); }
  }
}
`;

describe.skipIf(process.platform === 'win32')('네이티브 호스트 다리 (가짜 호스트)', () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'prism-host-test-'));
  const exe = path.join(dir, 'fake-host.cjs');
  writeFileSync(exe, fake);
  chmodSync(exe, 0o755);
  const host = new HostProcess(exe, [], dir);
  afterAll(() => host.stop());

  it('명령은 막고 답을 받는다 (origin을 넘긴다)', () => {
    expect(host.call('scene.create', {shape: 'box'}, 'mcp')).toEqual({ok: true, result: {echo: {shape: 'box'}, origin: 'mcp'}});
    expect(host.call('bad', {}, 'editor')).toEqual({ok: false, error: '안 됨'});
    expect(host.request({list: true})).toEqual([{name: 'scene.create'}]);
    expect(host.request({changes: true})).toBeNull();
  });

  it('여러 번 묻고 답해도 차례가 맞는다', () => {
    for (let i = 0; i < 50; ++i) expect((host.call('x', {i}, 'editor') as {result: {echo: {i: number}}}).result.echo.i).toBe(i);
  });

  it('그림은 파일로 받는다', () => {
    const f = host.frame(4, 3, 1, 0.016, [{t: 'move', x: 1, y: 2}]);
    if ('error' in f) throw new Error(f.error);
    expect([f.width, f.height, f.seq]).toEqual([4, 3, 1]);
    expect(f.pixels.length).toBe(4 * 3 * 4);
    expect(f.pixels[0]).toBe(7);
  });

  it('파일 자리 밖 경로는 막는다', () => {
    expect(host.resolve(path.join(host.root, 'work/1/a.pscene'))).toBe(path.join(host.root, 'work', '1', 'a.pscene'));
    expect(() => host.resolve(path.join(host.root, '../out'))).toThrow();
    expect(() => host.resolve('/etc/passwd')).toThrow();
  });
});

describe('캔버스 입력 → 호스트 입력 사건', () => {
  const canvas = {getBoundingClientRect: () => ({left: 10, top: 20})};
  it('마우스·휠·키를 캔버스 기준 논리 픽셀로', () => {
    expect(inputOf({type: 'pointermove', clientX: 15, clientY: 25} as unknown as Event, canvas)).toEqual({t: 'move', x: 5, y: 5});
    expect(inputOf({type: 'pointerdown', button: 2, clientX: 10, clientY: 20} as unknown as Event, canvas))
      .toEqual({t: 'button', b: 2, down: true, x: 0, y: 0});
    expect(inputOf({type: 'wheel', deltaMode: 1, deltaX: 0, deltaY: 3} as unknown as Event, canvas)).toEqual({t: 'wheel', dx: 0, dy: 99});
    expect(inputOf({type: 'keydown', code: 'KeyW', ctrlKey: false, shiftKey: true, altKey: false, metaKey: false} as unknown as Event, canvas))
      .toEqual({t: 'key', code: 'KeyW', down: true, ctrl: false, shift: true, alt: false, meta: false});
    expect(inputOf({type: 'click'} as unknown as Event, canvas)).toBeNull();
  });
});
