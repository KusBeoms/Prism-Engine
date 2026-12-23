// 포장한 앱이 켜지는지: 앱을 띄워 안에 든 엔진으로 명령을 부르고 되돌린다. 3D 뷰(WebGPU)가 떴는지도 본다.
//   node e2e/packaged.mjs <실행 파일> [사진.png]
import {_electron as electron} from '@playwright/test';
import {mkdtempSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';

const [exe, shot] = process.argv.slice(2);
const env = {...process.env, PRISM_EDITOR_USER_DATA: mkdtempSync(path.join(tmpdir(), 'prism-packaged-'))};
delete env.PRISM_ENGINE_DIR;  // 저장소의 엔진이 아니라 앱 안의 엔진을 써야 한다
// Playwright는 기본으로 샌드박스를 끈다. 사용자가 켤 때처럼 샌드박스를 켜고 본다
const app = await electron.launch({chromiumSandbox: true, executablePath: path.resolve(exe), env, args: (process.env.PRISM_SMOKE_ARGS ?? '').split(' ').filter(Boolean), timeout: 120_000});
// 앱이 멈춰도 검사는 끝난다
const child = app.process();
setTimeout(() => {console.error('5분 안에 끝나지 않아 앱을 끝냄'); child.kill('SIGKILL'); process.exit(1);}, 300_000).unref();
let failed = null;
try {
  const page = await app.firstWindow();
  page.on('console', (m) => console.log(`[page] ${m.text()}`));
  const names = () => page.evaluate(() => globalThis.prismEditor?.engine.list().map((c) => c.name) ?? []);
  await page.waitForFunction(() => globalThis.prismEditor?.lastStamp?.() != null, null, {timeout: 120_000});
  const count = () => page.evaluate(() => globalThis.prismEditor.engine.call('edit.history').position);
  const before = await count();
  await page.evaluate(() => globalThis.prismEditor.engine.call('scene.create', {name: '포장 검사', shape: 'box'}));
  if (await count() !== before + 1) throw new Error('명령이 기록에 남지 않음');
  await page.evaluate(() => globalThis.prismEditor.engine.call('edit.undo'));
  if (await count() !== before) throw new Error('되돌리기가 안 됨');
  const view = await page.waitForFunction(() => globalThis.prismEditor.engine.list().some((c) => c.name === 'view.frame'), null, {timeout: 60_000})
    .then(() => true, () => false);
  console.log(`명령 ${(await names()).length}개, 3D 뷰 ${view ? '뜸' : '안 뜸'}`);
  // 소프트웨어 GPU(CI)에서도 한 장이 빨리 나오게 빈 도시에 상자 하나만 가볍게 그린다
  if (view) await page.evaluate(() => {
    const e = globalThis.prismEditor.engine;
    e.call('render.quality', {profile: 'web'});
    e.call('city.new', {from: 'empty', size: 200});
    e.call('selection.set', {ids: [e.call('scene.create', {name: '상자', shape: 'box'}).id]});
    e.call('view.frame');
  });
  // 그림이 정말 보이는가: 엔진이 캔버스에 그린 색 수와, 화면 사진에서 3D 뷰 자리의 색 수(16단계)를 잰다
  const colors = (url) => page.evaluate((src) => new Promise((resolve, reject) => {
    const read = (u) => {
      const img = new Image();
      img.onload = () => {
        const t = document.createElement('canvas'); t.width = 64; t.height = 36;
        const g = t.getContext('2d'); g.drawImage(img, 0, 0, 64, 36);
        const d = g.getImageData(0, 0, 64, 36).data, set = new Set();
        for (let i = 0; i < d.length; i += 4) set.add((d[i] >> 4) << 8 | (d[i + 1] >> 4) << 4 | (d[i + 2] >> 4));
        resolve(set.size);
      };
      img.onerror = () => reject(new Error('그림을 읽지 못함'));
      img.src = u;
    };
    if (src) read(src);
    else requestAnimationFrame(() => read(document.getElementById('canvas').toDataURL()));
  }), url);
  let drawn = 0, seen = 0;
  await page.evaluate(() => {globalThis.framesSeen = 0; const f = () => {globalThis.framesSeen++; requestAnimationFrame(f);}; f();});
  const t0 = Date.now();
  for (const until = Date.now() + 180_000; view && seen < 8 && Date.now() < until;) {
    await page.waitForTimeout(1000);
    drawn = await colors(null);
    // 소프트웨어 GPU에서는 사진 한 장에 30초쯤 걸린다. 짧게 끊으면 매번 처음부터라 끝내 못 찍는다
    const pic = await page.screenshot({clip: await page.locator('#canvas').boundingBox(), timeout: 90_000}).catch(() => null);
    if (pic) seen = await colors(`data:image/png;base64,${pic.toString('base64')}`);
  }
  console.log(`3D 뷰 색 수: 캔버스 ${drawn}, 화면 ${seen} (${Date.now() - t0} ms, 프레임 ${await page.evaluate(() => globalThis.framesSeen)}장)`);
  if (shot) await page.screenshot({path: shot, timeout: 90_000}).catch((e) => console.log(`사진을 못 찍음: ${e.message.split('\n')[0]}`));
  if (!view) throw new Error('3D 뷰가 뜨지 않음');
  if (seen < 8) throw new Error('3D 뷰에 그림이 보이지 않음');
} catch (e) {
  failed = e;
}
// 창 닫기가 늦으면 기다리지 않는다
await Promise.race([app.close().catch(() => {}), new Promise((r) => setTimeout(r, 15_000))]);
if (child.exitCode === null) child.kill('SIGKILL');
if (failed) {
  console.error(failed);
  process.exit(1);
}
console.log('포장한 앱 확인 완료');
process.exit(0);
