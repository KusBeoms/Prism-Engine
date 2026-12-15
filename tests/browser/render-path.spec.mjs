// 렌더 경로(classic, pbr)를 실제 WebGL2에서 검사한다: 두 three 버전, 낮·해질녘·밤.
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo, variance} from './helpers.mjs';

const exec = (page, name, input = {}) => page.evaluate(([n, i]) => globalThis.prism.engine.commands.execute(n, i), [name, input]);
async function settle(page, k = 6) {
  const n = await page.evaluate(() => Number(document.body.dataset.frames));
  await page.waitForFunction(m => Number(document.body.dataset.frames) >= m, n + k);
}

for (const ver of ['latest', 'r128']) {
  test(`pbr 경로가 ${ver}에서 오류 없이 그려진다(낮·해질녘·밤)`, async ({page}, testInfo) => {
    test.setTimeout(5 * 60_000);
    const errors = await openDemo(page, `shot=street&time=day&orbit=0${ver === 'r128' ? '&three=r128' : ''}`);
    // 같은 페이지에서 classic 화면을 먼저 찍어 둔다(벤치 장면 적용으로 카메라·시간을 맞춘다)
    await page.evaluate(() => globalThis.prism.bench.apply('street', 'day'));
    await settle(page);
    const before = await canvasPixels(page);
    expect((await exec(page, 'render.setPath', {path: 'pbr'})).ok).toBe(true);
    expect((await exec(page, 'render.getPath')).result.path).toBe('pbr');
    for (const time of ['day', 'dusk', 'night']) {
      await page.evaluate(t => globalThis.prism.bench.apply('street', t), time);
      await settle(page, 16);
      const px = await canvasPixels(page);
      expect(variance(px), time).toBeGreaterThan(20);
      await page.screenshot({path: testInfo.outputPath(`pbr-${ver}-${time}.png`)});
    }
    // classic으로 돌리면 예전 화면과 같다
    await page.evaluate(() => globalThis.prism.bench.apply('street', 'day'));
    expect((await exec(page, 'render.setPath', {path: 'classic'})).ok).toBe(true);
    await settle(page);
    const back = await canvasPixels(page);
    const d = diff(back, before);
    console.log(`${ver} pbr→classic 대 처음 classic: 평균차 ${d.mean.toFixed(2)}, 다른 픽셀 ${(d.badRatio * 100).toFixed(1)}%`);
    expect(d.mean).toBeLessThan(1);
    expectNoErrors(errors);
  });

  test(`?path=pbr로 시작하면 ${ver}에서 첫 프레임에 pbr이 켜진다`, async ({page}) => {
    const errors = await openDemo(page, `shot=street&time=dusk&orbit=0&path=pbr${ver === 'r128' ? '&three=r128' : ''}`, 10);
    expect((await exec(page, 'render.getPath')).result.path).toBe('pbr');
    expect((await exec(page, 'material.status')).result.on).toBe(true);
    expect(variance(await canvasPixels(page))).toBeGreaterThan(20);
    expectNoErrors(errors);
  });
}
