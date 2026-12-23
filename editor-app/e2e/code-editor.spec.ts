// 코드 편집기: 엔진 명령 자동완성(이름·인자), 틀린 인자 표시, 친 글이 명령으로 들어감, 보안 정책(CSP) 오류 없음.
import {test, expect} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

test('코드 편집기가 엔진 명령을 자동완성한다', async () => {
  const {app, page} = await launch(newUserData());
  const problems: string[] = [];
  page.on('pageerror', (e) => {if (!/알 수 없는 명령|인자 오류|\bsha\b/.test(e.message)) problems.push(e.message);});  // 미리보기가 돌린 틀린 코드·치다 만 코드({sha)의 오류는 맞는 것
  page.on('console', (m) => {if (/Content Security Policy|Could not create web worker/i.test(m.text())) problems.push(m.text());});
  await page.locator('.pr-workspaces button', {hasText: '2D 화면'}).click();
  const bench = page.locator('.pr-ui-bench');
  await bench.locator('button', {hasText: '새 화면'}).click();
  await bench.locator('.pr-ui-tab', {hasText: 'app.ts'}).click();
  const editor = bench.locator('.pr-ui-codehost .monaco-editor').first();
  await expect(editor).toBeVisible();

  const text = async () => (await call(page, 'ui.file.get', {name: 'hud', path: 'app.ts'})).text as string;
  await editor.click();
  await page.keyboard.press('ControlOrMeta+a');
  await page.keyboard.press('Delete');
  await page.keyboard.type("prism.call('scene.crea");
  const list = page.locator('.suggest-widget.visible .monaco-list-row');
  await expect(list.filter({hasText: 'scene.create'}).first()).toBeVisible({timeout: 60_000});
  await shot(page, 'editor-code-complete.png');
  await page.keyboard.press('Enter');
  await expect.poll(() => page.evaluate(() => (globalThis as any).prismMonaco.monaco.editor.getModels()[0].getValue())).toBe("prism.call('scene.create')");
  await page.keyboard.press('ArrowRight');  // 닫는 따옴표 밖으로 (괄호는 저절로 닫혔다)
  await page.keyboard.type(', {sha');
  await expect(list.filter({hasText: 'shape'}).first()).toBeVisible({timeout: 60_000});
  await page.keyboard.press('Escape');

  // 친 글은 ui.file.set으로 들어간다 (Ctrl+S는 바로)
  await page.keyboard.press('ControlOrMeta+a');
  await page.keyboard.insertText("prism.call('scene.create', {shape: 'nope'});\n");
  await page.keyboard.press('ControlOrMeta+s');
  await expect.poll(text).toBe("prism.call('scene.create', {shape: 'nope'});\n");
  // 틀린 인자에는 밑줄
  const marks = () => page.evaluate(() => (globalThis as any).prismMonaco.monaco.editor.getModelMarkers({}).map((m: any) => `${m.startLineNumber}: ${m.message}`));
  await expect.poll(async () => (await marks()).join('\n'), {timeout: 60_000}).toMatch(/^1: Type '"nope"' is not assignable/);
  await expect(bench.locator('.squiggly-error').first()).toBeVisible({timeout: 60_000});
  await shot(page, 'editor-code-error.png');

  // 밖(AI·되돌리기)에서 바꾸면 따라온다. 칸을 떠나 있을 때
  await bench.locator('.pr-ui-row[data-screen="hud"]').click();
  await call(page, 'ui.file.set', {name: 'hud', path: 'index.html', text: '<p>밖에서 바꾼 글</p>'});
  await expect(editor).toContainText('밖에서');
  expect(problems).toEqual([]);
  await app.close();
});
