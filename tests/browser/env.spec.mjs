// 환경광(IBL)과 하늘 돔을 실제 WebGL2에서 검사한다.
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo, variance} from './helpers.mjs';

const exec = (page, name, input = {}) => page.evaluate(([n, i]) => globalThis.prism.engine.commands.execute(n, i), [name, input]);
async function settle(page, k = 4) {
  const n = await page.evaluate(() => Number(document.body.dataset.frames));
  await page.waitForFunction(m => Number(document.body.dataset.frames) >= m, n + k);
}

test('환경 지도·SH의 GLSL 읽기가 CPU와 같다', async ({page}) => {
  await openDemo(page, 'shot=street&orbit=0&ibl=1', 4);
  const r = await page.evaluate(() => {
    const ib = globalThis.prism.ibl, e = ib.envState();
    if (!e.atlas) return {skip: '환경광이 구워지지 않았다'};
    const gl = document.createElement('canvas').getContext('webgl2');
    if (!gl.getExtension('EXT_color_buffer_float')) return {skip: 'EXT_color_buffer_float 없음'};
    const dirs = [], roughs = [0, 0.13, 0.5, 0.77, 1];
    for (let i = 0; i < 24; i++) {
      const t = Math.acos(1 - 2 * ((i * 0.618 + 0.05) % 1)), p = i * 2.399;
      dirs.push([Math.sin(t) * Math.cos(p), Math.cos(t), Math.sin(t) * Math.sin(p)]);
    }
    const N = dirs.length * roughs.length, size = ib.ENV_SIZE, levels = ib.ENV_LEVELS;
    const fs = `#version 300 es
precision highp float;
#define texture2D texture
#define PRISM_ENV_SIZE ${size.toFixed(1)}
#define PRISM_ENV_LEVELS ${levels.toFixed(1)}
${ib.ENV_GLSL}
${ib.SH_GLSL}
uniform vec4 uQ[${N}]; out vec4 o;
void main() {
  int i = int(gl_FragCoord.x);
  vec3 d = normalize(uQ[i].xyz);
  o = gl_FragCoord.y < 1.0 ? vec4(prismEnvRadiance(d, uQ[i].w), 1.0) : vec4(prismShIrradiance(d), 1.0);
}`;
    const vs = '#version 300 es\nin vec2 p; void main(){ gl_Position = vec4(p, 0.0, 1.0); }';
    const sh = (t, src) => {const s = gl.createShader(t); gl.shaderSource(s, src); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s;};
    const prog = gl.createProgram();
    gl.attachShader(prog, sh(gl.VERTEX_SHADER, vs)); gl.attachShader(prog, sh(gl.FRAGMENT_SHADER, fs)); gl.linkProgram(prog);
    gl.useProgram(prog);
    const q = [];
    for (const r of roughs) for (const d of dirs) q.push(...d, r);
    gl.uniform4fv(gl.getUniformLocation(prog, 'uQ'), new Float32Array(q));
    gl.uniform3fv(gl.getUniformLocation(prog, 'uPrismSH'), new Float32Array(e.sh));
    const env = gl.createTexture();
    gl.activeTexture(gl.TEXTURE0); gl.bindTexture(gl.TEXTURE_2D, env);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA16F, size, size * levels, 0, gl.RGBA, gl.FLOAT, new Float32Array(e.atlas));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    gl.uniform1i(gl.getUniformLocation(prog, 'uPrismEnvMap'), 0);
    const tex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, tex); gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA32F, N, 2);
    const fb = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);
    gl.bindTexture(gl.TEXTURE_2D, env);
    gl.viewport(0, 0, N, 2);
    const buf = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
    const loc = gl.getAttribLocation(prog, 'p'); gl.enableVertexAttribArray(loc); gl.vertexAttribPointer(loc, 2, gl.FLOAT, false, 0, 0);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    const out = new Float32Array(N * 2 * 4); gl.readPixels(0, 0, N, 2, gl.RGBA, gl.FLOAT, out);
    let envErr = 0, shErr = 0, scale = 1e-4;
    let i = 0;
    for (const r of roughs) for (const d of dirs) {
      const c = ib.sampleAtlas(e.atlas, d, r), s = ib.evalSH(e.sh, d);
      for (let k = 0; k < 3; k++) {
        scale = Math.max(scale, Math.abs(c[k]));
        envErr = Math.max(envErr, Math.abs(c[k] - out[i * 4 + k]));
        shErr = Math.max(shErr, Math.abs(s[k] - out[(N + i) * 4 + k]) / Math.max(1e-3, Math.abs(s[k])));
      }
      i++;
    }
    return {envErr: envErr / scale, shErr};
  });
  test.skip(!!r.skip, r.skip);
  console.log(`환경 지도 GLSL 대 CPU 최대 오차(최대 휘도 대비) ${r.envErr.toExponential(2)}, SH 조도 최대 상대 오차 ${r.shErr.toExponential(2)}`);
  // 반정밀 텍스처 양자화와 GPU 쌍선형 보간의 고정소수 가중치 때문에 1% 남짓은 허용한다.
  expect(r.envErr).toBeLessThan(0.02);
  expect(r.shErr).toBeLessThan(1e-3);
});

for (const ver of ['latest', 'r128']) {
  test(`환경광이 ${ver}에서 오류 없이 그려지고 켜고 끄면 화면이 바뀐다`, async ({page}, testInfo) => {
    const errors = await openDemo(page, `shot=street&time=dusk&orbit=0&mat=prism&ibl=1${ver === 'r128' ? '&three=r128' : ''}`);
    const on = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`ibl-${ver}-on.png`)});
    const st = (await exec(page, 'env.get')).result;
    expect(st.on).toBe(true);
    expect(st.builds).toBeGreaterThan(0);
    console.log(`${ver} 환경광 굽기 ${st.buildMs} ms, 위 조도 ${st.irradianceUp}`);
    expect((await exec(page, 'env.set', {on: false})).ok).toBe(true);
    await settle(page);
    const off = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`ibl-${ver}-off.png`)});
    const d = diff(on, off);
    console.log(`${ver} 환경광 켬 대 끔: 평균차 ${d.mean.toFixed(2)}, 다른 픽셀 ${(d.badRatio * 100).toFixed(1)}%`);
    expect(d.mean).toBeGreaterThan(0.3);
    // 밝기 맞추기 때문에 전체 밝기는 크게 바뀌지 않아야 한다
    expect(d.mean).toBeLessThan(25);
    await exec(page, 'material.debugView', {view: 'specular'});
    await settle(page);
    expect(variance(await canvasPixels(page))).toBeGreaterThan(1);
    expectNoErrors(errors);
  });
}

test('하늘 돔이 하늘 자리에 그라데이션을 그린다', async ({page}, testInfo) => {
  const errors = await openDemo(page, 'shot=horizon&time=day&orbit=0&sky=1');
  await page.screenshot({path: testInfo.outputPath('sky-dome.png')});
  const withDome = await canvasPixels(page);
  await exec(page, 'env.set', {dome: false});
  await settle(page);
  const without = await canvasPixels(page);
  await page.screenshot({path: testInfo.outputPath('sky-dome-off.png')});
  // 화면 위 1/4(먼 지평선 장면에서는 하늘)만 본다
  const top = px => px.slice(0, 192 * 27 * 4);
  const d = diff(top(withDome), top(without));
  const col = (px, y) => [px[(y * 192 + 96) * 4], px[(y * 192 + 96) * 4 + 1], px[(y * 192 + 96) * 4 + 2]];
  console.log(`하늘 돔 위 1/4 평균차 ${d.mean.toFixed(2)}; 맨 위 ${col(withDome, 1)} / 1/4 지점 ${col(withDome, 26)}; 돔 없이 ${col(without, 1)}`);
  expect(d.mean).toBeGreaterThan(1);
  // 돔이 있으면 맨 위와 그 아래의 색이 다르다(고른 지우기 색이 아니다)
  const a = col(withDome, 1), b = col(withDome, 26);
  expect(Math.abs(a[0] - b[0]) + Math.abs(a[1] - b[1]) + Math.abs(a[2] - b[2])).toBeGreaterThan(2);
  expectNoErrors(errors);
});
