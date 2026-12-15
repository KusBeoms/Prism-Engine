// 렌더 경로(classic, pbr)를 실제 WebGL2에서 검사한다: 두 three 버전, 낮·해질녘·밤.
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo, variance} from './helpers.mjs';

for (const ver of ['latest', 'r128']) {
  test(`pbr 경로가 ${ver}에서 오류 없이 그려진다(낮·해질녘·밤)`, async ({page}, testInfo) => {
    test.setTimeout(5 * 60_000);
    const errors = await openDemo(page, `shot=street&time=day&orbit=0&path=pbr${ver === 'r128' ? '&three=r128' : ''}`, 30);
    const st = await page.evaluate(() => globalThis.prism.engine.commands.execute('render.getPath').result);
    expect(st.path).toBe('pbr');
    for (const time of ['day', 'dusk', 'night']) {
      await page.evaluate(t => globalThis.prism.bench.apply('street', t), time);
      const n = await page.evaluate(() => Number(document.body.dataset.frames));
      await page.waitForFunction(m => Number(document.body.dataset.frames) >= m, n + 16);
      const px = await canvasPixels(page);
      expect(variance(px), time).toBeGreaterThan(20);
      await page.screenshot({path: testInfo.outputPath(`pbr-${ver}-${time}.png`)});
    }
    // classic으로 돌리면 예전 화면과 같다
    await page.evaluate(() => globalThis.prism.bench.apply('street', 'day'));
    await page.evaluate(() => globalThis.prism.engine.commands.execute('render.setPath', {path: 'classic'}));
    const n = await page.evaluate(() => Number(document.body.dataset.frames));
    await page.waitForFunction(m => Number(document.body.dataset.frames) >= m, n + 6);
    const back = await canvasPixels(page);
    const fresh = await page.context().newPage();
    const errors2 = await openDemo(fresh, `shot=street&time=day&orbit=0${ver === 'r128' ? '&three=r128' : ''}`);
    const classic = await canvasPixels(fresh);
    const d = diff(back, classic);
    console.log(`${ver} pbr→classic 대 처음부터 classic: 평균차 ${d.mean.toFixed(2)}`);
    expect(d.mean).toBeLessThan(1);
    expectNoErrors(errors);
    expectNoErrors(errors2);
  });
}
