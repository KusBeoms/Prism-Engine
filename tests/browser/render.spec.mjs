// 시험장을 실제 브라우저(WebGL2)에서 그린다. r128과 최신 three를 카메라 8곳 × 낮·노을·밤 24장면에서 비교한다.
import {writeFileSync} from 'node:fs';
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo, variance} from './helpers.mjs';

const SHOTS = ['street', 'crossing', 'facade', 'park', 'low', 'oblique', 'aerial', 'horizon'];
const TIMES = ['day', 'dusk', 'night'];

test('시험장이 오류 없이 그려진다', async ({page}) => {
  const errors = await openDemo(page, 'shot=oblique&time=day');
  expect(variance(await canvasPixels(page))).toBeGreaterThan(20);
  expectNoErrors(errors);
  const info = await page.evaluate(() => globalThis.prism.engine.commands.execute('gfx.getEffects').result);
  expect(info.threeRevision).toBeGreaterThan(150);
});

test('r128과 최신 three의 24장면 비교', async ({browser}, testInfo) => {
  const rows = [];
  for (const shot of SHOTS) for (const time of TIMES) {
    const shots = {};
    for (const ver of ['r128', 'latest']) {
      const page = await browser.newPage();
      const errors = await openDemo(page, `shot=${shot}&time=${time}&three=${ver === 'r128' ? 'r128' : 'latest'}`);
      expectNoErrors(errors);
      shots[ver] = await canvasPixels(page);
      await page.screenshot({path: testInfo.outputPath(`${shot}-${time}-${ver}.png`)});
      await page.close();
    }
    expect(variance(shots.latest), `${shot}/${time} 최신이 비었다`).toBeGreaterThan(5);
    rows.push({shot, time, ...diff(shots.r128, shots.latest)});
  }
  const lines = rows.map(r => `${r.shot.padEnd(9)} ${r.time.padEnd(6)} 평균차 ${r.mean.toFixed(2).padStart(6)}  다른 픽셀 ${(r.badRatio * 100).toFixed(1).padStart(5)}%`);
  console.log(['r128 대 최신 three (기본 색 모드)', ...lines].join('\n'));
  writeFileSync(testInfo.outputPath('compare.json'), JSON.stringify(rows, null, 1));
  await testInfo.attach('compare.json', {path: testInfo.outputPath('compare.json')});
  // 통과 기준(계획서 0단계): 의도한 색 변화 외에는 같다. 첫 측정 전이라 크게 어긋날 때만 실패로 본다.
  for (const r of rows) expect(r.mean, `${r.shot}/${r.time}`).toBeLessThan(25);
});

test('색 모드 srgb는 오류 없이 그려진다', async ({page}) => {
  const errors = await openDemo(page, 'shot=street&time=dusk&color=srgb');
  expect(variance(await canvasPixels(page))).toBeGreaterThan(5);
  expectNoErrors(errors);
});
