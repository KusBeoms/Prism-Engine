#!/usr/bin/env node
// 브라우저 판 벤치마크: 웹 뷰어를 실제 GPU의 WebGPU로 열고 city_bench.py와 같은 도시·보기로 잰다.
//   node tools/bench/web_bench.mjs [--build build/web/engine/apps/viewer] [--sizes 400,1000,2000] [--quality web,high]
//       [--size 1920x1080] [--frames 60] [--out bench-results/web] [--playwright editor-app/node_modules/playwright] [--executable 크롬]
// - 프레임 시간: 수직 동기를 끄고, 프레임을 그리기 시작한 때부터 GPU 일이 끝난 때(onSubmittedWorkDone)까지다. 끝나야 다음 프레임을
//   시작한다. rAF 사이만 재면 크롬이 GPU를 기다리지 않고 앞서가서 실제보다 훨씬 짧게 나온다. cpu는 rAF 콜백 안(메인 스레드) 시간이다.
// - 패스별 GPU 시간(perf.gpu)은 원본에만 남긴다. Metal에서는 패스가 겹쳐 돌아 더하면 프레임 시간보다 크다.
// - 소프트웨어 WebGPU(SwiftShader)면 재지 않고 끝낸다 (종료 코드 2).
// - 메모리: 엔진이 센 GPU 버퍼·그림, WASM 힙, 크롬 프로세스들의 상주 메모리(ps).
import {execFileSync, spawnSync} from 'node:child_process';
import {createServer} from 'node:http';
import {mkdir, mkdtemp, readFile, rm, writeFile} from 'node:fs/promises';
import {createRequire} from 'node:module';
import {loadavg, tmpdir} from 'node:os';
import {dirname, extname, join, normalize, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const here = dirname(fileURLToPath(import.meta.url)), root = resolve(here, '../..');
const opt = {build: join(root, 'build/web/engine/apps/viewer'), sizes: '400,1000,2000', quality: 'web,high', size: '1920x1080',
  frames: '60', out: join(root, 'bench-results/web'), playwright: join(root, 'editor-app/node_modules/playwright'), executable: ''};
for (let i = 2; i < process.argv.length; i += 2) {
  const k = process.argv[i].replace(/^--/, '');
  if (!(k in opt) || process.argv[i + 1] === undefined) {
    console.error(`모르는 인자: ${process.argv[i]}`);
    process.exit(1);
  }
  opt[k] = process.argv[i + 1];
}
const {chromium} = createRequire(import.meta.url)(resolve(opt.playwright));
const [width, height] = opt.size.split('x').map(Number);
const frames = Number(opt.frames);
await mkdir(opt.out, {recursive: true});

const types = {'.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm'};
const server = createServer(async (req, res) => {
  const path = normalize(decodeURIComponent(new URL(req.url, 'http://x').pathname)).replace(/^([/\\])+/, '');
  if (path.includes('..')) return res.writeHead(400).end();
  try {
    const body = await readFile(join(opt.build, path || 'index.html'));
    res.writeHead(200, {'content-type': types[extname(path || 'index.html')] ?? 'application/octet-stream'}).end(body);
  } catch {
    res.writeHead(404).end();
  }
});
await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
const url = `http://127.0.0.1:${server.address().port}/index.html`;

// 이 벤치마크가 띄운 크롬(사용자 폴더로 가른다)의 프로세스별 상주 메모리 MB
function rss(profile) {
  const out = spawnSync('ps', ['-axo', 'rss=,command='], {encoding: 'utf8', maxBuffer: 1 << 26}).stdout ?? '';
  const r = {browser: 0, renderer: 0, gpu: 0, other: 0};
  for (const line of out.split('\n')) {
    if (!line.includes(profile)) continue;
    const kind = /--type=(\S+)/.exec(line)?.[1];
    r[!kind ? 'browser' : kind === 'renderer' ? 'renderer' : kind === 'gpu-process' ? 'gpu' : 'other'] += parseInt(line, 10) / 1024;
  }
  return Object.fromEntries(Object.entries(r).map(([k, v]) => [k, Math.round(v)]));
}

const views = (size) => [
  ['street', {target: [0, 8, 0], yaw: 4, pitch: 3, distance: 60}],
  ['skyline', {target: [0, 60, 0], yaw: 30, pitch: 12, distance: Math.min(900, size * 0.6)}],
  ['aerial', {target: [0, 0, 0], yaw: 30, pitch: 35, distance: Math.min(2500, size)}],
];

async function runCity(size, quality) {
  const city = JSON.parse(execFileSync('python3', ['-c',
    'import sys,json;sys.path.insert(0,sys.argv[1]);import city_gen;print(json.dumps(city_gen.city(int(sys.argv[2]))))', here, String(size)],
  {encoding: 'utf8', maxBuffer: 1 << 28}));
  const profile = await mkdtemp(join(tmpdir(), 'prism-web-bench-'));
  const ctx = await chromium.launchPersistentContext(profile, {
    ...(opt.executable ? {executablePath: opt.executable} : {channel: 'chromium'}),
    viewport: {width, height}, deviceScaleFactor: 1,
    args: ['--enable-unsafe-webgpu', '--disable-gpu-vsync', '--disable-frame-rate-limit', '--enable-precise-memory-info'],
  });
  const row = {size, quality, load_before: loadavg(), views: {}}, log = [];
  let page = null;
  try {
    row.browser = ctx.browser()?.version() ?? '';
    page = await ctx.newPage();
    page.on('pageerror', (e) => console.error(`[page error] ${e.message}`));
    page.on('crash', () => console.error('[page] 탭이 죽음'));
    page.on('console', (m) => log.push(m.text()));
    // rAF 콜백 시간과 콜백 사이 시간을 모은다
    await page.addInitScript(() => {
      for (const k of ['instantiate', 'instantiateStreaming']) {  // WASM 힙 크기를 보려고 메모리를 잡아 둔다
        const f = WebAssembly[k].bind(WebAssembly);
        WebAssembly[k] = async (...a) => {
          const r = await f(...a), e = (r.instance ?? r).exports;
          window.wasmMemory = Object.values(e ?? {}).find((v) => v instanceof WebAssembly.Memory) ?? window.wasmMemory;
          return r;
        };
      }
      const ask = GPUAdapter.prototype.requestDevice;
      GPUAdapter.prototype.requestDevice = async function (...a) {
        const d = await ask.apply(this, a);
        window.bench.queue = d.queue;
        return d;
      };
      const b = (window.bench = {queue: null, frames: 0, frame: [], cpu: [], on: false, step: null});
      const raf = window.requestAnimationFrame.bind(window);
      let idle = Promise.resolve();
      window.requestAnimationFrame = (f) => raf((t) => idle.then(() => {
        b.step?.();
        const on = b.on, t0 = performance.now();
        f(t);
        ++b.frames;
        if (on) b.cpu.push(performance.now() - t0);
        idle = (b.queue?.onSubmittedWorkDone() ?? Promise.resolve()).then(() => { if (on) b.frame.push(performance.now() - t0); });
      }));
    });
    await page.goto(url);
    const adapter = await page.evaluate(async () => {
      const a = await navigator.gpu?.requestAdapter();
      return a && {vendor: a.info.vendor, architecture: a.info.architecture, description: a.info.description,
        fallback: !!(a.info.isFallbackAdapter ?? a.isFallbackAdapter), timestamp: a.features.has('timestamp-query')};
    });
    row.adapter = adapter;
    if (!adapter || adapter.fallback || /swiftshader|llvmpipe/i.test(JSON.stringify(adapter))) {
      console.error('실제 GPU의 WebGPU가 아님:', JSON.stringify(adapter));
      process.exitCode = 2;
      return null;
    }
    // 뷰어는 저장소(IndexedDB)를 다 읽으면 설정을 다시 읽는다. 그 전에 바꾼 설정은 지워지므로 "작업 폴더" 줄을 기다린다
    await page.waitForFunction(() => window.prismModule && window.bench.frames > 0 &&
      document.getElementById('log').textContent.includes('작업 폴더'), null, {timeout: 120_000});
    await page.evaluate(() => {
      const m = window.prismModule;
      window.call = (name, args = {}) => {
        const n = m.stringToNewUTF8(name), a = m.stringToNewUTF8(JSON.stringify(args));
        const r = m._prism_command_call(n, a), s = m.UTF8ToString(r);
        m._free(n); m._free(a);
        m._prism_string_free(r);
        const v = JSON.parse(s);
        if (v.ok === false) throw new Error(`${name}: ${v.error}`);
        return v.result ?? v;
      };
      window.waitFrames = (n) => new Promise((ok) => {
        let left = n;
        window.bench.step = () => { if (--left < 0) { window.bench.step = null; ok(); } };
      });
    });
    const call = (name, args) => page.evaluate(([n, a]) => {
      const t0 = performance.now(), r = window.call(n, a);
      return {ms: performance.now() - t0, r};
    }, [name, args]);
    await call('settings.set', {world_streaming: true, world_hlod: true, culling: true, culling_occlusion: true, budget_warn: false});
    await call('render.quality', {profile: quality});
    await call('render.settings', {sun_elevation: 45, sun_azimuth: 140, auto_exposure: false});
    await call('city.put', {scene: '씬 1', city});
    const info = await call('city.info', {});
    row.build_ms = info.r.ms;  // 도시는 처음 쓰는 곳(명령이나 프레임)에서 만들어지므로 엔진이 잰 시간을 쓴다
    row.buildings = info.r.buildings;
    const hlod = await call('world.hlod.build', {});
    row.hlod_ms = hlod.ms;
    if (!hlod.r.built) throw new Error('합친 메시가 하나도 만들어지지 않음');
    await call('perf.gpu', {});
    const measure = async (label, n, path) => {
      row.views[label] = await page.evaluate(async ([n, path]) => {
        const b = window.bench;
        b.frame = []; b.cpu = []; b.on = true;
        let i = 0;
        if (path) {
          await new Promise((ok) => {
            b.step = () => {
              const k = Math.min(1, i / (n - 1)), [p, q] = path;
              window.call('viewer.camera.set', {...p, target: p.target.map((v, j) => v + (q.target[j] - v) * k)});
              if (++i > n) { b.step = null; ok(); }
            };
          });
        } else await window.waitFrames(n);
        b.on = false;
        const stat = (v) => {
          const s = [...v].sort((x, y) => x - y), at = (q) => +(s[Math.min(s.length - 1, Math.floor(s.length * q))] ?? 0).toFixed(2);
          return {median: at(0.5), p95: at(0.95), max: at(1)};
        };
        const st = window.call('perf.stats'), mem = window.call('perf.memory'), gpu = window.call('perf.gpu');
        return {frame_ms: stat(b.frame), cpu_ms: stat(b.cpu), gpu_ms: gpu.total_ms, passes: gpu.passes, draws: st.draw_calls,
          triangles: Math.floor(st.vertices / 3), device_mb: mem.gpu.device.mb, streaming: st.streaming};
      }, [n, path ?? null]);
    };
    for (const [name, cam] of views(size)) {
      await call('viewer.camera.set', cam);
      await page.evaluate(() => window.waitFrames(60));
      await measure(name, frames);
    }
    // city_bench.py와 같은 낮은 비행 (프레임마다 2 m)과 순간 이동
    const x0 = -Math.min(size * 0.45, 300), x1 = x0 + Math.min(size * 0.9, 600), cam = {yaw: 270, pitch: 12, distance: 80};
    await call('viewer.camera.set', {...cam, target: [x0, 20, 0]});
    await page.evaluate(() => window.waitFrames(60));
    await measure('fly', 300, [{...cam, target: [x0, 20, 0]}, {...cam, target: [x1, 20, 0]}]);
    await call('viewer.camera.set', {target: [size * 0.45, 20, size * 0.45], yaw: 45, pitch: 15, distance: 120});
    await measure('jump', 60);
    row.rss_mb = rss(profile);
    row.canvas = await page.evaluate(() => [document.getElementById('canvas').width, document.getElementById('canvas').height]);
    await page.screenshot({path: join(opt.out, `${size}-${quality}.png`)});
    row.errors = log.filter((l) => /오류|실패|error/i.test(l)).slice(0, 5);
    row.state = 'ok';
  } catch (e) {
    row.state = String(e.message ?? e).split('\n')[0].slice(0, 200);
    row.log = log.slice(-8);
    console.error(row.log.join('\n'));
  } finally {
    row.wasm_mb = await page?.evaluate(() => Math.round((window.wasmMemory?.buffer.byteLength ?? 0) / 1048576)).catch(() => undefined);
    await ctx.close().catch(() => {});
    await rm(profile, {recursive: true, force: true});
  }
  row.load_after = loadavg();
  return row;
}

const rows = [];
for (const size of opt.sizes.split(',').map(Number))
  for (const q of opt.quality.split(',')) {
    const r = await runCity(size, q);
    if (!r) break;
    rows.push(r);
    console.error(`${size} m ${q}: ${r.state}, 부하 ${r.load_before[0].toFixed(1)} → ${r.load_after[0].toFixed(1)}`);
    await writeFile(join(opt.out, 'summary.json'), JSON.stringify({canvas: opt.size, rows}, null, 1));
  }
server.close();
if (rows.length) {
  const a = rows[0].adapter;
  console.log(`크롬 ${rows[0].browser}, WebGPU ${a.vendor} ${a.architecture} ${a.description}, ${opt.size}\n`);
  console.log('| 도시 한 변 | 품질 | 상태 | 생성(초) | GPU 버퍼·그림(MB) | WASM 힙(MB) | 렌더러·GPU 프로세스(MB) |');
  console.log('|---|---|---|---:|---:|---:|---:|');
  for (const r of rows)
    console.log(`| ${r.size} m | ${r.quality} | ${r.state} | ${((r.build_ms ?? 0) / 1000).toFixed(2)} | ${r.views.fly?.device_mb ?? '-'} | ${r.wasm_mb ?? '-'} | ${r.rss_mb ? `${r.rss_mb.renderer} · ${r.rss_mb.gpu}` : '-'} |`);
  console.log('\n| 도시 한 변 | 품질 | 보기 | 프레임 가운데값 | 95% | 최대 | 메인 스레드 | 그리기 | 삼각형 |');
  console.log('|---|---|---|---:|---:|---:|---:|---:|---:|');
  for (const r of rows)
    for (const [n, v] of Object.entries(r.views))
      console.log(`| ${r.size} m | ${r.quality} | ${n} | ${v.frame_ms.median.toFixed(1)} | ${v.frame_ms.p95.toFixed(1)} | ${v.frame_ms.max.toFixed(1)} | ${v.cpu_ms.median.toFixed(1)} | ${v.draws} | ${v.triangles} |`);
}
