// 브라우저 판 시험 서버: 에디터 페이지(dist/app)와 WASM 엔진 폴더(/engine/…)를 한 주소로 낸다.
// Electron 판의 prism://app/ 주소 규칙(resolveAppUrl)을 그대로 써서 두 판이 같은 파일을 같은 경로로 읽는다.
// 127.0.0.1에만 열고, 읽기만 한다(GET·HEAD).
import {createServer, type Server} from 'node:http';
import {createReadStream, existsSync, statSync} from 'node:fs';
import * as path from 'node:path';
import {resolveAppUrl} from './paths.js';

const TYPES: Record<string, string> = {
  '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8', '.json': 'application/json', '.wasm': 'application/wasm', '.map': 'application/json',
  '.png': 'image/png', '.svg': 'image/svg+xml', '.ttf': 'font/ttf', '.woff2': 'font/woff2', '.data': 'application/octet-stream',
};

export interface WebServer {
  url: string;
  close(): Promise<void>;
}

/** appDir: 묶은 페이지 폴더(dist/app). engineDir: prism_viewer.js·.wasm이 있는 폴더. port 0이면 빈 포트 */
export function startWebServer(appDir: string, engineDir: string, port = 0): Promise<WebServer> {
  const server: Server = createServer((req, res) => {
    if (req.method !== 'GET' && req.method !== 'HEAD') {res.writeHead(405).end(); return;}
    const pathname = new URL(req.url ?? '/', 'http://127.0.0.1').pathname;
    const file = resolveAppUrl(`prism://app${pathname}`, appDir, engineDir);
    if (!file || !existsSync(file) || !statSync(file).isFile()) {res.writeHead(404, {'content-type': 'text/plain; charset=utf-8'}).end('없음'); return;}
    res.writeHead(200, {'content-type': TYPES[path.extname(file)] ?? 'application/octet-stream', 'cache-control': 'no-store'});
    if (req.method === 'HEAD') {res.end(); return;}
    createReadStream(file).pipe(res);
  });
  return new Promise((resolve, reject) => {
    server.once('error', reject);
    server.listen(port, '127.0.0.1', () => {
      const a = server.address();
      const p = typeof a === 'object' && a ? a.port : port;
      resolve({url: `http://127.0.0.1:${p}/`, close: () => new Promise((r) => server.close(() => r()))});
    });
  });
}
