// 에디터, 벤치, MCP를 실제 브라우저에서 끝까지 돌려 본다.
import {spawn} from 'node:child_process';
import {createInterface} from 'node:readline';
import {expect, test} from '@playwright/test';
import {expectNoErrors, openDemo} from './helpers.mjs';

test('에디터 탭이 모두 열린다', async ({page}) => {
  const errors = await openDemo(page, 'editor=1&shot=street');
  const tabs = page.locator('.prism-ed header button');
  const n = await tabs.count();
  expect(n).toBeGreaterThan(8);
  for (let i = 0; i < n; i++) {
    await tabs.nth(i).click();
    await expect(page.locator('.prism-ed .prism-body')).not.toContainText('패널 오류');
  }
  expectNoErrors(errors);
});

test('벤치가 24장면을 재고 결과를 낸다', async ({page}) => {
  const errors = await openDemo(page, 'orbit=0');
  await page.evaluate(() => globalThis.prism.engine.commands.execute('bench.run', {warmup: 2, frames: 10}));
  await page.waitForFunction(() => !globalThis.prism.engine.commands.execute('bench.status').result.running, null, {timeout: 90_000});
  const r = await page.evaluate(() => globalThis.prism.engine.commands.execute('bench.result').result);
  expect(r.shots).toHaveLength(24);
  for (const s of r.shots) expect(s.frameMs.p50).toBeGreaterThan(0);
  console.log('벤치(SwiftShader라 실제 성능 아님):', r.shots.slice(0, 3).map(s => `${s.shot}/${s.time} p95 ${s.frameMs.p95.toFixed(1)}ms 그리기 ${s.calls}`).join(', '));
  expectNoErrors(errors);
});

test('MCP 에이전트가 브라우저 에디터를 통해 화면을 캡처하고 물체를 만들고 되돌린다', async ({page}) => {
  const token = 'browser-test-token', port = 7399;
  const server = spawn(process.execPath, ['mcp/server.mjs', '--port', String(port), '--token', token], {stdio: ['pipe', 'pipe', 'pipe']});
  try {
    const waiting = new Map(), notes = [];
    createInterface({input: server.stdout}).on('line', l => {
      const m = JSON.parse(l);
      if (waiting.has(m.id)) {waiting.get(m.id)(m); waiting.delete(m.id);} else notes.push(m);
    });
    let id = 0;
    const rpc = (method, params) => new Promise(res => {const n = ++id; waiting.set(n, res); server.stdin.write(JSON.stringify({jsonrpc: '2.0', id: n, method, params}) + '\n');});
    await new Promise(res => server.stderr.on('data', d => /기다린다/.test(String(d)) && res()));
    await rpc('initialize', {protocolVersion: '2025-06-18', capabilities: {}, clientInfo: {name: 'browser-test', version: '0'}});
    server.stdin.write(JSON.stringify({jsonrpc: '2.0', method: 'notifications/initialized'}) + '\n');

    const errors = await openDemo(page, `editor=1&mcpToken=${token}&mcpPort=${port}&shot=street&time=day`);
    await expect.poll(() => notes.some(n => n.method === 'notifications/tools/list_changed'), {timeout: 20_000}).toBe(true);

    const shot = await rpc('tools/call', {name: 'render_screenshot', arguments: {maxWidth: 480}});
    const img = shot.result.content.find(c => c.type === 'image');
    expect(img.mimeType).toBe('image/png');
    expect(Buffer.from(img.data, 'base64').subarray(1, 4).toString()).toBe('PNG');

    const made = await rpc('tools/call', {name: 'object_create', arguments: {shape: 'box', position: [0, 1, 60], scale: [4, 4, 4], name: 'mcp-probe'}});
    const madeId = JSON.parse(made.result.content[0].text).id;
    expect(await page.evaluate(i => !!globalThis.prism.scene.getObjectById(i), madeId)).toBe(true);
    await rpc('tools/call', {name: 'history_undo', arguments: {}});
    expect(await page.evaluate(i => !!globalThis.prism.scene.getObjectById(i), madeId)).toBe(false);
    expectNoErrors(errors);
  } finally {
    server.kill();
  }
});
