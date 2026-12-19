// 켜진 에디터에 MCP 잇기: AI 클라이언트처럼 mcp/server.mjs를 stdio로 띄워 도구를 부르면, 같은 엔진 명령이
// origin "mcp"로 돌아 에디터 화면(아웃라이너)에 바로 보이고, 에디터의 되돌리기로 돌아간다. 읽기만 켜면 막힌다.
import {test, expect} from '@playwright/test';
import {spawn} from 'node:child_process';
import {mkdtempSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {createInterface} from 'node:readline';
import {call, launch, newUserData, root} from './helpers.js';

test('MCP 도구가 켜진 에디터의 같은 명령·같은 기록을 쓴다', async () => {
  const tokenFile = path.join(mkdtempSync(path.join(tmpdir(), 'prism-mcp-')), 'mcp-token');
  const port = 17000 + Math.floor(Math.random() * 2000);
  process.env.PRISM_MCP_TOKEN_FILE = tokenFile;
  process.env.PRISM_MCP_PORT = String(port);
  const server = spawn(process.execPath, [path.join(root, '..', 'mcp', 'server.mjs'), '--token-file', tokenFile, '--port', String(port)],
    {stdio: ['pipe', 'pipe', 'inherit']});
  const waiting = new Map<number, (m: any) => void>();
  createInterface({input: server.stdout!}).on('line', (line) => {
    const m = JSON.parse(line);
    if (m.id !== undefined) waiting.get(m.id)?.(m);
  });
  let seq = 0;
  const rpc = (method: string, params: unknown = {}) => new Promise<any>((resolve) => {
    const id = ++seq;
    waiting.set(id, resolve);
    server.stdin!.write(JSON.stringify({jsonrpc: '2.0', id, method, params}) + '\n');
  });
  await rpc('initialize', {protocolVersion: '2025-06-18', capabilities: {}, clientInfo: {name: 'test', version: '1'}});
  server.stdin!.write(JSON.stringify({jsonrpc: '2.0', method: 'notifications/initialized'}) + '\n');

  const {app, page} = await launch(newUserData());
  try {
    await expect.poll(() => page.evaluate(() => (globalThis as any).prismEditor.mcpStatus())).toBe('open');
    await expect(page.locator('.pr-titlebar .pr-pill')).toContainText('AI 연결됨');
    const tools = (await rpc('tools/list')).result.tools.map((t: {name: string}) => t.name);
    expect(tools).toContain('scene_create');
    expect(tools).not.toContain('mcp_set');  // 사람만 부르는 명령은 도구가 아니다

    const r = await rpc('tools/call', {name: 'scene_create', arguments: {name: 'AI 상자', shape: 'box'}});
    expect(r.result.isError ?? false).toBe(false);
    await expect(page.locator('.pr-vrow:visible', {hasText: 'AI 상자'})).toBeVisible();
    const hist = await call(page, 'edit.history', {limit: 1}) as {entries: {origin: string}[]};
    expect(hist.entries.at(-1)!.origin).toBe('mcp');

    // 사람이 되돌리면 AI가 한 것이 돌아간다(같은 기록)
    await page.locator('.pr-status').click({position: {x: 5, y: 5}});
    await page.keyboard.press('Control+z');
    await expect(page.locator('.pr-vrow:visible', {hasText: 'AI 상자'})).toHaveCount(0);

    // 읽기만: 바꾸는 도구가 목록에서 빠지고, 불러도 막힌다
    await page.locator('.pr-titlebar button[aria-label^="AI가 읽기만"]').click();
    await expect.poll(async () => (await rpc('tools/list')).result.tools.some((t: {name: string}) => t.name === 'scene_create')).toBe(false);
    const blocked = await rpc('tools/call', {name: 'scene_create', arguments: {name: '막힘', shape: 'box'}});
    expect(blocked.result.isError).toBe(true);
  } finally {
    await app.close();
    server.kill();
  }
});
