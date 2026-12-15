// TAA를 실제 WebGL2에서 검사한다: 오류 없이 돌고, 멈춘 카메라에서 수렴하고, 계단이 줄어든다.
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo} from './helpers.mjs';

const exec = (page, name, input = {}) => page.evaluate(([n, i]) => globalThis.prism.engine.commands.execute(n, i), [name, input]);
async function settle(page, k = 4) {
  const n = await page.evaluate(() => Number(document.body.dataset.frames));
  await page.waitForFunction(m => Number(document.body.dataset.frames) >= m, n + k);
}
// 가로로 이웃한 화소 차의 합: 계단(톱니)이 많을수록 크다
const edgeEnergy = px => {let e = 0; for (let y = 0; y < 108; y++) for (let x = 1; x < 192; x++) {const i = (y * 192 + x) * 4; e += Math.abs(px[i + 1] - px[i - 3]);} return e;};

for (const ver of ['latest', 'r128']) {
  test(`TAA가 ${ver}에서 오류 없이 돌고 멈춘 화면에서 수렴한다`, async ({page}, testInfo) => {
    const errors = await openDemo(page, `shot=oblique&time=day&orbit=0&hdr=1&fxaa=0${ver === 'r128' ? '&three=r128' : ''}`);
    const noAa = await canvasPixels(page, 384, 216);
    await page.screenshot({path: testInfo.outputPath(`taa-${ver}-off.png`)});
    expect((await exec(page, 'gfx.setPost', {taa: true})).ok).toBe(true);
    await settle(page, 24);
    const a = await canvasPixels(page);
    await settle(page, 8);
    const b = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`taa-${ver}-on.png`)});
    // 멈춘 카메라: 흔들림이 기록에 섞여 프레임마다 거의 같아야 한다
    const still = diff(a, b);
    console.log(`${ver} TAA 연속 두 프레임: 평균차 ${still.mean.toFixed(2)}, 다른 픽셀 ${(still.badRatio * 100).toFixed(2)}%`);
    expect(still.mean).toBeLessThan(1.5);
    const withAa = await canvasPixels(page, 384, 216);
    const d = diff(noAa, withAa);
    console.log(`${ver} TAA 켬 대 끔: 평균차 ${d.mean.toFixed(2)}`);
    expect(d.mean).toBeGreaterThan(0.2);
    expect(d.mean).toBeLessThan(10);
    expectNoErrors(errors);
  });
}

test('TAA는 계단을 줄인다(가로 이웃 화소 차가 준다)', async ({page}) => {
  const errors = await openDemo(page, 'shot=facade&time=day&orbit=0&hdr=1&fxaa=0');
  const off = edgeEnergy(await canvasPixels(page));
  await exec(page, 'gfx.setPost', {taa: true});
  await settle(page, 24);
  const on = edgeEnergy(await canvasPixels(page));
  console.log(`가장자리 에너지: TAA 끔 ${off}, 켬 ${on}`);
  expect(on).toBeLessThan(off);
  expectNoErrors(errors);
});
