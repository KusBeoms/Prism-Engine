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

/** 한 페이지에서 장면을 바꿔 가며 찍는다(장면마다 페이지를 새로 열면 SwiftShader에서 너무 느리다). */
async function captureAll(page, ver, testInfo) {
  const errors = await openDemo(page, `shot=street&time=day&orbit=0${ver === 'r128' ? '&three=r128' : ''}`);
  const out = {};
  for (const shot of SHOTS) for (const time of TIMES) {
    const before = await page.evaluate(([s, t]) => {globalThis.prism.bench.apply(s, t); return Number(document.body.dataset.frames);}, [shot, time]);
    // 셰이더가 다시 컴파일될 수 있어 몇 프레임 지나서 찍는다.
    await page.waitForFunction(n => Number(document.body.dataset.frames) >= n, before + 4, {timeout: 60_000});
    out[`${shot}/${time}`] = await canvasPixels(page);
    if (time === 'day' || shot === 'street') await page.screenshot({path: testInfo.outputPath(`${shot}-${time}-${ver}.png`)});
  }
  expectNoErrors(errors);
  return out;
}

test('r128과 최신 three의 24장면 비교', async ({browser}, testInfo) => {
  test.setTimeout(10 * 60_000);
  const all = {};
  for (const ver of ['r128', 'latest']) {
    const page = await browser.newPage();
    all[ver] = await captureAll(page, ver, testInfo);
    await page.close();
  }
  const rows = [];
  for (const shot of SHOTS) for (const time of TIMES) {
    const k = `${shot}/${time}`;
    expect(variance(all.latest[k]), `${k} 최신이 비었다`).toBeGreaterThan(5);
    rows.push({shot, time, ...diff(all.r128[k], all.latest[k])});
  }
  const lines = rows.map(r => `${r.shot.padEnd(9)} ${r.time.padEnd(6)} 평균차 ${r.mean.toFixed(2).padStart(6)}  다른 픽셀 ${(r.badRatio * 100).toFixed(1).padStart(5)}%`);
  console.log(['r128 대 최신 three (기본 색 모드)', ...lines].join('\n'));
  writeFileSync(testInfo.outputPath('compare.json'), JSON.stringify(rows, null, 1));
  await testInfo.attach('compare.json', {path: testInfo.outputPath('compare.json')});
  // 통과 기준(계획서 0단계): 의도한 색 변화 외에는 같다. 첫 측정(4번 PR)에서 평균차 최대 3.0, 다른 픽셀 최대 10%였다.
  for (const r of rows) {
    expect(r.mean, `${r.shot}/${r.time} 평균차`).toBeLessThan(5);
    expect(r.badRatio, `${r.shot}/${r.time} 다른 픽셀 비율`).toBeLessThan(0.15);
  }
});

test('색 모드 srgb는 오류 없이 그려진다', async ({page}) => {
  const errors = await openDemo(page, 'shot=street&time=dusk&color=srgb');
  expect(variance(await canvasPixels(page))).toBeGreaterThan(5);
  expectNoErrors(errors);
});
