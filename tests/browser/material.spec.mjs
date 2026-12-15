// PrismMaterial과 엔진 BRDF를 실제 WebGL2에서 검사한다.
import {expect, test} from '@playwright/test';
import {canvasPixels, diff, expectNoErrors, openDemo, variance} from './helpers.mjs';

test('GLSL BRDF와 CPU BRDF가 같은 값을 낸다', async ({page}) => {
  await openDemo(page, 'shot=street&orbit=0', 2);
  const r = await page.evaluate(() => {
    const {glsl, brdf} = globalThis.prism;
    const cases = [];
    for (const roughness of [0.05, 0.3, 0.6, 1]) for (const [vx, vz] of [[0.2, 0.98], [0.8, 0.6], [0.97, 0.24]]) for (const f0 of [0.04, 0.9]) {
      cases.push({n: [0, 0, 1], v: [vx, 0, vz], l: [-0.4, 0.3, 0.866], roughness, f0, diffuse: 0.7});
    }
    const gl = document.createElement('canvas').getContext('webgl2');
    if (!gl.getExtension('EXT_color_buffer_float')) return {skip: 'EXT_color_buffer_float 없음'};
    const N = cases.length;
    const vs = '#version 300 es\nin vec2 p; void main(){ gl_Position = vec4(p, 0.0, 1.0); }';
    const fs = `#version 300 es
precision highp float;
#define texture2D texture
${glsl.BRDF_GLSL}
uniform vec3 uV[${N}]; uniform vec3 uL[${N}]; uniform vec3 uP[${N}];
out vec4 o;
void main() {
  int i = int(gl_FragCoord.x);
  vec3 n = vec3(0.0, 0.0, 1.0), v = normalize(uV[i]), l = normalize(uL[i]);
  PrismSurface s;
  s.diffuseColor = vec3(uP[i].z); s.f0 = vec3(uP[i].y); s.roughness = prismClampRoughness(uP[i].x); s.a = s.roughness * s.roughness;
  vec3 d = vec3(0.0), sp = vec3(0.0);
  prismDirectLightSplit(s, n, v, l, vec3(1.0), vec3(1.0), d, sp);
  float NoL = max(dot(n, l), 1e-6);
  o = vec4(sp.x / NoL, d.x / NoL, 0.0, 1.0);
}`;
    const sh = (t, src) => {const s = gl.createShader(t); gl.shaderSource(s, src); gl.compileShader(s); if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s;};
    const prog = gl.createProgram();
    gl.attachShader(prog, sh(gl.VERTEX_SHADER, vs)); gl.attachShader(prog, sh(gl.FRAGMENT_SHADER, fs)); gl.linkProgram(prog);
    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(prog));
    gl.useProgram(prog);
    const flat = k => new Float32Array(cases.flatMap(k));
    gl.uniform3fv(gl.getUniformLocation(prog, 'uV'), flat(c => c.v));
    gl.uniform3fv(gl.getUniformLocation(prog, 'uL'), flat(c => c.l));
    gl.uniform3fv(gl.getUniformLocation(prog, 'uP'), flat(c => [c.roughness, c.f0, c.diffuse]));
    const tex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA32F, N, 1);
    const fb = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);
    gl.viewport(0, 0, N, 1);
    const buf = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, buf);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
    const loc = gl.getAttribLocation(prog, 'p'); gl.enableVertexAttribArray(loc); gl.vertexAttribPointer(loc, 2, gl.FLOAT, false, 0, 0);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    const out = new Float32Array(N * 4);
    gl.readPixels(0, 0, N, 1, gl.RGBA, gl.FLOAT, out);
    let worst = 0;
    const rows = cases.map((c, i) => {
      const cpu = brdf.evalBrdf(c);
      const rel = (a, b) => Math.abs(a - b) / Math.max(1e-3, Math.abs(b));
      const e = Math.max(rel(out[i * 4], cpu.specular), rel(out[i * 4 + 1], cpu.diffuse));
      worst = Math.max(worst, e);
      return {roughness: c.roughness, v: c.v, f0: c.f0, gpu: out[i * 4], cpu: cpu.specular, e};
    });
    return {worst, rows};
  });
  test.skip(!!r.skip, r.skip);
  console.log(`GLSL 대 CPU BRDF 최대 상대 오차 ${r.worst.toExponential(2)} (${r.rows.length}경우)`);
  expect(r.worst).toBeLessThan(2e-3);
});

for (const ver of ['latest', 'r128']) {
  test(`PrismMaterial이 ${ver}에서 오류 없이 그려지고 디버그 보기가 바뀐다`, async ({page}) => {
    const errors = await openDemo(page, `shot=oblique&time=day&orbit=0&mat=prism${ver === 'r128' ? '&three=r128' : ''}`);
    const status = await page.evaluate(() => globalThis.prism.engine.commands.execute('material.status').result);
    expect(status.on).toBe(true);
    expect(status.meshes).toBeGreaterThan(0);
    const lit = await canvasPixels(page);
    expect(variance(lit)).toBeGreaterThan(20);
    await page.screenshot({path: test.info().outputPath(`prism-${ver}.png`)});
    const views = {};
    for (const view of ['normal', 'roughness', 'shadow']) {
      await page.evaluate(v => globalThis.prism.engine.commands.execute('material.debugView', {view: v}), view);
      const n = await page.evaluate(() => Number(document.body.dataset.frames));
      await page.waitForFunction(k => Number(document.body.dataset.frames) >= k, n + 3);
      views[view] = await canvasPixels(page);
      expect(diff(views[view], lit).mean, view).toBeGreaterThan(3);
    }
    expectNoErrors(errors);
  });
}

test('재질 구 갤러리가 두 three 버전에서 비슷하게 그려진다', async ({browser}, testInfo) => {
  const px = {};
  for (const ver of ['latest', 'r128']) {
    const page = await browser.newPage();
    const errors = await openDemo(page, `shot=street&time=day&orbit=0&gallery=materials${ver === 'r128' ? '&three=r128' : ''}`);
    px[ver] = await canvasPixels(page);
    await page.screenshot({path: testInfo.outputPath(`gallery-${ver}.png`)});
    expectNoErrors(errors);
    await page.close();
  }
  expect(variance(px.latest)).toBeGreaterThan(20);
  const d = diff(px.r128, px.latest);
  console.log(`재질 구 갤러리 r128 대 최신: 평균차 ${d.mean.toFixed(2)}, 다른 픽셀 ${(d.badRatio * 100).toFixed(1)}%`);
  expect(d.mean).toBeLessThan(8);
});

test('재질 값을 바꾸면 화면이 바뀌고 되돌리면 돌아온다', async ({page}) => {
  const errors = await openDemo(page, 'shot=street&time=day&orbit=0&mat=prism');
  const wait = async () => {const n = await page.evaluate(() => Number(document.body.dataset.frames)); await page.waitForFunction(k => Number(document.body.dataset.frames) >= k, n + 3);};
  await wait();
  const a = await canvasPixels(page);
  await page.evaluate(() => globalThis.prism.engine.commands.execute('material.set', {name: 'stone', metallic: 1, roughness: 0.1}));
  await page.evaluate(() => globalThis.prism.engine.commands.execute('material.set', {name: 'ash', emissive: 3}));
  await wait();
  const b = await canvasPixels(page);
  expect(diff(a, b).mean).toBeGreaterThan(2);
  await page.evaluate(() => {const c = globalThis.prism.engine.commands; c.execute('history.undo'); c.execute('history.undo');});
  await wait();
  expect(diff(a, await canvasPixels(page)).mean).toBeLessThan(0.5);
  expectNoErrors(errors);
});
