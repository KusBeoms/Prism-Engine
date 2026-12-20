// npm run serve:web -- [엔진 폴더] [포트]: 브라우저 판을 http://127.0.0.1:포트/ 에 띄운다.
// 엔진 폴더는 웹 빌드의 build/web/engine/apps/viewer(PRISM_ENGINE_DIR로도 줄 수 있다).
import * as path from 'node:path';
import {startWebServer} from './web-server.js';

const root = path.resolve(__dirname, '..', '..');
const engineDir = path.resolve(process.argv[2] ?? process.env.PRISM_ENGINE_DIR ?? path.join(root, '..', 'build', 'web', 'engine', 'apps', 'viewer'));
const port = Number(process.argv[3] ?? 8040);
startWebServer(path.join(root, 'dist', 'app'), engineDir, port).then((s) => {
  console.log(`Prism 에디터 브라우저 판: ${s.url}  (엔진: ${engineDir})`);
  console.log('WebGPU가 켜진 크롬에서 여세요. MCP를 잇으려면 주소 끝에 ?mcpToken=…&mcpPort=7357');
});
