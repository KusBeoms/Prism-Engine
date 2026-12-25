// 3D 뷰 글자: 손잡이 옆 치수("가로 1.00 m")의 한글이 "??"로 깨지지 않는다.
// 글꼴에 없는 글자는 엔진이 "?"로 그리고 viewer.stats의 missing_glyphs에 모은다.
import {test, expect} from '@playwright/test';
import {call, launch, newUserData, shot} from './helpers.js';

test('3D 뷰 글자에 글꼴에 없는 글자가 없다', async () => {
  const {app, page} = await launch(newUserData());
  const made = await call(page, 'scene.create', {name: '치수 상자', shape: 'box'}) as {id: number};
  await call(page, 'selection.set', {ids: [made.id], mode: 'replace'});
  type Stats = {frames: number; ui_font: string; missing_glyphs: string};
  const stats = () => call(page, 'viewer.stats') as Promise<Stats>;
  const from = (await stats()).frames;
  await expect.poll(async () => (await stats()).frames, {timeout: 120_000}).toBeGreaterThan(from + 5);
  await shot(page, 'editor-viewport-font.png');
  const s = await stats();
  console.log('3D 뷰 글꼴', s.ui_font, '없는 글자', JSON.stringify(s.missing_glyphs));
  expect(s.ui_font).not.toBe('');
  expect(s.missing_glyphs).toBe('');
  await app.close();
});
