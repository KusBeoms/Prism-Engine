// 포장한 앱이 켜지는지: 앱을 띄워 안에 든 엔진으로 명령을 부르고 되돌린다. 3D 뷰(WebGPU)가 떴는지도 본다.
//   node e2e/packaged.mjs <실행 파일> [사진.png]
// PRISM_SMOKE_EXPECT=native|wasm이면 그 엔진으로 켜졌는지도 본다. native면 셰이더 번역기까지 보고, 엔진을 강제로 끝내 하던 작업째 웹 엔진으로 가는지 본다.
import {_electron as electron} from '@playwright/test';
import {execFileSync} from 'node:child_process';
import {existsSync, mkdtempSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';

const [exe, shot] = process.argv.slice(2);
const data = mkdtempSync(path.join(tmpdir(), 'prism-packaged-')), expected = process.env.PRISM_SMOKE_EXPECT;
const env = {...process.env, PRISM_EDITOR_USER_DATA: data, PRISM_HOME: path.join(data, 'prism')};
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
  const kind = () => page.evaluate(() => globalThis.prismEditor?.engine.kind).catch(() => null);
  const label = () => page.locator('.pr-status-engine').textContent();
  const log = () => page.evaluate(() => JSON.stringify(globalThis.prismEditor.engine.call('log.list', {limit: 20})));
  console.log(`엔진: ${await kind()} (${await label()})`);
  if (expected && await kind() !== expected) throw new Error(`${expected} 엔진이어야 하는데 ${await kind()}: ${await log()}`);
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
  // 터미널: 앱에 든 node-pty로 셸이 뜨고 글이 오간다
  const said = await page.evaluate(() => new Promise((resolve, reject) => {
    const t = globalThis.prismHost.terminal;
    let out = '', id = 0;
    setTimeout(() => reject(new Error(`셸이 답하지 않음: ${out.slice(-300)}`)), 30_000);
    t.onData((_id, text) => {
      out += text;
      if (/=42=/.test(out)) {t.close(id); resolve(true);}
    });
    t.open(80, 24).then((r) => {
      id = r.id;
      t.write(id, navigator.platform.startsWith('Win') ? 'echo =4^2=\r' : 'echo "=$((6*7))="\r');
    }, reject);
  }));
  console.log(`터미널: ${said ? '셸이 답함' : ''}`);
  // 도움말이 알려 주는 MCP 서버가 정말 그 자리에 있는가
  const server = /node "([^"]+)"/.exec(await page.evaluate(() => globalThis.prismHost.mcp.add[0].command))[1];
  if (!existsSync(server)) throw new Error(`MCP 서버가 없음: ${server}`);
  execFileSync(process.execPath, ['--check', server]);
  console.log(`MCP 서버: ${server}`);
  if (seen < 8) throw new Error('3D 뷰에 그림이 보이지 않음');
  if (expected === 'native') {
    console.log(`그리는 장치: ${await page.evaluate(() => JSON.stringify(globalThis.prismEditor.engine.call('viewer.stats')))}`);
    // 셰이더 고쳐 보기: 앱에 함께 넣은 naga로 다시 컴파일된다
    const compiled = await page.evaluate(() => {
      const e = globalThis.prismEditor.engine, src = e.call('shader.source', {name: 'mesh'}).source;
      e.call('shader.write', {name: 'mesh', source: `${src}\n// 포장 검사\n`});
      const {status, error, revision} = e.call('shader.source', {name: 'mesh'});
      return JSON.stringify({status, error, revision});
    });
    console.log(`셰이더 고쳐 보기: ${compiled.slice(0, 300)}`);
    if (/"status":"error"/.test(compiled) || !/"revision":[1-9]/.test(compiled)) throw new Error('셰이더를 다시 컴파일하지 못함');
    // 엔진이 죽으면 하던 작업째 웹 엔진으로
    await page.evaluate(() => globalThis.prismEditor.engine.call('scene.create', {name: '살아남을 상자', shape: 'box'}));
    await page.waitForTimeout(8000);  // 느린 러너에서도 적어 둘 틈
    if (process.platform === 'win32') execFileSync('taskkill', ['/F', '/IM', 'prism_editor_host.exe']);
    else execFileSync('pkill', process.env.CI ? ['-9', '-f', 'host/prism_editor_host'] : ['-9', '-P', String(child.pid), '-f', 'prism_editor_host']);  // 사람의 컴퓨터에서는 이 앱이 띄운 것만
    for (const until = Date.now() + 120_000; await kind() !== 'wasm' || !/웹/.test(await label().catch(() => ''));) {
      if (Date.now() > until) throw new Error('엔진이 죽은 뒤 웹 엔진으로 가지 않음');
      await page.waitForTimeout(500);
    }
    const tree = await page.evaluate(() => JSON.stringify(globalThis.prismEditor.engine.call('scene.tree')));
    if (!tree.includes('살아남을 상자')) throw new Error(`하던 작업이 사라짐: ${await log()}`);
    console.log('엔진을 강제로 끝낸 뒤: 하던 작업째 웹 엔진으로 옮김');
  }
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
