#!/usr/bin/env node
// 게임 플레이어(prism_app)를 이 컴퓨터의 운영체제용으로 빌드해, 에디터가 내보내기에 쓰는 폴더로 묶는다.
//   node tools/build-player.mjs [--arch arm64|x64] [--out editor-app/players] [-j N] [--configure "-D… -D…"]
// 결과: <out>/<대상>/{player.json, 실행 파일, licenses/…}. 대상은 mac-arm64, mac-x64, win-x64, linux-x64.
//   player.json에 파일마다 크기와 SHA-256을 적는다. 에디터는 내보낼 때 다시 재어 깨진 플레이어를 쓰지 않는다.
// 필요한 것: CMake, Ninja(윈도우는 MSVC), naga. 윈도우·리눅스는 Vulkan 헤더와 로더, 리눅스는 libwebkit2gtk-4.1-dev.
import {execFileSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {chmodSync, copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync} from 'node:fs';
import {homedir} from 'node:os';
import {dirname, join, relative, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const opt = (name, fallback) => {
  const i = process.argv.indexOf(name);
  return i > 0 ? process.argv[i + 1] : fallback;
};
const os = {darwin: 'mac', win32: 'win', linux: 'linux'}[process.platform];
const arch = opt('--arch', process.arch);
const target = `${os}-${arch}`;
if (!['mac-arm64', 'mac-x64', 'win-x64', 'linux-x64'].includes(target)) throw new Error(`만들 수 없는 대상: ${target}`);
const out = join(resolve(opt('--out', join(root, 'editor-app/players'))), target);
const build = join(root, 'build', `player-${target}`);
const run = (cmd, args) => execFileSync(cmd, args, {stdio: 'inherit', cwd: root});

const flags = ['-S', root, '-B', build, '-DPRISM_PLAYER=ON', '-DCMAKE_BUILD_TYPE=Release'];
if (os === 'mac') flags.push('-G', 'Ninja', `-DCMAKE_OSX_ARCHITECTURES=${arch === 'x64' ? 'x86_64' : 'arm64'}`, '-DCMAKE_OSX_DEPLOYMENT_TARGET=13.3');
else if (os === 'linux') flags.push('-G', 'Ninja', '-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc');
else flags.push('-A', 'x64');
run('cmake', [...flags, ...opt('--configure', '').split(' ').filter(Boolean)]);
run('cmake', ['--build', build, '--config', 'Release', '--target', 'prism_app', '--parallel', opt('-j', '4')]);

const made = join(build, 'engine/apps/app', os === 'win' ? 'Release' : '');
const files = os === 'win' ? ['prism_app.exe'] : os === 'mac' ? ['prism_app'] : ['prism_app', 'prism_webview.so'];
rmSync(out, {recursive: true, force: true});
mkdirSync(join(out, 'licenses'), {recursive: true});
for (const f of files) {
  copyFileSync(join(made, f), join(out, f));
  chmodSync(join(out, f), 0o755);
  if (os !== 'win') execFileSync('strip', [os === 'mac' ? '-x' : '--strip-unneeded', join(out, f)]);
}
// 라이선스: 플레이어 안에 들어간 것 모두
const cache = readFileSync(join(build, 'CMakeCache.txt'), 'utf8');
/** 내려받은 소스 폴더 (FETCHCONTENT_SOURCE_DIR_…로 바꿨으면 그 자리) */
const source = (name) => cache.match(new RegExp(`^FETCHCONTENT_SOURCE_DIR_${name.toUpperCase()}:\\w+=(.+)$`, 'm'))?.[1] ?? join(build, '_deps', `${name}-src`);
const notice = (name, from) => {
  if (!existsSync(from)) throw new Error(`라이선스 파일이 없음: ${from}`);
  copyFileSync(from, join(out, 'licenses', `${name}.txt`));
};
notice('Prism Engine', join(root, 'LICENSE'));
notice('SDL3', join(source('sdl3'), 'LICENSE.txt'));
for (const f of readdirSync(join(root, 'engine/third_party_notices'))) notice(f.replace(/\.(txt|md)$/, ''), join(root, 'engine/third_party_notices', f));
if (os === 'win') notice('Microsoft WebView2 SDK', join(source('prism_webview2'), 'LICENSE.txt'));

// 빌드한 사람의 폴더 이름이 남지 않았는지
const list = (dir) => readdirSync(dir, {withFileTypes: true}).flatMap((e) => (e.isDirectory() ? list(join(dir, e.name)) : [join(dir, e.name)]));
for (const f of list(out)) {
  const bytes = readFileSync(f);
  for (const text of [homedir(), root]) {
    if (text.length > 3 && (bytes.includes(text) || bytes.includes(Buffer.from(text, 'utf16le')))) throw new Error(`${relative(out, f)}에 이 컴퓨터의 경로가 들어 있음: ${text}`);
  }
}
const version = JSON.parse(readFileSync(join(root, 'editor-app/package.json'), 'utf8')).version;
const entries = list(out).map((f) => ({
  path: relative(out, f).replaceAll('\\', '/'), size: statSync(f).size, sha256: createHash('sha256').update(readFileSync(f)).digest('hex'),
}));
writeFileSync(join(out, 'player.json'), JSON.stringify({format: 1, target, version, files: entries}, null, 1) + '\n');
console.log(`${target}: ${(entries.reduce((n, e) => n + e.size, 0) / 1e6).toFixed(1)}MB → ${out}`);
