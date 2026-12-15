// MCP 서버를 실제로 띄우고, 에이전트(stdio)와 브라우저 에디터(WebSocket, connectMcpBridge)를 둘 다 붙여 본다.
import {spawn} from 'node:child_process';
import {createInterface} from 'node:readline';
import {afterEach, describe, expect, it} from 'vitest';
import {createEngine} from '../../kernel/index.ts';
import {builtinPlugins} from '../../plugins/index.ts';
import {connectMcpBridge} from '../../editor/mcp-bridge.ts';

const procs = [];
afterEach(() => {for (const p of procs.splice(0)) p.kill();});

function start(args = []) {
  const p = spawn(process.execPath, ['mcp/server.mjs', '--port', '0', '--token', 'test-token', ...args], {stdio: ['pipe', 'pipe', 'pipe']});
  procs.push(p);
  const waiting = new Map();
  const notes = [];
  createInterface({input: p.stdout}).on('line', l => {
    const m = JSON.parse(l);
    if (m.id !== undefined && waiting.has(m.id)) {waiting.get(m.id)(m); waiting.delete(m.id);}
    else notes.push(m);
  });
  let id = 0;
  const rpc = (method, params) => new Promise(res => {const n = ++id; waiting.set(n, res); p.stdin.write(JSON.stringify({jsonrpc: '2.0', id: n, method, params}) + '\n');});
  const port = new Promise(res => {
    let err = '';
    p.stderr.on('data', d => {err += d; const m = /127\.0\.0\.1:(\d+)/.exec(err); if (m) res(Number(m[1]));});
  });
  return {p, rpc, port, notes, send: m => p.stdin.write(JSON.stringify(m) + '\n')};
}

const until = async (f, ms = 3000) => {const t = Date.now(); while (!f()) {if (Date.now() - t > ms) throw new Error('시간 초과'); await new Promise(r => setTimeout(r, 20));}};

describe('MCP 서버', () => {
  it('initialize와 bridge_status', async () => {
    const s = start();
    const init = await s.rpc('initialize', {protocolVersion: '2025-06-18', capabilities: {}, clientInfo: {name: 't', version: '0'}});
    expect(init.result.protocolVersion).toBe('2025-06-18');
    expect(init.result.capabilities.tools.listChanged).toBe(true);
    s.send({jsonrpc: '2.0', method: 'notifications/initialized'});
    const list = await s.rpc('tools/list', {});
    expect(list.result.tools.map(t => t.name)).toEqual(['bridge_status']);
    const st = await s.rpc('tools/call', {name: 'bridge_status', arguments: {}});
    expect(JSON.parse(st.result.content[0].text).connected).toBe(false);
    const call = await s.rpc('tools/call', {name: 'engine_info', arguments: {}});
    expect(call.result.isError).toBe(true);
    expect((await s.rpc('nope', {})).error.code).toBe(-32601);
  });

  it('토큰이 틀리면 연결을 거부한다', async () => {
    const s = start();
    const port = await s.port;
    const ws = new WebSocket(`ws://127.0.0.1:${port}/?token=wrong`);
    const r = await new Promise(res => {ws.onopen = () => res('open'); ws.onerror = () => res('error');});
    expect(r).toBe('error');
  });

  it('에디터가 붙으면 명령이 도구가 되고, 호출과 되돌리기가 된다', async () => {
    const s = start();
    await s.rpc('initialize', {protocolVersion: '2025-06-18', capabilities: {}, clientInfo: {name: 't', version: '0'}});
    s.send({jsonrpc: '2.0', method: 'notifications/initialized'});
    const engine = createEngine({plugins: builtinPlugins, host: {}, log() {}});
    const bridge = connectMcpBridge(engine.commands, {url: `ws://127.0.0.1:${await s.port}`, token: 'test-token'});
    await until(() => s.notes.some(n => n.method === 'notifications/tools/list_changed'));
    const names = (await s.rpc('tools/list', {})).result.tools.map(t => t.name);
    expect(names).toContain('gfx_setEffects');
    expect(names).toContain('history_undo');
    expect(names).toContain('scene_list');

    const set = await s.rpc('tools/call', {name: 'gfx_setEffects', arguments: {bloom: false}});
    expect(set.result.isError).toBeUndefined();
    expect(JSON.parse(set.result.content[0].text).bloom).toBe(false);
    expect(engine.commands.history().undo.at(-1).source).toBe('mcp');
    await s.rpc('tools/call', {name: 'history_undo', arguments: {}});
    expect(engine.commands.history().undo).toHaveLength(0);

    const bad = await s.rpc('tools/call', {name: 'gfx_setEffects', arguments: {bloom: 'yes'}});
    expect(bad.result.isError).toBe(true);
    bridge.close();
    engine.dispose();
  });

  it('읽기 전용 모드는 바꾸는 도구를 숨기고 막는다', async () => {
    const s = start(['--read-only']);
    await s.rpc('initialize', {protocolVersion: '2024-11-05', capabilities: {}, clientInfo: {name: 't', version: '0'}});
    s.send({jsonrpc: '2.0', method: 'notifications/initialized'});
    const engine = createEngine({plugins: builtinPlugins, host: {}, log() {}});
    const bridge = connectMcpBridge(engine.commands, {url: `ws://127.0.0.1:${await s.port}`, token: 'test-token'});
    await until(() => s.notes.some(n => n.method === 'notifications/tools/list_changed'));
    const names = (await s.rpc('tools/list', {})).result.tools.map(t => t.name);
    expect(names).toContain('gfx_getEffects');
    expect(names).not.toContain('gfx_setEffects');
    expect(names).not.toContain('history_undo');
    const r = await s.rpc('tools/call', {name: 'gfx_setEffects', arguments: {bloom: false}});
    expect(r.result.isError).toBe(true);
    bridge.close();
    engine.dispose();
  });
});
