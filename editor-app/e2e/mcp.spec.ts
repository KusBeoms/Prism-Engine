// 켜진 에디터에 MCP 잇기: AI 클라이언트처럼 mcp/server.mjs를 stdio로 띄워 도구를 부르면, 같은 엔진 명령이
// origin "mcp"로 돌아 에디터 화면(아웃라이너)에 바로 보이고, 에디터의 되돌리기로 돌아간다. 읽기만 켜면 막힌다.
import {test, expect, type Page} from '@playwright/test';
import {spawn} from 'node:child_process';
import {mkdirSync, mkdtempSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {createInterface} from 'node:readline';
import {call, drawSmall, isBrowser, launch, newUserData, root, tempDir, treeNames} from './helpers.js';

/** AI 클라이언트처럼 mcp/server.mjs를 띄운다. 이 뒤에 띄운 에디터가 붙는다 */
async function startServer() {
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
  return {server, rpc};
}
const connected = (page: Page) => expect.poll(() => page.evaluate(() => (globalThis as any).prismEditor.mcpStatus())).toBe('open');

test('MCP 도구가 켜진 에디터의 같은 명령·같은 기록을 쓴다', async () => {
  const {server, rpc} = await startServer();
  const {app, page} = await launch(newUserData());
  try {
    await connected(page);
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

test('AI가 디스크 경로로 모델을 그림까지 가져온다', async () => {
  const dir = path.join(tempDir('prism-import-'), '모델');
  mkdirSync(path.join(dir, 'tex'), {recursive: true});
  writeFileSync(path.join(dir, 'tex', '벽.png'), Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGM4IScHAAK2AQU0pnWqAAAAAElFTkSuQmCC', 'base64'));
  writeFileSync(path.join(dir, 'panel.mtl'), 'newmtl wall\nmap_Kd tex/벽.png\nnewmtl lost\nmap_Kd tex/none.png\n');
  writeFileSync(path.join(dir, 'panel.obj'), 'mtllib panel.mtl\no AI_panel\nv 0 0 0\nv 1 0 0\nv 1 1 0\nvt 0 0\nvt 1 0\nvt 1 1\nusemtl wall\nf 1/1 2/2 3/3\nusemtl lost\nf 1/1 3/3 2/2\n');
  writeFileSync(path.join(dir, 'note.txt'), 'x');
  const {server, rpc} = await startServer();
  const {app, page} = await launch(newUserData());
  const tool = async (file: string) => {
    const {result} = await rpc('tools/call', {name: 'file_import', arguments: {path: path.join(dir, file)}});
    return {failed: !!result.isError, text: result.content[0].text as string};
  };
  try {
    await connected(page);
    await drawSmall(page);
    if (isBrowser) {  // 브라우저는 디스크를 못 읽는다
      expect(await tool('panel.obj')).toEqual({failed: true, text: expect.stringContaining('브라우저 판')});
      return;
    }
    const r = await tool('panel.obj');
    expect(r).toMatchObject({failed: false});
    const {report, materials} = JSON.parse(r.text) as {report: {triangles: number; missing_textures: string[]}; materials: string[]};
    expect(report).toMatchObject({triangles: 2, missing_textures: ['tex/none.png']});  // 없는 그림만 이름을 알린다
    // 그림은 엔진이 읽는 자리에 있다
    const map = JSON.stringify(await call(page, 'material.get', {id: materials[0]})).match(/"base_map":"([^"]+)"/)![1]!;
    expect(map).toContain('벽.png');
    expect(await page.evaluate((p) => (globalThis as any).prismEditor.engine.fs.exists(p), map)).toBe(true);
    expect(await treeNames(page)).toContain('AI_panel');
    // 사람이 되돌리면 AI가 가져온 것이 돌아간다
    await page.locator('.pr-status').click({position: {x: 5, y: 5}});
    await page.keyboard.press('Control+z');
    await expect.poll(() => treeNames(page)).not.toContain('AI_panel');

    expect(await tool('none.glb')).toEqual({failed: true, text: expect.stringContaining('파일이 없음')});
    expect(await tool('note.txt')).toEqual({failed: true, text: expect.stringContaining('가져올 수 없는 형식')});
    // 사람 확인: 승인해야 들어온다
    await call(page, 'mcp.set', {approval: true});
    expect((await tool('panel.obj')).text).toContain('pending');
    expect(await treeNames(page)).not.toContain('AI_panel');
    const {pending} = await call(page, 'mcp.pending') as {pending: {id: number}[]};
    await call(page, 'mcp.approve', {id: pending[0]!.id});
    expect(await treeNames(page)).toContain('AI_panel');
    // 읽기만: 막힌다
    await call(page, 'mcp.set', {approval: false, readonly: true});
    expect((await tool('panel.obj')).failed).toBe(true);
  } finally {
    await app.close();
    server.kill();
  }
});
