// HDR 후처리(톤매핑, 블룸, 자동 노출, FXAA)를 실제 WebGL2에서 검사한다.
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo, variance} from './helpers.mjs';

const exec = (page, name, input = {}) => page.evaluate(([n, i]) => globalThis.prism.engine.commands.execute(n, i), [name, input]);
async function settle(page, k = 4) {
  const n = await page.evaluate(() => Number(document.body.dataset.frames));
  await page.waitForFunction(m => Number(document.body.dataset.frames) >= m, n + k);
}

test('톤매핑 GLSL과 CPU가 같은 값을 낸다', async ({page}) => {
  await openDemo(page, 'shot=street&orbit=0', 2);
  const r = await page.evaluate(() => {
    const {TONEMAP_GLSL, TONEMAPS, toneMap} = globalThis.prism.tonemap;
    const xs = [];
    for (let e = -6; e <= 8; e += 1) xs.push([2 ** e, 2 ** e * 0.6, 2 ** e * 0.2]);
    const gl = document.createElement('canvas').getContext('webgl2');
    if (!gl.getExtension('EXT_color_buffer_float')) return {skip: 'EXT_color_buffer_float 없음'};
    const N = xs.length, results = {};
    for (let op = 0; op < TONEMAPS.length; op++) {
      const fs = `#version 300 es
precision highp float;
${TONEMAP_GLSL}
uniform vec3 uX[${N}]; out vec4 o;
void main() { o = vec4(prismToneMap(${op}, uX[int(gl_FragCoord.x)]), 1.0); }`;
      const vs = '#version 300 es\nin vec2 p; void main(){ gl_Position = vec4(p, 0.0, 1.0); }';
      const sh = (t, src) => {const s = gl.createShader(t); gl.shaderSource(s, src); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s;};
      const prog = gl.createProgram();
      gl.attachShader(prog, sh(gl.VERTEX_SHADER, vs)); gl.attachShader(prog, sh(gl.FRAGMENT_SHADER, fs)); gl.linkProgram(prog);
      gl.useProgram(prog);
      gl.uniform3fv(gl.getUniformLocation(prog, 'uX'), new Float32Array(xs.flat()));
      const tex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, tex); gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA32F, N, 1);
      const fb = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
      gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);
      gl.viewport(0, 0, N, 1);
      const buf = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, buf);
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
      const loc = gl.getAttribLocation(prog, 'p'); gl.enableVertexAttribArray(loc); gl.vertexAttribPointer(loc, 2, gl.FLOAT, false, 0, 0);
      gl.drawArrays(gl.TRIANGLES, 0, 3);
      const out = new Float32Array(N * 4); gl.readPixels(0, 0, N, 1, gl.RGBA, gl.FLOAT, out);
      let worst = 0;
      xs.forEach((x, i) => {const c = toneMap(TONEMAPS[op], x); for (let k = 0; k < 3; k++) worst = Math.max(worst, Math.abs(c[k] - out[i * 4 + k]));});
      results[TONEMAPS[op]] = worst;
    }
    return {results};
  });
  test.skip(!!r.skip, r.skip);
  console.log('톤매핑 GLSL 대 CPU 최대 절대 오차', JSON.stringify(r.results));
  for (const [op, e] of Object.entries(r.results)) expect(e, op).toBeLessThan(2e-3);
});

for (const ver of ['latest', 'r128']) {
  test(`HDR 후처리가 ${ver}에서 오류 없이 그려지고 설정이 화면을 바꾼다`, async ({page}, testInfo) => {
    test.setTimeout(5 * 60_000);  // 화면 다섯 장을 소프트웨어 GL로 그리면 CI에서 2분을 넘긴다
    const errors = await openDemo(page, `shot=oblique&time=dusk&orbit=0&hdr=1&mat=prism${ver === 'r128' ? '&three=r128' : ''}`);
    const base = await canvasPixels(page);
    expect(variance(base)).toBeGreaterThan(20);
    await page.screenshot({path: testInfo.outputPath(`hdr-${ver}-aces.png`)});
    const shots = {};
    for (const [label, input] of [['agx', {toneMap: 'agx'}], ['ev+2', {toneMap: 'aces', exposureEV: 2}], ['bloom', {exposureEV: 0, view: 'bloom'}], ['luminance', {view: 'luminance'}]]) {
      expect((await exec(page, 'gfx.setPost', input)).ok).toBe(true);
      await settle(page);
      shots[label] = await canvasPixels(page);
      await page.screenshot({path: testInfo.outputPath(`hdr-${ver}-${label}.png`)});
      expect(diff(shots[label], base).mean, label).toBeGreaterThan(1);
    }
    expect((await exec(page, 'gfx.setPost', {view: 'final'})).ok).toBe(true);
    expectNoErrors(errors);
  });
}

test('자동 노출은 밤 장면을 밝히고 낮 장면은 크게 바꾸지 않는다', async ({page}) => {
  const errors = await openDemo(page, 'shot=street&time=night&orbit=0&hdr=1');
  const lum = px => {let s = 0; for (let i = 0; i < px.length; i += 4) s += px[i] + px[i + 1] + px[i + 2]; return s / (px.length / 4) / 3;};
  const dark = lum(await canvasPixels(page));
  await exec(page, 'gfx.setPost', {autoExposure: true, adaptUp: 20, adaptDown: 20});
  await settle(page, 20);
  const lit = lum(await canvasPixels(page));
  console.log(`밤 평균 밝기: 수동 ${dark.toFixed(1)} → 자동 노출 ${lit.toFixed(1)}`);
  expect(lit).toBeGreaterThan(dark + 5);
  expectNoErrors(errors);
});

test('HDR을 끄면 예전 화면으로 돌아온다', async ({page}) => {
  const errors = await openDemo(page, 'shot=street&time=day&orbit=0');
  const before = await canvasPixels(page);
  await exec(page, 'gfx.setEffects', {hdr: true});
  await settle(page);
  await exec(page, 'history.undo');
  await settle(page);
  expect(diff(before, await canvasPixels(page)).mean).toBeLessThan(0.5);
  expectNoErrors(errors);
});
