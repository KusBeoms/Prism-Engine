// 중계 서버(net/relay.mjs): 방, 글 옮기기, 막는 것
import {connect} from 'node:net';
import {afterEach, describe, expect, it} from 'vitest';
import {LIMITS, startRelay} from '../net/relay.mjs';

const servers = [];
afterEach(() => {for (const s of servers.splice(0)) {s.closeAllConnections(); s.close();}});
async function relay(limits = {}) {
  const s = await startRelay({port: 0, limits: {...LIMITS, ...limits}});
  servers.push(s);
  return s.address().port;
}
/** 받은 글을 차례로 꺼내는 손님 */
function join(port, hello) {
  const ws = new WebSocket(`ws://127.0.0.1:${port}`), got = [], waits = [];
  const put = (v) => {const w = waits.shift(); if (w) w(v); else got.push(v);};
  ws.onopen = () => hello && ws.send(JSON.stringify(hello));
  ws.onmessage = (e) => put(e.data);
  ws.onclose = () => put('닫힘');
  ws.onerror = () => {};
  return {ws, send: (t) => ws.send(t), next: () => (got.length ? Promise.resolve(got.shift()) : new Promise((ok) => waits.push(ok)))};
}
async function room(port, players = 8) {
  const a = join(port, {host: players}), r = JSON.parse(await a.next());
  return {a, code: r.room, r};
}

describe('중계 서버', () => {
  it('방을 만들고, 들어가고, 글을 옮기고, 나간다', async () => {
    const port = await relay(), {a, code, r} = await room(port);
    expect(r).toEqual({room: code, you: 0, peers: []});
    expect(code).toMatch(/^[2-9A-HJKMNP-Z]{6}$/);
    const b = join(port, {join: code.toLowerCase()});
    expect(JSON.parse(await b.next())).toEqual({room: code, you: 1, peers: [0]});
    expect(await a.next()).toBe('{"in":1}');
    const c = join(port, {join: code});
    expect(JSON.parse(await c.next()).peers).toEqual([0, 1]);
    expect([await a.next(), await b.next()]).toEqual(['{"in":2}', '{"in":2}']);
    a.send('* 모두 안녕');
    expect([await b.next(), await c.next()]).toEqual(['0 모두 안녕', '0 모두 안녕']);
    a.send('2 너만');
    expect(await c.next()).toBe('0 너만');
    c.send('1 손님끼리는 못 보냄');
    c.send('* 손님은 모두에게 못 보냄');
    c.send(`0 ${'가'.repeat(20000)}`);  // 6만 바이트, 길이 칸 셋째 꼴
    expect(await a.next()).toBe(`2 ${'가'.repeat(20000)}`);
    a.send(`* ${'x'.repeat(200000)}`);
    expect((await b.next()).length).toBe(200002);
    await c.next();
    b.ws.close();
    expect([await a.next(), await c.next()]).toEqual(['{"out":1}', '{"out":1}']);
    a.ws.close();
    expect([await c.next(), await c.next()]).toEqual(['{"out":0}', '닫힘']);
    expect(await join(port, {join: code}).next()).toContain('없는 방');
  });

  it('빈 자리, 방 수, 첫 글을 지킨다', async () => {
    const port = await relay({rooms: 1, hello: 100}), {code} = await room(port, 2);
    await join(port, {join: code}).next();
    expect(await join(port, {join: code}).next()).toContain('가득');
    expect(await join(port, {host: 4}).next()).toContain('빈 방이 없음');
    expect(await join(port, {host: 4000}).next()).toContain('알 수 없는');
    expect(await join(port, null).next()).toContain('첫 글이 오지 않음');
  });

  it('너무 많이 보내거나 여는 쪽을 끊는다', async () => {
    const port = await relay({perAddress: 3}), {a, code} = await room(port);
    const b = join(port, {join: code});
    await b.next();
    await a.next();
    const c = join(port, {join: code});
    await c.next();
    expect(await join(port, {join: code}).next()).toBe('닫힘');  // 한 주소에 셋까지
    await a.next();
    for (let i = 0; i < 500; ++i) b.send('0 x');
    let last = '', count = 0;
    while ((last = await a.next()).startsWith('1 ')) ++count;
    expect(count).toBeLessThanOrEqual(LIMITS.messages.guest * 2);
    expect(last).toBe('{"out":1}');
    c.send('0 ' + 'x'.repeat(100000));
    expect(await a.next()).toBe('{"out":2}');
    a.send('* 그대로 산다');
  });

  it('규칙에 어긋난 바이트에도 죽지 않는다', async () => {
    const port = await relay();
    const raw = (bytes) => new Promise((ok) => {
      const s = connect(port, '127.0.0.1', () => s.write('GET / HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: x\r\n\r\n'));
      s.once('data', () => s.write(Buffer.from(bytes)));
      s.on('close', ok);
      s.on('error', () => {});
      s.resume();
    });
    await raw([0x81, 5, 1, 2, 3, 4, 5]);                              // 가리지 않음
    await raw([0x81, 0xff, 255, 255, 255, 255, 255, 255, 255, 255]);  // 말도 안 되는 길이
    await raw([0xc1, 0x80, 0, 0, 0, 0]);                              // 모르는 확장
    await raw([0x80, 0x80, 0, 0, 0, 0]);                              // 이을 것이 없음
    await raw([0x09, 0x80, 0, 0, 0, 0]);                              // 잘린 핑
    expect((await room(port)).code).toHaveLength(6);
  });
});
