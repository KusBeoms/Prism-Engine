// 자동 업데이트를 진짜 설치 파일로: 이 컴퓨터 안의 가짜 릴리즈가 같은 설치 파일을 9.9.9로 내주면,
// 설치된 앱이 받아 확인하고, 단추를 누르면 바꿔 끼우고 다시 켜지는지 본다.
//   node e2e/update.mjs <설치된 실행 파일(AppImage면 그 파일)> <설치 파일>
import {_electron as electron} from '@playwright/test';
import {execFileSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {createReadStream, existsSync, mkdtempSync, readFileSync, statSync, writeFileSync} from 'node:fs';
import http from 'node:http';
import {tmpdir} from 'node:os';
import * as path from 'node:path';

const [exe, installer] = process.argv.slice(2).map((p) => path.resolve(p));
const name = path.basename(installer).replace(/_v[\d.]+_/, '_v9.9.9_');
const digest = `sha256:${createHash('sha256').update(readFileSync(installer)).digest('hex')}`;
let feeds = 0, downloads = 0;
const server = http.createServer((req, res) => {
  if (req.url === '/releases') {
    ++feeds;
    res.setHeader('content-type', 'application/json');
    return res.end(JSON.stringify([{tag_name: 'v9.9.9', assets: [{name, size: statSync(installer).size, digest, browser_download_url: `${origin}/${name}`}]}]));
  }
  ++downloads;
  createReadStream(installer).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const origin = `http://127.0.0.1:${server.address().port}`;

const isAppImage = exe.endsWith('.AppImage');
// 바뀌었는지: 맥은 앱 안에 둔 표시가 사라지고, 나머지는 파일이 새로 만들어진다
const marker = process.platform === 'darwin' ? path.resolve(exe, '../../../표시') : null;
if (marker) writeFileSync(marker, '옛 앱');
const stamp = () => statSync(exe, {bigint: true}).ino + ':' + statSync(exe, {bigint: true}).ctimeNs;
const before = stamp();
const swapped = () => marker ? existsSync(exe) && !existsSync(marker) : existsSync(exe) && stamp() !== before;
const find = isAppImage ? 'prism-engine' : path.basename(exe);
const running = () => {
  try {
    return process.platform === 'win32' ? execFileSync('tasklist', ['/FI', `IMAGENAME eq ${find}`]).toString().includes(find)
      : execFileSync('pgrep', ['-f', find]).toString().trim() !== '';
  } catch {
    return false;
  }
};
// 리눅스 pkill은 이 검사도 끈다: 인자에 든 .AppImage 이름이 아니라 앱이 풀린 폴더로 찾는다
const stop = () => {
  try {
    if (process.platform === 'win32') execFileSync('taskkill', ['/F', '/T', '/IM', find], {stdio: 'ignore'});
    else execFileSync('pkill', ['-9', '-f', isAppImage ? '(appimage_extracted|\\.mount_)' : exe], {stdio: 'ignore'});
  } catch { /* 이미 꺼짐 */ }
};
const until = async (what, ok, ms) => {
  for (const end = Date.now() + ms; Date.now() < end; await new Promise((r) => setTimeout(r, 500))) if (ok()) return console.log(`✓ ${what}`);
  throw new Error(`${what}: ${ms / 1000}초 안에 되지 않음`);
};

const env = {...process.env, PRISM_UPDATE_FEED: `${origin}/releases`, PRISM_EDITOR_USER_DATA: mkdtempSync(path.join(tmpdir(), 'prism-update-'))};
delete env.PRISM_ENGINE_DIR;
let failed = null;
try {
  const app = await electron.launch({chromiumSandbox: true, executablePath: exe, env, args: (process.env.PRISM_SMOKE_ARGS ?? '').split(' ').filter(Boolean), timeout: 120_000});
  app.process().stderr?.on('data', (d) => /업데이트/.test(String(d)) && console.log(String(d).trim()));
  const page = await app.firstWindow();
  const button = page.locator('.pr-update');
  await button.waitFor({state: 'visible', timeout: 120_000});
  console.log('✓ 새 버전을 받아 둠:', await button.textContent());
  if (!/9\.9\.9로 다시 시작/.test(await button.textContent())) throw new Error(await button.getAttribute('title'));
  if (downloads !== 1) throw new Error(`내려받기 ${downloads}번`);
  // 사진은 참고용이다. GPU 없는 러너에서 늦으면 건너뛴다
  if (process.argv[4]) await page.screenshot({path: process.argv[4], timeout: 20_000}).catch(() => console.log('사진을 못 찍음'));
  await page.waitForFunction(() => globalThis.prismEditor?.lastStamp?.() != null, null, {timeout: 120_000});
  const seen = feeds;
  await button.click({noWaitAfter: true}).catch(() => {});
  await until('앱이 바뀜', swapped, 120_000);
  // 다시 켜진 앱은 5초 뒤 릴리즈를 다시 본다. 윈도우는 설치 파일이 켜서 검사용 주소가 이어지지 않으므로 떠 있는지만 본다
  await until('다시 켜짐', process.platform === 'win32' ? running : () => feeds > seen, 120_000);
} catch (e) {
  failed = e;
}
stop();
server.close();
if (failed) console.error(failed);
process.exit(failed ? 1 : 0);
