// 메시 소켓 창: 애니메이션 작업 공간의 '메시 소켓' 창에서 고른 노드에 소켓을 두고,
// MCP(origin "mcp")로 다른 노드를 그 소켓에 붙이면 자식이 되고 socket.list 상태에 붙은 노드가 보인다. 되돌리기는 둘이 같이 쓴다.
import {test, expect} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

test('메시 소켓 창과 MCP 붙이기', async () => {
  const {app, page} = await launch(newUserData());
  const box = await call(page, 'scene.create', {name: '받침', shape: 'box', position: [0, 0, 0]});
  const ball = await call(page, 'scene.create', {name: '공', shape: 'sphere', position: [4, 0, 0]});
  await call(page, 'selection.set', {ids: [box.id]});
  await call(page, 'cursor.set', {position: [0, 5, 0]});

  await page.locator('.pr-workspaces button', {hasText: '애니메이션'}).click();
  await page.locator('.dv-tab', {hasText: '메시 소켓'}).first().click();
  // 창에서 socket.add: 이름만 넣으면 고른 노드에, 점은 point로
  const add = page.locator('.pr-feature-item[data-command="socket.add"]');
  await add.locator('.pr-feature-cmd').click();
  await add.locator('.pr-feature-form input[type="text"]').first().fill('top');
  await add.locator('button', {hasText: '실행'}).click();
  await expect(add.locator('.pr-feature-out')).not.toBeEmpty();
  const listed = await call(page, 'socket.list', {id: box.id});
  expect(listed.nodes[0].sockets[0].name).toBe('top');

  // MCP로 붙이기
  const r = await page.evaluate(([b, t]) => (globalThis as any).prismEditor.engine.callAs('attach.set', {ids: [b], target: t, socket: 'top'}, 'mcp'), [ball.id, box.id]);
  expect(r.ok).toBe(true);
  const after = await call(page, 'socket.list', {id: box.id});
  expect(after.nodes[0].sockets[0].attached).toEqual([ball.id]);
  await expect(page.locator('.pr-feature-status .pr-feature-block[data-command="socket.list"]')).toBeVisible();
  await shot(page, 'editor-sockets.png');

  // 되돌리면 떨어진다
  await call(page, 'edit.undo');
  const undone = await call(page, 'socket.list', {id: box.id});
  expect(undone.nodes[0].sockets[0].attached).toEqual([]);
  await app.close();
});
