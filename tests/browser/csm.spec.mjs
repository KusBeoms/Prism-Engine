// 캐스케이드 그림자를 실제 WebGL2에서 검사한다: 조각 지도가 그려지고, 그림자가 생기고, 조각이 거리에 따라 바뀐다.
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo} from './helpers.mjs';

const exec = (page, name, input = {}) => page.evaluate(([n, i]) => globalThis.prism.engine.commands.execute(n, i), [name, input]);
async function settle(page, k = 4) {
  const n = await page.evaluate(() => Number(document.body.dataset.frames));
  await page.waitForFunction(m => Number(document.body.dataset.frames) >= m, n + k);
}
/** 화면 픽셀 중 어두운(그림자) 비율 */
const darkRatio = px => {let d = 0; for (let i = 0; i < px.length; i += 4) if (px[i] < 60) d++; return d / (px.length / 4);};

for (const ver of ['latest', 'r128']) {
  test(`캐스케이드 그림자가 ${ver}에서 오류 없이 그려진다`, async ({page}, testInfo) => {
    const errors = await openDemo(page, `shot=street&time=day&orbit=0&mat=prism&shadows=0${ver === 'r128' ? '&three=r128' : ''}`);
    const off = await canvasPixels(page);
    expect((await exec(page, 'shadows.set', {on: true})).ok).toBe(true);
    await settle(page, 6);
    const st = (await exec(page, 'shadows.get')).result;
    console.log(`${ver} CSM: 조각 ${st.cascades}개 경계 ${st.splits.join(', ')} m, 텍셀 ${st.texels.join(', ')} m, 가림막 ${st.casters}, 그리기 CPU ${st.renderMs} ms, ${st.megabytes} MB`);
    expect(st.attached).toBe(true);
    expect(st.renders).toBeGreaterThan(0);
    const on = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`csm-${ver}-on.png`)});
    const d = diff(on, off);
    console.log(`${ver} CSM 켬 대 끔 평균차 ${d.mean.toFixed(2)}`);
    expect(d.mean).toBeGreaterThan(0.5);
    // 그림자 보기: 그림자 진 곳이 있어야 하고 전부 그림자여서도 안 된다
    await exec(page, 'material.debugView', {view: 'shadow'});
    await settle(page);
    const sh = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`csm-${ver}-shadow.png`)});
    const dark = darkRatio(sh);
    console.log(`${ver} 그림자 픽셀 비율 ${(dark * 100).toFixed(1)}%`);
    expect(dark).toBeGreaterThan(0.01);
    expect(dark).toBeLessThan(0.8);
    // 조각 보기: 거리에 따라 두 가지 이상 조각 색이 보인다
    await exec(page, 'material.debugView', {view: 'cascade'});
    await settle(page);
    const cs = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`csm-${ver}-cascades.png`)});
    const hues = new Set();
    for (let i = 0; i < cs.length; i += 4) {
      const [r, g, b] = [cs[i], cs[i + 1], cs[i + 2]], m = Math.max(r, g, b);
      if (m < 40) continue;
      hues.add(r === m && g < m * 0.8 ? 'r' : g === m && r < m * 0.8 ? 'g' : b === m ? 'b' : r > m * 0.8 && g > m * 0.8 && b < m * 0.6 ? 'y' : 'x');
    }
    console.log(`${ver} 조각 색 ${[...hues].join(',')}`);
    expect([...hues].filter(h => h !== 'x').length).toBeGreaterThanOrEqual(2);
    expectNoErrors(errors);
  });
}
