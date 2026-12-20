// 사람과 AI 사이 빈 곳을 메운 것이 실제 창에서 되는지: AI 저장이 디스크 파일에 남고, 경로 있는 file 도구는 막히고,
// 사람 확인 모드에서 MCP 창의 승인 단추로 AI 요청이 적용되고, 아웃라이너 오른쪽 클릭 메뉴가 3D 뷰와 같은 명령을 부른다.
import {test, expect} from '@playwright/test';
import {spawn} from 'node:child_process';
import {existsSync, mkdtempSync, readFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {createInterface} from 'node:readline';
import {call, launch, newUserData, root, shot, stubDialogs, treeNames} from './helpers.js';

// 브라우저 판은 저장이 내려받기라 파일이 조금 늦게 생긴다: 없으면 빈 글로 보고 기다린다
const fileText = (p: string) => (existsSync(p) ? readFileSync(p, 'utf8') : '');

test('AI 저장은 디스크 파일에 남고, 승인 단추와 오른쪽 클릭 메뉴가 같은 명령을 부른다', async () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'prism-gaps-'));
  const tokenFile = path.join(dir, 'mcp-token');
  const port = 19500 + Math.floor(Math.random() * 400);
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
  const tool = (name: string, args: unknown = {}) => rpc('tools/call', {name, arguments: args}).then((m) => m.result);
  await rpc('initialize', {protocolVersion: '2025-06-18', capabilities: {}, clientInfo: {name: 'test', version: '1'}});

  const {app, page} = await launch(newUserData());
  try {
    await expect.poll(() => page.evaluate(() => (globalThis as any).prismEditor.mcpStatus())).toBe('open');
    const scenePath = path.join(dir, 'city.pscene');

    // 사람이 다른 이름으로 저장 → AI가 고치고 file_save → 디스크 파일에 AI가 만든 노드가 있다
    await stubDialogs(app, null, scenePath);
    await page.evaluate(() => (globalThis as any).prismEditor.run('file.saveAs'));
    await expect.poll(() => fileText(scenePath).length).toBeGreaterThan(0);
    expect((await tool('scene_create', {name: 'AI가 저장한 상자', shape: 'box'})).isError ?? false).toBe(false);
    const saved = await tool('file_save');
    expect(saved.isError ?? false).toBe(false);
    await expect.poll(() => fileText(scenePath)).toContain('AI가 저장한 상자');
    // 디스크 경로를 주는 file 도구는 까닭과 함께 막힌다
    const blocked = await tool('file_open', {path: scenePath});
    expect(blocked.isError).toBe(true);
    expect(JSON.stringify(blocked.content)).toContain('파일 메뉴');

    // 사람 확인 모드: AI 요청이 기다리고, MCP 창의 승인 단추로 적용된다
    await call(page, 'mcp.set', {approval: true});
    const pending = await tool('scene_create', {name: '승인 기다리는 상자', shape: 'box'});
    expect(JSON.stringify(pending.content)).toContain('pending');
    expect(await treeNames(page)).not.toContain('승인 기다리는 상자');
    await page.evaluate(() => (globalThis as any).prismEditor.dock.api.addPanel(
      {id: 'f-mcp', component: 'f-mcp', title: 'MCP', floating: {width: 520, height: 460}}));
    const row = page.locator('.pr-mcp-pending [data-pending]');
    await expect(row).toHaveCount(1);
    await shot(page, 'editor-gaps-mcp-approve.png');
    await row.getByRole('button', {name: '승인'}).click();
    await expect.poll(() => treeNames(page)).toContain('승인 기다리는 상자');
    await call(page, 'mcp.set', {approval: false});

    // 아웃라이너 오른쪽 클릭: 3D 뷰와 같은 context.commands, 복제를 누르면 노드가 하나 는다
    const before = (await treeNames(page)).length;
    await page.locator('.pr-vrow:visible', {hasText: 'AI가 저장한 상자'}).click({button: 'right'});
    const menu = page.locator('.pr-context-menu');
    await expect(menu).toBeVisible();
    await shot(page, 'editor-gaps-context-menu.png');
    await menu.locator('[data-command="scene.duplicate"]').click();
    await expect.poll(async () => (await treeNames(page)).length).toBe(before + 1);
  } finally {
    await app.close();
    server.kill();
  }
});
