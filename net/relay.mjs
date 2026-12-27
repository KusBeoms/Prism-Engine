#!/usr/bin/env node
// Prism 게임의 중계 서버: 방 번호로 사람을 모으고 글을 옮겨 준다. 게임은 방장의 컴퓨터가 돌리고, 이 서버는 내용을 보지 않는다.
// 이 파일 하나와 Node 18 이상이면 된다.
//
//   node net/relay.mjs                                  이 컴퓨터에서만 (ws://localhost:7777)
//   node net/relay.mjs --host 0.0.0.0                   집 안의 다른 컴퓨터도 (ws://192.168.x.x:7777)
//   node net/relay.mjs --host 0.0.0.0 --port 443 --cert 인증서.pem --key 열쇠.pem     인터넷에 (wss://이름)
//   --proxy     앞에 Caddy·nginx 같은 것을 두었을 때: X-Forwarded-For의 마지막 주소로 사람을 센다
//
// 약속 (engine/plugins/net/net.cpp와 같이 고친다). 글 하나가 웹소켓 메시지 하나다:
//   받음 {"host":8} | {"join":"K7QM2P"} 가 첫 글.  그 뒤로 "3 글"(3번에게), "* 글"(모두에게)
//   보냄 {"room":"K7QM2P","you":0,"peers":[]} | {"no":"까닭"} | {"in":3} | {"out":3} | "0 글"(0번이 보냄)
import {createHash, randomInt} from 'node:crypto';
import {readFileSync} from 'node:fs';
import {createServer} from 'node:http';
import {createServer as createTlsServer} from 'node:https';
import {pathToFileURL} from 'node:url';

const GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';
const LETTERS = '23456789ABCDEFGHJKMNPQRSTUVWXYZ';  // 헷갈리는 0 O 1 I L은 뺀다

export const LIMITS = {
  rooms: 1000,
  perAddress: 32,          // 한 주소의 연결 수
  perMinute: 120,          // 한 주소가 1분에 새로 여는 연결 (방 번호를 마구 찍어 보지 못하게)
  hello: 10_000,           // 첫 글까지 (ms)
  ping: 15_000,
  message: {host: 256 * 1024 + 64, guest: 64 * 1024},
  messages: {host: 3000, guest: 200},          // 1초에
  bytes: {host: 4 << 20, guest: 256 << 10},    // 1초에
  backlog: 4 << 20,        // 받지 못하고 밀린 양
};

/** 중계 서버를 연다. listen이 끝난 http 서버를 준다 */
export function startRelay({port = 7777, host = '127.0.0.1', cert, key, proxy = false, limits = LIMITS, log = () => {}} = {}) {
  const rooms = new Map();      // 번호 → {people: Map(사람 번호 → 연결), next, max}
  const addresses = new Map();  // 주소 → {open, fresh, since}
  const answer = (req, res) => {res.writeHead(200, {'content-type': 'text/plain; charset=utf-8'}); res.end(`Prism relay: ${rooms.size} rooms\n`);};
  const server = cert ? createTlsServer({cert, key}, answer) : createServer(answer);

  const newCode = () => {
    for (;;) {
      let code = '';
      for (let i = 0; i < 6; ++i) code += LETTERS[randomInt(LETTERS.length)];
      if (!rooms.has(code)) return code;
    }
  };

  function leave(c) {
    if (!c.room) return;
    const {code, room, id} = c;
    c.room = null;
    room.people.delete(id);
    for (const p of room.people.values()) p.send(`{"out":${id}}`);
    if (id === 0) {  // 방장이 없으면 방도 없다
      rooms.delete(code);
      for (const p of [...room.people.values()]) p.end();
    }
  }
  function enter(c, code, room) {
    const id = room.next++, peers = [...room.people.keys()];
    Object.assign(c, {room, code, id, role: id === 0 ? 'host' : 'guest'});
    c.send(JSON.stringify({room: code, you: id, peers}));
    for (const p of room.people.values()) p.send(`{"in":${id}}`);
    room.people.set(id, c);
  }
  function onText(c, text) {
    if (!c.room) {
      let m;
      try {m = JSON.parse(text);} catch {m = null;}
      if (Number.isInteger(m?.host) && m.host >= 2 && m.host <= 64) {
        if (rooms.size >= limits.rooms) return c.refuse('서버에 빈 방이 없음');
        const code = newCode(), room = {people: new Map(), next: 0, max: m.host};
        rooms.set(code, room);
        clearTimeout(c.timer);
        return enter(c, code, room);
      }
      if (typeof m?.join === 'string') {
        const code = m.join.toUpperCase(), room = rooms.get(code);
        if (!room) return c.refuse('없는 방: ' + code.slice(0, 16));
        if (room.people.size >= room.max) return c.refuse('방이 가득 참');
        clearTimeout(c.timer);
        return enter(c, code, room);
      }
      return c.refuse('알 수 없는 첫 글');
    }
    const gap = text.indexOf(' ');
    if (gap < 1) return;
    const to = text.slice(0, gap), out = c.id + text.slice(gap);
    if (to === '*') {
      if (c.id !== 0) return;
      const data = frame(out);  // 한 번만 만든다
      for (const p of c.room.people.values()) if (p !== c) p.raw(data);
    } else if (c.id === 0 || to === '0') {  // 손님끼리는 바로 보내지 못한다
      const p = c.room.people.get(Number(to));
      if (p && p !== c) p.send(out);
    }
  }

  server.rooms = rooms;  // 검사가 방 번호를 본다
  server.on('upgrade', (req, socket) => {
    const key = req.headers['sec-websocket-key'];
    const address = proxy && req.headers['x-forwarded-for'] ? String(req.headers['x-forwarded-for']).split(',').pop().trim() : req.socket.remoteAddress ?? '';
    const now = Date.now(), a = addresses.get(address) ?? {open: 0, fresh: 0, since: now};
    if (now - a.since > 60_000) Object.assign(a, {fresh: 0, since: now});
    addresses.set(address, a);
    socket.on('error', () => socket.destroy());
    if (!key) return void socket.end('HTTP/1.1 400 Bad Request\r\n\r\n');
    if (a.open >= limits.perAddress || ++a.fresh > limits.perMinute) return void socket.end('HTTP/1.1 429 Too Many Requests\r\n\r\n');
    ++a.open;
    socket.setNoDelay(true);
    socket.write('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ' +
      createHash('sha1').update(key + GUID).digest('base64') + '\r\n\r\n');

    let done = false, alive = true;
    const c = {
      room: null, role: 'guest', id: -1,
      raw(data) {
        if (done) return;
        if (socket.writableLength > limits.backlog) return void finish();  // 너무 느린 연결은 끊는다: 다른 사람까지 막지 않게
        socket.write(data);
      },
      send(text) {c.raw(frame(text));},
      refuse(why) {c.send(JSON.stringify({no: why})); c.end();},
      end() {if (!done) {socket.write(Buffer.from([0x88, 0])); finish(true);}},
    };
    const finish = (gently = false) => {
      if (done) return;
      done = true;
      clearTimeout(c.timer);
      clearInterval(beat);
      if (--a.open <= 0 && Date.now() - a.since > 60_000) addresses.delete(address);
      if (gently) {socket.end(); setTimeout(() => socket.destroy(), 2000).unref();} else socket.destroy();
      leave(c);
    };
    c.timer = setTimeout(() => c.refuse('첫 글이 오지 않음'), limits.hello);
    const beat = setInterval(() => {
      if (!alive) return finish();
      alive = false;
      socket.write(Buffer.from([0x89, 0]));
    }, limits.ping);

    let count = 0, bytes = 0, second = 0;
    const read = reader(() => limits.message[c.role], (op, data) => {
      if (done) return;
      alive = true;
      const s = Math.floor(Date.now() / 1000);
      if (s !== second) {second = s; count = bytes = 0;}
      bytes += data.length;
      if (++count > limits.messages[c.role] || bytes > limits.bytes[c.role]) return c.refuse('너무 많이 보냄');
      if (op === 8) return c.end();
      if (op === 9) return c.raw(Buffer.concat([Buffer.from([0x8a, data.length]), data]));
      if (op === 1) onText(c, data.toString('utf8'));
    });
    socket.on('data', (chunk) => {if (!done && !read(chunk)) c.end();});
    socket.on('close', () => finish());
    socket.on('end', () => finish());
  });
  // 오래된 주소 기록을 치운다
  const sweep = setInterval(() => {
    const now = Date.now();
    for (const [k, a] of addresses) if (a.open <= 0 && now - a.since > 60_000) addresses.delete(k);
  }, 60_000);
  sweep.unref();
  server.on('close', () => clearInterval(sweep));
  return new Promise((ok, fail) => {
    server.once('error', fail);
    server.listen(port, host, () => {log(`${cert ? 'wss' : 'ws'}://${host.includes(':') ? `[${host}]` : host}:${server.address().port}`); ok(server);});
  });
}

function frame(text) {
  const data = Buffer.from(text, 'utf8'), n = data.length;
  const head = Buffer.alloc(n < 126 ? 2 : n < 65536 ? 4 : 10);
  head[0] = 0x81;
  if (n < 126) head[1] = n;
  else if (n < 65536) {head[1] = 126; head.writeUInt16BE(n, 2);}
  else {head[1] = 127; head.writeBigUInt64BE(BigInt(n), 2);}
  return Buffer.concat([head, data]);
}

/** 바이트를 받아 메시지마다 onMessage(종류, 내용). 규칙에 어긋나면 거짓 */
function reader(max, onMessage) {
  let buf = Buffer.alloc(0), parts = [], size = 0, kind = 0;
  return (chunk) => {
    buf = buf.length ? Buffer.concat([buf, chunk]) : chunk;
    for (;;) {
      if (buf.length < 2) return true;
      const fin = (buf[0] & 0x80) !== 0, op = buf[0] & 15;
      let len = buf[1] & 0x7f, off = 2;
      if ((buf[0] & 0x70) || !(buf[1] & 0x80)) return false;  // 확장은 쓰지 않는다. 손님 쪽 글은 반드시 가려져 있다
      if (len === 126) {if (buf.length < 4) return true; len = buf.readUInt16BE(2); off = 4;}
      else if (len === 127) {if (buf.length < 10) return true; const n = buf.readBigUInt64BE(2); if (n > 0xffffffffn) return false; len = Number(n); off = 10;}
      if (size + len > max()) return false;
      if (buf.length < off + 4 + len) return true;
      const mask = buf.subarray(off, off + 4), data = Buffer.from(buf.subarray(off + 4, off + 4 + len));
      for (let i = 0; i < len; ++i) data[i] ^= mask[i & 3];
      buf = buf.subarray(off + 4 + len);
      if (op >= 8) {
        if (!fin || len > 125) return false;
        onMessage(op, data);
        continue;
      }
      if (op === 0 ? !parts.length : parts.length) return false;
      if (op) kind = op;
      parts.push(data);
      size += len;
      if (!fin) continue;
      const whole = parts.length === 1 ? parts[0] : Buffer.concat(parts);
      parts = [];
      size = 0;
      onMessage(kind, whole);
    }
  };
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const opts = {log: (t) => console.log(`중계 서버: ${t}  (끄기: Ctrl+C)`)};
  const args = process.argv.slice(2);
  for (let i = 0; i < args.length; ++i) {
    const a = args[i];
    if (a === '--port') opts.port = Number(args[++i]);
    else if (a === '--host') opts.host = args[++i];
    else if (a === '--cert' || a === '--key') opts[a.slice(2)] = readFileSync(args[++i]);
    else if (a === '--proxy') opts.proxy = true;
    else {console.error(`모르는 값: ${a}\n쓰는 법은 이 파일 맨 위에 있다.`); process.exit(1);}
  }
  startRelay(opts).catch((e) => {console.error('열지 못함: ' + e.message); process.exit(1);});
}
