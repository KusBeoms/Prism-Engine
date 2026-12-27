// 내보낸 게임을 켜 본다. CI(native.yml·release.yml)와 손으로 하는 검사가 같이 쓴다.
//   node e2e/exported.mjs web <내보낸 폴더> <사진.png>     정적 서버로 띄워 크롬에서 시작 단추까지 누른다
//   node e2e/exported.mjs app <실행 파일> <사진.png> [--ui] [--frames=120]  그 프레임만큼씩 두 번 돌리고 보고서를 본다. --ui는 2D 화면이 말을 걸어야 통과
// 웹: PRISM_WEBGPU_SWIFTSHADER=1이면 소프트웨어 WebGPU로 돈다.
import {spawn} from 'node:child_process';
import {createReadStream, existsSync, mkdtempSync, readFileSync, rmSync, statSync} from 'node:fs';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {startRelay} from '../../net/relay.mjs';

const [kind, where, shot, ...flags] = process.argv.slice(2);
if (!['web', 'app'].includes(kind) || !where || !shot) throw new Error('쓰는 법: node e2e/exported.mjs web|app <자리> <사진.png>');
const fail = (why) => {
  console.error(`실패: ${why}`);
  process.exit(1);
};

// 온라인: 시험 게임은 켜지면 방을 만든다(tools/sample-game). 손님으로 들어가 말을 걸고, 답과 나눈 노드가 오는지 본다
const relay = await startRelay({port: 17777});
const seen = {pong: false, node: false};
let guest = null;
const looking = setInterval(() => {
  const code = [...relay.rooms.keys()][0];
  if (guest || !code) return;
  guest = new WebSocket('ws://localhost:17777');
  guest.onopen = () => guest.send(JSON.stringify({join: code}));
  guest.onmessage = ({data}) => {
    if (data.startsWith('{"room"')) guest.send('0 ["e","ping","안녕"]');
    if (data.includes('pong') && data.includes('안녕')) seen.pong = true;
    if (data.includes('"hello":"prism"')) seen.node = true;
  };
  guest.onclose = () => {guest = null;};
  guest.onerror = () => {};
}, 50);
const online = () => {
  if (!seen.pong || !seen.node) fail(`온라인: 게임이 연 방에서 ${JSON.stringify(seen)}`);
  return '온라인 됨';
};

if (kind === 'app') {
  const home = mkdtempSync(path.join(tmpdir(), 'prism-game-')), report = path.join(home, 'report.json');
  process.on('exit', () => {
    try {
      rmSync(home, {recursive: true, force: true, maxRetries: 5});
    } catch {}  // 웹뷰가 아직 쥐고 있으면 둔다 (윈도우)
  });
  // 두 번 켠다: 첫 번이 남긴 것 때문에 두 번째에 경고가 나오면 안 된다
  let j;
  const frames = flags.find((f) => f.startsWith('--frames='))?.slice(9) ?? '120';
  const run = (file, args, opts) => new Promise((ok, no) => {
    const p = spawn(file, args, opts);
    p.on('error', no);
    p.on('exit', (status, signal) => ok({status, signal}));
  });
  for (const turn of [1, 2]) {
    rmSync(report, {force: true});
    seen.pong = seen.node = false;
    const r = await run(path.resolve(where), ['--frames', frames, '--png', path.resolve(shot), '--report', report, ...(flags.includes('--ui') ? ['--expect-ui'] : [])],
      {stdio: 'inherit', timeout: 600_000, env: {...process.env, PRISM_GAME_HOME: home}});
    if (r.status !== 0 || !existsSync(report)) fail(`${turn}번째: 끝난 코드 ${r.status ?? r.signal}`);
    j = JSON.parse(readFileSync(report, 'utf8'));
    if (j.problems.length || !j.play.active) fail(`${turn}번째: ${JSON.stringify(j.problems)}`);
    if (existsSync(path.join(home, 'recovery'))) fail(`${turn}번째: 게임이 에디터 복구 파일을 남김`);
    online();
  }
  console.log(`통과: ${j.name}, ${j.backend} ${j.adapter}, 하드웨어 광선 ${j.render.rt.hardware ? '켜짐' : '없음'}, 프레임 ${j.frame_ms.median.toFixed(1)}ms, 2D 화면 ${j.page_messages ? '됨' : '안 됨'}, ${online()}`);
} else {
  const {chromium} = await import('@playwright/test');
  const types = {'.html': 'text/html; charset=utf-8', '.js': 'text/javascript', '.css': 'text/css', '.json': 'application/json', '.wasm': 'application/wasm', '.png': 'image/png'};
  const root = path.resolve(where);
  const server = createServer((req, res) => {
    const p = path.join(root, decodeURIComponent(new URL(req.url, 'http://x').pathname).replace(/\/$/, '/index.html'));
    if (!p.startsWith(root + path.sep) || !existsSync(p) || !statSync(p).isFile()) return void res.writeHead(404).end();
    res.writeHead(200, {'content-type': types[path.extname(p)] ?? 'application/octet-stream', 'content-length': statSync(p).size});
    createReadStream(p).pipe(res);
  });
  await new Promise((r) => {server.listen(0, '127.0.0.1', r);});
  const soft = process.env.PRISM_WEBGPU_SWIFTSHADER === '1';
  const browser = await chromium.launch({channel: 'chromium', args: ['--enable-unsafe-webgpu', ...(soft ? ['--enable-features=Vulkan', '--use-vulkan=swiftshader',
    '--use-webgpu-adapter=swiftshader', '--use-angle=swiftshader', '--disable-vulkan-surface'] : [])]});
  const page = await browser.newPage({viewport: soft ? {width: 640, height: 360} : {width: 1280, height: 720}});
  const errors = [];
  page.on('console', (m) => {if (m.type() === 'error') errors.push(m.text());});
  page.on('pageerror', (e) => errors.push(e.message));
  page.on('response', (r) => {if (r.status() >= 400) errors.push(`${r.status()} ${r.url()}`);});
  try {
    await page.goto(`http://127.0.0.1:${server.address().port}/`);
    await page.locator('#start').waitFor({state: 'visible', timeout: 240_000});
    await page.locator('#start').click();
    await page.waitForFunction(() => globalThis.prismGame.playing, null, {timeout: 60_000});
    await page.waitForTimeout(soft ? 20_000 : 4000);
    const s = await page.evaluate(() => {
      const g = globalThis.prismGame;
      return {mode: g.mode, errors: g.errors, title: document.title, play: g.engine.call('play.state'), rt: g.engine.call('render.info').rt};
    });
    // 사진은 보여 주려는 것이고 검사가 아니다. 소프트웨어 GPU가 느려 못 찍으면 알리고 넘어간다
    await page.screenshot({path: shot, timeout: 90_000}).catch((e) => {
      if (e.name !== 'TimeoutError') throw e;
      console.warn('그림을 못 남김(90초 넘김)');
    });
    console.log(JSON.stringify(s));
    if (!s.play.active || s.errors.length || errors.length) fail([...s.errors, ...errors].join('\n') || '플레이가 돌지 않음');
    console.log(`통과: ${s.title} (${s.mode}), ${online()}`);
  } catch (e) {
    await page.screenshot({path: shot}).catch(() => {});
    fail([e.message, ...errors].join('\n'));
  } finally {
    await browser.close();
    server.close();
  }
}
process.exit(0);  // 중계 서버와 손님을 끝낸다
