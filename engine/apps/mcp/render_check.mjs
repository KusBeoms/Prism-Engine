// prism_mcp --render 검사: AI처럼 stdio로 붙어 노드를 만들고 카메라를 맞춘 뒤 view_screenshot이
// MCP 그림(image, PNG)을 돌려주는지 본다. Vulkan 장치가 없어 화면 없이 돌면 건너뛴다(종료 코드 2).
//   node render_check.mjs <prism_mcp 경로> <그림 저장 경로>
import {spawn} from 'node:child_process';
import {createInterface} from 'node:readline';

const [exe, out] = process.argv.slice(2);
const p = spawn(exe, ['--render'], {stdio: ['pipe', 'pipe', 'inherit']});
const waiting = new Map();
createInterface({input: p.stdout}).on('line', (l) => {
  const m = JSON.parse(l);
  waiting.get(m.id)?.(m);
});
let seq = 0;
const rpc = (method, params = {}) => new Promise((resolve) => {
  const id = ++seq;
  waiting.set(id, resolve);
  p.stdin.write(JSON.stringify({jsonrpc: '2.0', id, method, params}) + '\n');
});
const call = async (name, args = {}) => (await rpc('tools/call', {name, arguments: args})).result;
const fail = (why) => {console.error(why); p.kill(); process.exit(1);};

await rpc('initialize', {protocolVersion: '2025-06-18', capabilities: {}, clientInfo: {name: 'render_check', version: '1'}});
const tools = (await rpc('tools/list')).result.tools.map((t) => t.name);
if (!tools.includes('view_screenshot')) {
  console.log('Vulkan 장치가 없어 화면 없이 돈다 (건너뜀)');
  p.kill();
  process.exit(2);
}
for (const t of ['view_goto', 'view_frame', 'view_elements_selection', 'view_screenshot_get']) if (!tools.includes(t)) fail(`도구 없음: ${t}`);
if ((await call('scene_create', {name: '상자', shape: 'box'})).isError) fail('scene_create 실패');
if ((await call('view_frame')).isError) fail('view_frame 실패');
const shot = await call('view_screenshot', {width: 320, height: 200, path: out});
if (shot.isError) fail(`view_screenshot 실패: ${JSON.stringify(shot.content)}`);
const img = shot.content.find((c) => c.type === 'image');
if (!img || img.mimeType !== 'image/png') fail(`그림이 아님: ${JSON.stringify(shot.content).slice(0, 200)}`);
const bytes = Buffer.from(img.data, 'base64');
if (bytes.subarray(1, 4).toString() !== 'PNG' || bytes.length < 2000) fail(`PNG가 아님 (${bytes.length}바이트)`);
console.log(`view_screenshot 그림 ${bytes.length}바이트`);
p.stdin.end();
p.on('exit', () => process.exit(0));
