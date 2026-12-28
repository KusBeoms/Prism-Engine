// 웹 뷰어를 헤드리스 Chrome의 WebGPU로 열어 본다.
//   node engine/tests/web/run_viewer_check.mjs <뷰어 빌드 폴더> [그림 접두사]
// 1) ?check로 열어 30프레임 뒤 C++가 읽은 마지막 그림을 본다(prism_check_result): 3D 뷰의 도시, 에디터 패널, 한글 글꼴.
// 2) 화면(캔버스) 스크린샷에 도시가 보이는지 본다: 캔버스 표시가 실제로 되는지.
// 3) 에디터의 TS 명령 등록부에 C++ 명령을 올리고(editor/native-bridge.ts), MCP 도구 호출(editor/mcp-bridge.ts)로
//    카메라를 바꾼다. 그림이 바뀌고, 되돌리기로 카메라가 돌아오는지 본다.
// 종료 코드: 0 통과, 1 실패, 2 브라우저에 WebGPU가 없음.
import {createServer} from 'node:http';
import {readFile, writeFile} from 'node:fs/promises';
import {extname, join, normalize, dirname} from 'node:path';
import {fileURLToPath} from 'node:url';
import {inflateSync} from 'node:zlib';
import {build} from 'esbuild';
import {chromium} from 'playwright';

const root = process.argv[2];
const pngPrefix = process.argv[3];
if (!root) {
  console.error('사용법: node run_viewer_check.mjs <뷰어 빌드 폴더> [그림 접두사]');
  process.exit(1);
}
const here = dirname(fileURLToPath(import.meta.url));
const SKY = [115, 153, 217];  // city_renderer.hpp kSkyClear(0.45, 0.60, 0.85)

// 8비트 RGB/RGBA, 비월 없는 PNG만 푼다(Chrome 스크린샷이 이렇다).
function decodePng(buf) {
  let p = 8, width = 0, height = 0, channels = 0;
  const idat = [];
  while (p < buf.length) {
    const len = buf.readUInt32BE(p), type = buf.toString('latin1', p + 4, p + 8), data = buf.subarray(p + 8, p + 8 + len);
    if (type === 'IHDR') {
      width = data.readUInt32BE(0); height = data.readUInt32BE(4);
      if (data[8] !== 8 || data[12] !== 0) throw new Error('8비트 비월 없는 PNG만 푼다');
      channels = {2: 3, 6: 4}[data[9]];
      if (!channels) throw new Error(`PNG 색 형식 ${data[9]}`);
    } else if (type === 'IDAT') idat.push(data);
    else if (type === 'IEND') break;
    p += 12 + len;
  }
  const raw = inflateSync(Buffer.concat(idat)), stride = width * channels, out = Buffer.alloc(width * height * 4);
  const prev = Buffer.alloc(stride), cur = Buffer.alloc(stride);
  for (let y = 0; y < height; y++) {
    const f = raw[y * (stride + 1)], line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));
    for (let i = 0; i < stride; i++) {
      const a = i >= channels ? cur[i - channels] : 0, b = prev[i], c = i >= channels ? prev[i - channels] : 0;
      let v = line[i];
      if (f === 1) v += a;
      else if (f === 2) v += b;
      else if (f === 3) v += (a + b) >> 1;
      else if (f === 4) {
        const pa = Math.abs(b - c), pb = Math.abs(a - c), pc = Math.abs(a + b - 2 * c);
        v += pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
      }
      cur[i] = v & 255;
    }
    for (let x = 0; x < width; x++)
      for (let k = 0; k < 4; k++) out[(y * width + x) * 4 + k] = k < channels ? cur[x * channels + k] : 255;
    cur.copy(prev);
  }
  return {width, height, rgba: out};
}

const covered = (img) => {
  let n = 0;
  for (let i = 0; i < img.rgba.length; i += 4)
    if (Math.abs(img.rgba[i] - SKY[0]) > 3 || Math.abs(img.rgba[i + 1] - SKY[1]) > 3 || Math.abs(img.rgba[i + 2] - SKY[2]) > 3) n++;
  return Math.round((n * 100) / (img.width * img.height));
};
const differs = (a, b) => {
  let n = 0;
  for (let i = 0; i < a.rgba.length; i += 4)
    if (Math.abs(a.rgba[i] - b.rgba[i]) + Math.abs(a.rgba[i + 1] - b.rgba[i + 1]) + Math.abs(a.rgba[i + 2] - b.rgba[i + 2]) > 24) n++;
  return Math.round((n * 100) / (a.width * a.height));
};

// 선택 테두리(shaders/outline.wgsl)의 색인 화소로 선을 센다: 안 골랐을 때(off)에는 없던 것만.
// 볼록한 상자의 둘레는 가로줄마다 많아야 두 번 지난다. 안쪽 모서리까지 그리면 세 번 이상 지난다.
const outlineRows = (off, on) => {
  const line = (img, i) => Math.abs(img.rgba[i] - 255) < 14 && Math.abs(img.rgba[i + 1] - 205) < 14 && Math.abs(img.rgba[i + 2] - 120) < 20;
  let pixels = 0;
  let rows = 0;
  let outer = 0;
  for (let y = 0; y < on.height; y++) {
    let runs = 0;
    let gap = 9;
    for (let x = 0; x < on.width; x++) {
      const i = (y * on.width + x) * 4;
      if (line(on, i) && !line(off, i)) {
        pixels++;
        if (gap > 2) runs++;
        gap = 0;
      } else gap++;
    }
    if (runs) rows++;
    if (runs === 1 || runs === 2) outer++;
  }
  return {pixels, rows, outer};
};

const bundle = await build({
  entryPoints: [join(here, 'viewer_bridge_entry.ts')],
  bundle: true, format: 'iife', globalName: 'PrismBridge', write: false, target: 'es2022', logLevel: 'error',
});
const bridgeJs = bundle.outputFiles[0].text;

const types = {'.html': 'text/html', '.js': 'text/javascript', '.wasm': 'application/wasm'};
const server = createServer(async (req, res) => {
  const path = normalize(decodeURIComponent(new URL(req.url, 'http://x').pathname)).replace(/^([/\\])+/, '');
  if (path.includes('..')) return res.writeHead(400).end();
  try {
    const body = await readFile(join(root, path || 'index.html'));
    res.writeHead(200, {'content-type': types[extname(path)] ?? 'application/octet-stream'}).end(body);
  } catch {
    res.writeHead(404).end();
  }
});
await new Promise((ok) => server.listen(0, '127.0.0.1', ok));
const url = `http://127.0.0.1:${server.address().port}/index.html?check`;

const browser = await chromium.launch({
  channel: 'chromium',
  args: ['--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-vulkan=swiftshader',
    '--use-webgpu-adapter=swiftshader', '--use-angle=swiftshader', '--disable-vulkan-surface'],
});
const failures = [];
const expect = (cond, what) => {
  console.log(`${cond ? 'ok  ' : 'FAIL'} ${what}`);
  if (!cond) failures.push(what);
};
let code = 1;
try {
  const page = await browser.newPage({viewport: {width: 1280, height: 800}, deviceScaleFactor: 1});
  page.on('console', (m) => console.log(`[page] ${m.text()}`));
  page.on('pageerror', (e) => console.log(`[page error] ${e.message}`));
  await page.goto(url);
  if (!(await page.evaluate(() => !!navigator.gpu))) {
    console.error('이 브라우저에는 navigator.gpu가 없다');
    code = 2;
  } else {
    await page.waitForFunction(
      () => window.prismModule && window.prismModule.UTF8ToString(window.prismModule._prism_check_result()) !== '',
      null, {timeout: 480_000});  // 소프트웨어 WebGPU 30프레임: CI에서 78~193초로 기계마다 크게 다르고, 240초를 넘긴 적도 있다
    const result = await page.evaluate(() => JSON.parse(window.prismModule.UTF8ToString(window.prismModule._prism_check_result())));
    console.log('C++ 검사 결과:', JSON.stringify(result));
    expect(result.ok, `C++ 검사(30프레임, 도시가 덮은 비율 ${result.coverage}%) ${result.why ?? ''}`);
    expect(result.panel >= 70, `에디터 패널(ImGui)이 도시 위에 그려짐(왼쪽 패널 ${result.panel}%)`);
    expect(!!result.ui_font, `웹 에디터 화면에 한글 글꼴이 들어감(${result.ui_font})`);
    expect(result.width === 1280 && result.height === 800, `캔버스 크기에 맞춰 그림(${result.width}x${result.height})`);
    if (pngPrefix) {
      const bytes = await page.evaluate(() => {
        try {return Array.from(window.prismModule.FS.readFile('/out.png'));} catch {return null;}
      });
      if (bytes) await writeFile(`${pngPrefix}.png`, Buffer.from(bytes));
    }

    // 화면에 실제로 보이는 그림(캔버스 표시)
    // WebGPU 캔버스는 그 프레임 안에서 읽어야 그린 그림이 나온다. 뷰어의 rAF 다음에 도는 rAF 안에서 toDataURL로 읽는다.
    // 페이지 스크린샷은 진단용으로 평균 색만 찍는다(헤드리스 SwiftShader에서는 WebGPU 캔버스가 안 찍힐 수 있다).
    const mean = (img) => {
      const s = [0, 0, 0];
      for (let i = 0; i < img.rgba.length; i += 4) for (let c = 0; c < 3; c++) s[c] += img.rgba[i + c];
      const n = img.width * img.height;
      return s.map((v) => Math.round(v / n)).join(',');
    };
    const shot = async (name) => {
      const url = await page.evaluate(() => new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(() =>
        r(document.getElementById('canvas').toDataURL('image/png'))))));
      const buf = Buffer.from(url.slice(url.indexOf(',') + 1), 'base64');
      if (pngPrefix) await writeFile(`${pngPrefix}-${name}.png`, buf);
      const img = decodePng(buf);
      const page_img = decodePng(await page.locator('#canvas').screenshot());
      console.log(`${name}: 캔버스 ${img.width}x${img.height} 평균색 ${mean(img)}, 페이지 스크린샷 평균색 ${mean(page_img)}`);
      return img;
    };
    const before = await shot('canvas');
    const pct = covered(before);
    expect(pct >= 40, `캔버스 스크린샷에 도시가 보임(${pct}%)`);

    // 에디터 TS 명령 등록부 + MCP 다리로 C++ 명령 부르기
    await page.addScriptTag({content: bridgeJs});
    const mcp = await page.evaluate(() => {
      const {CommandRegistry, registerNativeCommands, wasmCommandApi, toolsOf, handleBridgeMessage} = window.PrismBridge;
      const reg = new CommandRegistry();
      const added = registerNativeCommands(reg, wasmCommandApi(window.prismModule));
      window.prismEditor = {reg, handleBridgeMessage};
      const tools = toolsOf(reg, false).map((t) => t.name);
      const readonlyTools = toolsOf(reg, true).map((t) => t.name);
      const original = reg.execute('viewer.camera.get', {}).result;
      const set = handleBridgeMessage(reg, false, {type: 'call', id: 1, tool: 'viewer_camera_set',
        args: {yaw: (original.yaw + 150) % 360, pitch: 60, distance: 520}});
      const bad = handleBridgeMessage(reg, false, {type: 'call', id: 2, tool: 'viewer_camera_set', args: {pitch: 'high'}});
      return {added, tools, readonlyTools, original, set, bad};
    });
    console.log('C++ 명령:', mcp.added.join(', '));
    expect(mcp.tools.includes('viewer_camera_set') && mcp.tools.includes('viewer_stats'), 'MCP 도구 목록에 C++ 명령이 있음');
    expect(mcp.readonlyTools.includes('viewer_camera_get') && !mcp.readonlyTools.includes('viewer_camera_set'),
      '읽기 전용 표시가 C++ 스키마에서 옮겨짐');
    expect(mcp.set.ok && mcp.set.result.distance === 520 && mcp.set.result.pitch === 60, 'MCP 호출로 카메라를 바꿈');
    expect(!mcp.bad.ok, '잘못된 인자는 오류로 돌아옴');

    const after = await shot('canvas-mcp');
    const changed = differs(before, after);
    expect(changed >= 10, `카메라를 바꾸니 캔버스 그림이 바뀜(${changed}% 픽셀)`);

    const back = await page.evaluate(() => {
      const {reg} = window.prismEditor;
      // MCP 호출은 C++ 에디터 코어의 실행 취소 기록에 AI가 한 일로 남는다
      const hist = reg.execute('edit.history', {limit: 1}).result;
      const undo = reg.undo('editor');
      return {undo, hist, cam: reg.execute('viewer.camera.get', {}).result, stats: reg.execute('viewer.stats', {}).result};
    });
    expect(back.hist?.entries?.[0]?.origin === 'mcp', `C++ 실행 취소 기록에 MCP 호출이 남음(${JSON.stringify(back.hist?.entries?.[0])})`);
    expect(back.undo.ok && Math.abs(back.cam.distance - mcp.original.distance) < 1e-3 &&
      Math.abs(back.cam.yaw - mcp.original.yaw) < 1e-3, '되돌리기로 카메라가 처음 자리로 돌아옴');
    expect(back.stats.backend === 'webgpu' && back.stats.frames > 30, `viewer.stats(${back.stats.frames}프레임, ${back.stats.adapter})`);

    // 고른 부품의 테두리: 보이는 둘레에만 선이 있다
    const picked = await page.evaluate(() => {
      const {reg} = window.prismEditor;
      const box = reg.execute('scene.create', {shape: 'box', name: '테두리', position: [0, 900, 0],
        components: {mesh: {size: [20, 20, 20], color: [0.2, 0.3, 0.6]}}});
      const cam = reg.execute('viewer.camera.set', {target: [0, 900, 0], yaw: 35, pitch: 25, distance: 60});
      const off = reg.execute('selection.set', {ids: []});
      return {ok: box.ok && cam.ok && off.ok, id: box.result?.id};
    });
    const off = await shot('outline-off');
    await page.evaluate((id) => window.prismEditor.reg.execute('selection.set', {ids: [id]}), picked.id);
    const line = outlineRows(off, await shot('outline-on'));
    console.log('선택 테두리:', JSON.stringify(line));
    expect(picked.ok && line.pixels > 200 && line.rows > 50 && line.outer >= line.rows * 0.95,
      `고른 상자의 테두리가 바깥 둘레에만 있음(${line.pixels}화소, 가로줄 ${line.outer}/${line.rows})`);
    code = failures.length ? 1 : 0;
  }
} finally {
  await browser.close();
  server.close();
}
if (failures.length) console.error(`실패 ${failures.length}개`);
process.exit(code);
