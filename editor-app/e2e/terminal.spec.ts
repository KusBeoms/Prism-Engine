// 터미널 창: 프로젝트 폴더에서 셸이 뜨고, 작업 공간을 바꾸거나 페이지를 다시 읽어도 이어지고, 도움말은 실제 MCP 경로를 보인다
import {expect, test, type Page} from '@playwright/test';
import {existsSync, mkdirSync, readFileSync, realpathSync} from 'node:fs';
import * as path from 'node:path';
import {clickMenu, isBrowser, launch, newUserData, shot, stubDialogs, tempDir} from './helpers.js';

const screen = (page: Page) => page.locator('.pr-term-screen:not([hidden]) .xterm-rows');
/** 넣은 글의 메아리가 아니라 셸이 계산한 답인지 본다 */
const sum = (a: number, b: number) => process.platform === 'win32' ? `echo =${String(a + b).split('').join('^')}=` : `echo "=$((${a}+${b}))="`;

async function type(page: Page, line: string) {
  await page.locator('.pr-term-screen:not([hidden]) .xterm-helper-textarea').focus();
  await page.keyboard.type(line);
  await page.keyboard.press('Enter');
}

test('프로젝트 폴더의 셸이 오른쪽에서 돌고, 화면이 바뀌어도 이어진다', async () => {
  test.skip(isBrowser, '브라우저 판에는 셸이 없다');
  const {app, page} = await launch(newUserData());
  const dir = realpathSync(tempDir('prism-term-proj-')), file = path.join(dir, 'game.prism');
  await stubDialogs(app, file, file);
  await clickMenu(app, page, '파일', '다른 이름으로 저장');
  await expect.poll(() => existsSync(file)).toBe(true);

  await page.getByRole('button', {name: '터미널', exact: true}).click();
  await expect(page.locator('.pr-term-folder')).toHaveText(new RegExp(path.basename(dir)));
  await type(page, sum(40, 2));
  await expect(screen(page)).toContainText('=42=');
  await type(page, process.platform === 'win32' ? 'cd' : 'pwd');
  await expect(screen(page)).toContainText(path.basename(dir));
  // 3D 뷰의 오른쪽, 인스펙터와 같은 자리
  const [term, view] = await Promise.all([page.locator('.pr-term').boundingBox(), page.locator('#canvas').boundingBox()]);
  expect(term!.x).toBeGreaterThanOrEqual(view!.x + view!.width - 1);
  await shot(page, 'terminal.png');

  // 셸에 치는 지우기·되돌리기 키가 씬을 건드리지 않는다
  const history = () => page.evaluate(() => (globalThis as any).prismEditor.engine.call('edit.history').position);
  const before = await history();
  await page.keyboard.press('Delete');
  await page.keyboard.press('Control+d');  // 빈 줄의 Ctrl+D는 셸 끝내기
  if (process.platform !== 'win32') await expect(page.locator('.pr-term-tab')).toHaveCount(0);
  expect(await history()).toBe(before);

  if (process.platform !== 'win32') await page.getByRole('button', {name: '새 셸', exact: true}).click();
  await type(page, sum(50, 5));
  await expect(screen(page)).toContainText('=55=');
  await page.getByRole('tab', {name: '도시'}).click();
  await page.getByRole('button', {name: '터미널', exact: true}).click();
  await expect(screen(page)).toContainText('=55=');
  // 엔진을 바꿀 때처럼 페이지를 다시 읽는다
  await page.reload();
  await page.waitForFunction(() => (globalThis as any).prismEditor?.lastStamp?.() != null, null, {timeout: 120_000});
  await page.getByRole('button', {name: '터미널', exact: true}).click();
  await expect(screen(page)).toContainText('=55=');
  await type(page, sum(60, 6));
  await expect(screen(page)).toContainText('=66=');
  await app.close();
});

test('셸이 도는 채로 꺼도 앱이 죽지 않는다', async () => {
  test.skip(isBrowser, '브라우저 판에는 셸이 없다');
  for (let i = 0; i < 3; ++i) {
    const {app, page} = await launch(newUserData());
    await page.getByRole('button', {name: '터미널', exact: true}).click();
    await type(page, sum(40, 2));
    await expect(screen(page)).toContainText('=42=');
    await page.getByRole('button', {name: '새 셸', exact: true}).click();
    await type(page, sum(50, 5));
    await expect(screen(page)).toContainText('=55=');
    const proc = app.electron!.process(), end = new Promise((r) => proc.once('exit', (code: number | null, signal: string | null) => r({code, signal})));
    await app.electron!.evaluate(({app: a}) => a.quit()).catch(() => { /* 답보다 먼저 꺼짐 */ });
    expect(await end).toEqual({code: 0, signal: null});
  }
});

test('도움말이 이 컴퓨터의 MCP 서버 경로를 보인다', async () => {
  const {app, page} = await launch(newUserData());
  await clickMenu(app, page, '도움말', '에디터 도움말');
  const first = page.locator('.pr-help-cmd code').first();
  await expect(first).toContainText('claude mcp add');
  if (isBrowser) {
    await expect(page.getByRole('button', {name: '터미널', exact: true})).toHaveCount(0);
  } else {
    const file = /node "([^"]+)"/.exec((await first.textContent())!)![1];
    expect(existsSync(file)).toBe(true);
    await first.scrollIntoViewIfNeeded();
  }
  await shot(page, 'help-mcp.png');
  await app.close();
});

test('AI 연결 창에서 단추로 MCP를 더하고, 터미널 목록에 다른 AI CLI를 더한다', async () => {
  test.skip(isBrowser, '브라우저 판에는 없다');
  const home = tempDir('prism-ai-home-');
  mkdirSync(path.join(home, '.cursor'));
  mkdirSync(path.join(home, '.codex'));
  process.env.PRISM_AI_HOME = home;
  const {app, page} = await launch(newUserData());
  delete process.env.PRISM_AI_HOME;
  await page.locator('.pr-pill').click();
  const cursor = page.locator('[data-tool="cursor"]');
  await page.getByRole('button', {name: 'Cursor 추가', exact: true}).click();
  await expect(cursor).toHaveAttribute('data-state', 'added');
  expect(existsSync(JSON.parse(readFileSync(path.join(home, '.cursor', 'mcp.json'), 'utf8')).mcpServers.prism.args[0])).toBe(true);
  await expect(page.locator('[data-tool="qwen"]')).toHaveAttribute('data-state', 'missing');
  await shot(page, 'ai-connect.png');
  await page.getByRole('button', {name: 'Cursor 빼기', exact: true}).click();
  await expect(cursor).toHaveAttribute('data-state', 'none');

  await page.getByRole('button', {name: '터미널', exact: true}).click();
  await page.getByRole('button', {name: 'AI 띄우기'}).click();
  await shot(page, 'ai-menu.png');
  await page.getByLabel('AI CLI 이름').fill('내 도구');
  await page.getByLabel('AI CLI 명령').fill(sum(30, 3));
  await page.getByRole('button', {name: '더하고 띄우기'}).click();
  await expect(page.locator('.pr-term-tab', {hasText: '내 도구'})).toHaveCount(1);
  await expect(screen(page)).toContainText('=33=');
  await page.getByRole('button', {name: 'AI 띄우기'}).click();
  await expect(page.getByRole('menuitem', {name: '내 도구'})).toHaveCount(1);
  await page.getByRole('button', {name: '내 도구 목록에서 지우기'}).click();
  await expect(page.getByRole('menuitem', {name: '내 도구'})).toHaveCount(0);
  await app.close();
});
