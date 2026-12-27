#!/usr/bin/env node
// Prism Engine MCP 서버. 의존성 없이 Node만으로 돈다.
// - stdio: MCP(JSON-RPC 2.0, 줄 단위). Claude Code 같은 에이전트가 이쪽으로 붙는다.
// - 127.0.0.1 WebSocket: 브라우저 에디터(editor/mcp-bridge.ts)가 붙어 엔진 명령을 도구로 내놓는다.
// 도구는 엔진 명령 그대로다(이름의 점을 _로 바꿈). 에디터와 같은 명령, 같은 되돌리기 기록을 쓴다.
//
// 실행: node mcp/server.mjs [--port 7357] [--read-only] [--token 문자열 | --token-file 경로] [--allow-origin http://host:port]
// 토큰은 PRISM_MCP_TOKEN 환경변수로도 줄 수 있다. 없으면 시작할 때 만들어 stderr에 찍는다.
// --token-file: 그 파일의 토큰을 쓴다(없으면 만들고 나만 읽게 둔다). Electron 에디터(editor-app)가 같은 파일
// (기본 ~/.prism/mcp-token)을 읽어 붙는다.
// 브라우저 쪽: 게임 주소에 ?editor=1&mcpToken=<토큰> 을 붙이면 에디터가 바로 연결한다.
import {createServer} from 'node:http';
import {createHash, randomBytes, timingSafeEqual} from 'node:crypto';
import {createInterface} from 'node:readline';
import {mkdirSync, readFileSync, writeFileSync, chmodSync} from 'node:fs';
import {dirname} from 'node:path';

const VERSION = '0.1.0';
const PROTOCOLS = ['2025-06-18', '2025-03-26', '2024-11-05'];
const CALL_TIMEOUT_MS = 30000;
const SLOW_TOOLS = {file_import: 300000};  // 큰 모델은 30초를 넘긴다. 답이 없다고 하면 AI가 또 불러 같은 모델이 둘 생긴다
const MAX_FRAME = 32 * 1024 * 1024;

/** 토큰 파일을 읽고, 없거나 비었으면 새로 만들어 쓴다(나만 읽게 0600). */
function tokenFromFile(path) {
  try {
    const t = readFileSync(path, 'utf8').trim();
    if (t) return t;
  } catch { /* 없으면 만든다 */ }
  const t = randomBytes(18).toString('base64url');
  mkdirSync(dirname(path), {recursive: true});
  writeFileSync(path, t + '\n', {mode: 0o600});
  try {chmodSync(path, 0o600);} catch { /* 윈도 */ }
  return t;
}

function parseArgs(argv) {
  const o = {port: 7357, readOnly: false, token: process.env.PRISM_MCP_TOKEN || '', origins: []};
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--port') o.port = Number(argv[++i]);
    else if (a === '--read-only') o.readOnly = true;
    else if (a === '--token') o.token = argv[++i];
    else if (a === '--allow-origin') o.origins.push(argv[++i]);
    else if (a === '--token-file') o.tokenFile = argv[++i];
  }
  if (!o.token && o.tokenFile) o.token = tokenFromFile(o.tokenFile);
  if (!o.token) o.token = randomBytes(18).toString('base64url');
  return o;
}

const opts = parseArgs(process.argv.slice(2));
const log = (...a) => process.stderr.write(`[prism-mcp] ${a.join(' ')}\n`);

// ---------- WebSocket (RFC 6455, 텍스트 프레임만) ----------

const GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';

function frame(text) {
  const data = Buffer.from(text, 'utf8');
  const n = data.length;
  const head = n < 126 ? Buffer.from([0x81, n]) : n < 65536 ? Buffer.from([0x81, 126, n >> 8, n & 255]) : Buffer.alloc(10);
  if (n >= 65536) {head[0] = 0x81; head[1] = 127; head.writeBigUInt64BE(BigInt(n), 2);}
  return Buffer.concat([head, data]);
}

function control(op, payload = Buffer.alloc(0)) {return Buffer.concat([Buffer.from([0x80 | op, payload.length]), payload]);}

/** 소켓 하나를 감싸 텍스트 메시지를 주고받는다. */
function wrapSocket(socket, onText, onClose) {
  let buf = Buffer.alloc(0), parts = [], closed = false;
  const close = () => {if (!closed) {closed = true; socket.end(); onClose();}};
  socket.on('data', chunk => {
    buf = Buffer.concat([buf, chunk]);
    for (;;) {
      if (buf.length < 2) return;
      const fin = buf[0] & 0x80, op = buf[0] & 0x0f, masked = buf[1] & 0x80;
      let len = buf[1] & 0x7f, off = 2;
      if (len === 126) {if (buf.length < 4) return; len = buf.readUInt16BE(2); off = 4;}
      else if (len === 127) {if (buf.length < 10) return; len = Number(buf.readBigUInt64BE(2)); off = 10;}
      if (len > MAX_FRAME || !masked) {close(); return;}
      if (buf.length < off + 4 + len) return;
      const mask = buf.subarray(off, off + 4), data = Buffer.from(buf.subarray(off + 4, off + 4 + len));
      for (let i = 0; i < data.length; i++) data[i] ^= mask[i & 3];
      buf = buf.subarray(off + 4 + len);
      if (op === 0x8) {socket.write(control(0x8)); close(); return;}
      if (op === 0x9) {socket.write(control(0xa, data.subarray(0, 125))); continue;}
      if (op === 0xa) continue;
      if (op === 0x1 || op === 0x0) {
        parts.push(data);
        if (fin) {const text = Buffer.concat(parts).toString('utf8'); parts = []; onText(text);}
      }
    }
  });
  socket.on('close', close);
  socket.on('error', close);
  return {send: text => !closed && socket.write(frame(text)), close};
}

const sameToken = given => {
  const a = Buffer.from(String(given)), b = Buffer.from(opts.token);
  return a.length === b.length && timingSafeEqual(a, b);
};
const originOk = origin => {
  if (!origin) return true; // 브라우저가 아닌 클라이언트(테스트 등)
  if (opts.origins.includes(origin)) return true;
  if (origin === 'prism://app') return true;  // Electron 에디터(editor-app) 페이지. 웹 사이트는 이 주소를 쓸 수 없다
  try {const u = new URL(origin); return ['localhost', '127.0.0.1', '[::1]'].includes(u.hostname);} catch {return false;}
};

// ---------- 브라우저 연결 상태 ----------

let browser = null;       // {send, close}
let tools = [];           // 브라우저가 알려 준 도구
let nextId = 1;
const pending = new Map(); // id → {resolve, timer}

function setTools(list) {
  tools = Array.isArray(list) ? list : [];
  notify('notifications/tools/list_changed');
}

const http = createServer((req, res) => {res.writeHead(426, {'content-type': 'text/plain; charset=utf-8'}); res.end('WebSocket으로 연결하세요\n');});
http.on('upgrade', (req, socket) => {
  const url = new URL(req.url, 'http://127.0.0.1');
  const key = req.headers['sec-websocket-key'];
  if (!key || !sameToken(url.searchParams.get('token') ?? '') || !originOk(req.headers.origin)) {
    socket.end('HTTP/1.1 403 Forbidden\r\n\r\n');
    log('거부한 연결:', req.headers.origin ?? '(origin 없음)');
    return;
  }
  const accept = createHash('sha1').update(key + GUID).digest('base64');
  socket.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
  browser?.close();
  const me = wrapSocket(socket, text => {
    let m; try {m = JSON.parse(text);} catch {return;}
    if (m.type === 'hello' || m.type === 'tools') {setTools(m.tools); if (m.type === 'hello') log(`에디터 연결됨, 도구 ${tools.length}개`);}
    else if (m.type === 'result') {
      const p = pending.get(m.id);
      if (p) {clearTimeout(p.timer); pending.delete(m.id); p.resolve(m);}
    }
  }, () => {
    if (browser !== me) return;
    browser = null; tools = [];
    for (const [id, p] of pending) {clearTimeout(p.timer); p.resolve({ok: false, error: '에디터 연결이 끊겼다'}); pending.delete(id);}
    notify('notifications/tools/list_changed');
    log('에디터 연결 끊김');
  });
  browser = me;
});

function callBrowser(tool, args) {
  return new Promise(resolve => {
    const id = nextId++, wait = SLOW_TOOLS[tool] ?? CALL_TIMEOUT_MS;
    const timer = setTimeout(() => {pending.delete(id); resolve({ok: false, error: `${wait / 1000}초 안에 답이 없다`});}, wait);
    pending.set(id, {resolve, timer});
    browser.send(JSON.stringify({type: 'call', id, tool, args}));
  });
}

// ---------- MCP (stdio) ----------

let initialized = false;
const write = msg => process.stdout.write(JSON.stringify(msg) + '\n');
function notify(method, params) {if (initialized) write({jsonrpc: '2.0', method, ...(params ? {params} : {})});}

const STATUS_TOOL = {
  name: 'bridge_status', title: '연결 상태',
  description: '브라우저 에디터가 연결됐는지, 읽기 전용 모드인지, 도구가 몇 개인지 본다. 다른 도구가 없으면 게임을 ?editor=1&mcpToken=<토큰>으로 열어야 한다.',
  inputSchema: {type: 'object', properties: {}, additionalProperties: false},
  annotations: {readOnlyHint: true},
};

const visible = () => tools.filter(t => !opts.readOnly || t.readonly);

function toolList() {
  return [STATUS_TOOL, ...visible().map(t => ({
    name: t.name, title: t.title, description: t.description, inputSchema: t.inputSchema,
    annotations: {readOnlyHint: !!t.readonly, destructiveHint: false},
  }))];
}

function toContent(result) {
  if (result && typeof result === 'object' && typeof result.data === 'string' && /^image\//.test(result.mimeType ?? '')) {
    const {data, mimeType, ...rest} = result;
    return [{type: 'image', data, mimeType}, {type: 'text', text: JSON.stringify(rest)}];
  }
  return [{type: 'text', text: result === undefined ? 'ok' : JSON.stringify(result, null, 1)}];
}

async function handle(msg) {
  const {id, method, params} = msg;
  const reply = result => id !== undefined && write({jsonrpc: '2.0', id, result});
  const fail = (code, message) => id !== undefined && write({jsonrpc: '2.0', id, error: {code, message}});
  switch (method) {
    case 'initialize': {
      const asked = params?.protocolVersion;
      return reply({
        protocolVersion: PROTOCOLS.includes(asked) ? asked : PROTOCOLS[0],
        capabilities: {tools: {listChanged: true}},
        serverInfo: {name: 'prism-engine', title: 'Prism Engine', version: VERSION},
        instructions: 'Prism Engine 브라우저 에디터의 명령을 도구로 연다. 상태를 바꾼 도구는 history_undo로 되돌린다. 먼저 bridge_status로 연결을 확인한다.',
      });
    }
    case 'notifications/initialized': initialized = true; return;
    case 'ping': return reply({});
    case 'tools/list': return reply({tools: toolList()});
    case 'tools/call': {
      const name = params?.name, args = params?.arguments ?? {};
      if (name === STATUS_TOOL.name) {
        return reply({content: [{type: 'text', text: JSON.stringify({connected: !!browser, readOnly: opts.readOnly, tools: visible().length, port: opts.port})}]});
      }
      const tool = tools.find(t => t.name === name);
      if (!browser) return reply({isError: true, content: [{type: 'text', text: '브라우저 에디터가 연결되지 않았다. 게임을 ?editor=1&mcpToken=<토큰>으로 연다.'}]});
      if (!tool) return reply({isError: true, content: [{type: 'text', text: `${name}: 없는 도구`}]});
      if (opts.readOnly && !tool.readonly) return reply({isError: true, content: [{type: 'text', text: `${name}: 읽기 전용 모드라 막혔다`}]});
      const r = await callBrowser(name, args);
      return reply(r.ok ? {content: toContent(r.result)} : {isError: true, content: [{type: 'text', text: r.error ?? '실패'}]});
    }
    default:
      if (method?.startsWith('notifications/')) return;
      return fail(-32601, `모르는 메서드: ${method}`);
  }
}

const rl = createInterface({input: process.stdin});
rl.on('line', line => {
  if (!line.trim()) return;
  let msg;
  try {msg = JSON.parse(line);} catch {write({jsonrpc: '2.0', id: null, error: {code: -32700, message: 'JSON이 아니다'}}); return;}
  handle(msg).catch(e => msg.id !== undefined && write({jsonrpc: '2.0', id: msg.id, error: {code: -32603, message: String(e?.message ?? e)}}));
});
rl.on('close', () => {browser?.close(); http.close(); process.exit(0);});

http.listen(opts.port, '127.0.0.1', () => {
  log(`ws://127.0.0.1:${http.address().port} 에서 에디터를 기다린다${opts.readOnly ? ' (읽기 전용)' : ''}`);
  log(`토큰: ${opts.token}`);
  log(`게임 주소에 붙일 것: ?editor=1&mcpToken=${encodeURIComponent(opts.token)}&mcpPort=${http.address().port}`);
});
