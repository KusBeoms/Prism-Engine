// 밤 조명(광원 격자)을 실제 WebGL2에서 검사한다: 셰이더가 오류 없이 붙고, 밤에 켜면 화면이 밝아진다.
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo} from './helpers.mjs';

const exec = (page, name, input = {}) => page.evaluate(([n, i]) => globalThis.prism.engine.commands.execute(n, i), [name, input]);
async function settle(page, k = 4) {
  const n = await page.evaluate(() => Number(document.body.dataset.frames));
  await page.waitForFunction(m => Number(document.body.dataset.frames) >= m, n + k);
}
const mean = px => {let s = 0; for (let i = 0; i < px.length; i += 4) s += px[i] + px[i + 1] + px[i + 2]; return s / (px.length / 4) / 3;};

for (const ver of ['latest', 'r128']) {
  test(`밤 조명이 ${ver}에서 오류 없이 그려지고 켜면 밝아진다`, async ({page}, testInfo) => {
    const errors = await openDemo(page, `shot=street&time=night&orbit=0&mat=prism${ver === 'r128' ? '&three=r128' : ''}`);
    const off = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`lights-${ver}-off.png`)});
    const got = await exec(page, 'lights.fromGlow', {});
    expect(got.ok).toBe(true);
    await settle(page, 6);
    const st = (await exec(page, 'lights.status')).result;
    console.log(`${ver} 밤 조명 ${st.count}개, 격자 ${st.grid.nx}×${st.grid.nz} (${st.grid.cell} m), 빠짐 ${st.dropped}, 밤 배율 ${st.night.scale}, 격자 ${st.buildMs} ms`);
    expect(st.count).toBeGreaterThan(5);
    expect(st.night.scale).toBeGreaterThan(0.5);
    const on = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`lights-${ver}-on.png`)});
    const d = diff(on, off);
    console.log(`${ver} 밤 조명 켬 대 끔: 평균 밝기 ${mean(off).toFixed(1)} → ${mean(on).toFixed(1)}, 평균차 ${d.mean.toFixed(2)}`);
    expect(mean(on)).toBeGreaterThan(mean(off) + 0.5);
    // 낮으로 바꾸면 자동으로 꺼진다
    await page.evaluate(() => globalThis.prism.bench.apply('street', 'day'));
    await settle(page, 4);
    expect((await exec(page, 'lights.status')).result.night.scale).toBe(0);
    expectNoErrors(errors);
  });
}
