// 웹 검사 앱(삼각형, 장면 등)을 헤드리스 Chrome의 WebGPU로 돌린다.
//   node engine/tests/web/run_web_check.mjs <index.html이 있는 빌드 폴더> [그림.png]
// 앱은 prism_check_result()로 JSON({ok, why, ...})을 내고 그림을 MEMFS의 /out.png에 쓴다
// (engine/apps/common/CMakeLists.txt의 prism_web_check_app).
// 종료 코드: 0 통과, 1 그림이 틀림·오류, 2 브라우저에 WebGPU가 없음.
// CI에는 GPU가 없어서 SwiftShader(소프트웨어 Vulkan)로 WebGPU를 돌린다. 그림 확인용이고 성능 측정이 아니다.
import {createServer} from 'node:http';
import {readFile, writeFile} from 'node:fs/promises';
import {extname, join, normalize} from 'node:path';
import {chromium} from 'playwright';

const root = process.argv[2];
const pngOut = process.argv[3];
if (!root) {
  console.error('사용법: node run_web_check.mjs <빌드 폴더> [그림.png]');
  process.exit(1);
}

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
const url = `http://127.0.0.1:${server.address().port}/index.html`;

const browser = await chromium.launch({
  channel: 'chromium',  // 새 헤드리스(전체 Chrome). 헤드리스 셸에는 WebGPU가 없을 수 있다.
  args: [
    '--enable-unsafe-webgpu',
    '--enable-features=Vulkan',
    '--use-vulkan=swiftshader',
    '--use-webgpu-adapter=swiftshader',
    '--use-angle=swiftshader',
    '--disable-vulkan-surface',
  ],
});
let code = 1;
try {
  const page = await browser.newPage();
  page.on('console', (m) => console.log(`[page] ${m.text()}`));
  page.on('pageerror', (e) => console.log(`[page error] ${e.message}`));
  await page.goto(url);
  const hasGpu = await page.evaluate(() => !!navigator.gpu);
  if (!hasGpu) {
    console.error('이 브라우저에는 navigator.gpu가 없다');
    code = 2;
  } else {
    await page.waitForFunction(
      () => window.prismModule && window.prismModule.UTF8ToString(window.prismModule._prism_check_result()) !== '',
      null,
      {timeout: 60_000},
    );
    const result = await page.evaluate(() =>
      JSON.parse(window.prismModule.UTF8ToString(window.prismModule._prism_check_result())),
    );
    console.log('결과:', JSON.stringify(result));
    if (pngOut) {
      const bytes = await page.evaluate(() => {
        try {
          return Array.from(window.prismModule.FS.readFile('/out.png'));
        } catch {
          return null;
        }
      });
      if (bytes) await writeFile(pngOut, Buffer.from(bytes));
    }
    code = result.ok ? 0 : 1;
    if (!result.ok) console.error('실패:', result.why);
  }
} finally {
  await browser.close();
  server.close();
}
process.exit(code);
