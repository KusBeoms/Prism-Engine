#!/usr/bin/env node
// 에디터 앱에 넣을 네이티브 엔진 호스트(prism_editor_host)를 이 컴퓨터의 운영체제용으로 빌드해 한 폴더로 묶는다.
//   node tools/build-host.mjs [--arch arm64|x64] [--out editor-app/host] [-j N] [--configure "-D… -D…"] [--no-naga]
// 결과: <out>/<대상>/{prism_editor_host, naga, (리눅스) ui.ttf, licenses/…}. 대상은 mac-arm64, mac-x64, win-x64, linux-x64.
//   맥은 Metal만, 윈도우·리눅스는 Vulkan(로더는 그래픽 드라이버·배포판이 준다). SDL3와 C++ 런타임은 안에 든다.
//   naga는 셰이더 고쳐 보기가 쓴다. --no-naga로 빼면 그 기능만 안 된다(검사용).
// 필요한 것: CMake, Ninja(윈도우는 MSVC), naga, cargo. 윈도우·리눅스는 Vulkan 헤더와 로더, 리눅스는 fonts-nanum과 SDL3 소스 빌드용 헤더.
import {execFileSync} from 'node:child_process';
import {chmodSync, copyFileSync, existsSync, mkdirSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync} from 'node:fs';
import {homedir} from 'node:os';
import {dirname, join, relative, resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const NAGA_VERSION = '31.0.1';  // ci.yml의 NAGA_VERSION과 같게
const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const opt = (name, fallback) => {
  const i = process.argv.indexOf(name);
  return i > 0 ? process.argv[i + 1] : fallback;
};
const os = {darwin: 'mac', win32: 'win', linux: 'linux'}[process.platform];
const arch = opt('--arch', process.arch);
const target = `${os}-${arch}`;
const triple = {'mac-arm64': 'aarch64-apple-darwin', 'mac-x64': 'x86_64-apple-darwin', 'win-x64': 'x86_64-pc-windows-msvc', 'linux-x64': 'x86_64-unknown-linux-gnu'}[target];
if (!triple) throw new Error(`만들 수 없는 대상: ${target}`);
const out = join(resolve(opt('--out', join(root, 'editor-app/host'))), target);
const build = join(root, 'build', `host-${target}`);
const run = (cmd, args, env = {}) => execFileSync(cmd, args, {stdio: 'inherit', cwd: root, env: {...process.env, ...env}});
const exe = os === 'win' ? '.exe' : '';

const flags = ['-S', root, '-B', build, '-DPRISM_HOST=ON', '-DCMAKE_BUILD_TYPE=Release'];
if (os === 'mac') flags.push('-G', 'Ninja', `-DCMAKE_OSX_ARCHITECTURES=${arch === 'x64' ? 'x86_64' : 'arm64'}`, '-DCMAKE_OSX_DEPLOYMENT_TARGET=13.3');
else if (os === 'linux') flags.push('-G', 'Ninja', '-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc', '-DCMAKE_BUILD_RPATH=$ORIGIN/../..');  // Vulkan 로더가 없는 배포판이면 Electron에 든 것을 쓴다
else flags.push('-A', 'x64');
run('cmake', [...flags, ...opt('--configure', '').split(' ').filter(Boolean)]);
run('cmake', ['--build', build, '--config', 'Release', '--target', 'prism_editor_host', '--parallel', opt('-j', '4')]);

rmSync(out, {recursive: true, force: true});
mkdirSync(join(out, 'licenses'), {recursive: true});
const put = (from, name) => {
  const to = join(out, name);
  copyFileSync(from, to);
  chmodSync(to, 0o755);
  if (os === 'win') return;
  execFileSync('strip', [os === 'mac' ? '-x' : '--strip-unneeded', to]);
  if (os === 'mac') execFileSync('codesign', ['--force', '--sign', '-', to]);  // 개발자 인증서가 없어 임시 서명. 없으면 애플 실리콘에서 켜지지 않는다
};
put(join(build, 'engine/apps/host', os === 'win' ? 'Release' : '', `prism_editor_host${exe}`), `prism_editor_host${exe}`);

// 라이선스: 호스트 안에 들어간 것 가운데 에디터가 아직 싣지 않은 것
const cache = readFileSync(join(build, 'CMakeCache.txt'), 'utf8');
/** 내려받은 소스 폴더 (FETCHCONTENT_SOURCE_DIR_…로 바꿨으면 그 자리) */
const source = (name) => cache.match(new RegExp(`^FETCHCONTENT_SOURCE_DIR_${name.toUpperCase()}:\\w+=(.+)$`, 'm'))?.[1] ?? join(build, '_deps', `${name}-src`);
copyFileSync(join(source('sdl3'), 'LICENSE.txt'), join(out, 'licenses', 'SDL3.txt'));

if (!process.argv.includes('--no-naga')) {
  // 받은 컴퓨터에서 켜지게 여기서 다시 빌드한다. 빌드한 사람의 폴더 이름은 남기지 않는다
  const at = join(root, 'build', `naga-${target}`);
  const cargoHome = process.env.CARGO_HOME ?? join(homedir(), '.cargo');
  run('cargo', ['install', 'naga-cli', '--version', NAGA_VERSION, '--locked', '--target', triple, '--root', at],
    {RUSTFLAGS: [`--remap-path-prefix=${cargoHome}=cargo`, `--remap-path-prefix=${homedir()}=home`, ...(os === 'win' ? ['-Ctarget-feature=+crt-static'] : [])].join(' '),
      ...(os === 'mac' ? {MACOSX_DEPLOYMENT_TARGET: '13.3'} : {})});
  put(join(at, 'bin', `naga${exe}`), `naga${exe}`);
  // naga와 그 안에 든 크레이트의 라이선스를 한 파일로
  const src = join(cargoHome, 'registry/src');
  const crate = readdirSync(src).map((d) => join(src, d, `naga-cli-${NAGA_VERSION}`)).find((d) => existsSync(d));
  if (!crate) throw new Error('naga-cli 소스를 찾지 못함 (cargo registry)');
  const meta = JSON.parse(execFileSync('cargo', ['metadata', '--format-version', '1', '--locked', '--filter-platform', triple, '--manifest-path', join(crate, 'Cargo.toml')],
    {maxBuffer: 1 << 28, stdio: ['ignore', 'pipe', 'inherit']}));
  // 실제로 묶이는 것만: 빌드·시험용 의존성은 뺀다
  const nodes = new Map(meta.resolve.nodes.map((n) => [n.id, n]));
  const used = new Set();
  const visit = (id) => {
    if (used.has(id)) return;
    used.add(id);
    for (const d of nodes.get(id).deps) if (d.dep_kinds.some((k) => k.kind === null)) visit(d.pkg);
  };
  visit(meta.resolve.root);
  const parts = meta.packages.filter((p) => used.has(p.id)).sort((a, b) => a.name.localeCompare(b.name)).map((p) => {
    if (!p.license || /GPL/.test(p.license.replace(/.*\bOR\b.*/, ''))) throw new Error(`확인할 라이선스: ${p.name} ${p.license}`);
    const dir = dirname(p.manifest_path);
    const texts = readdirSync(dir).filter((f) => /^(licen[sc]e|copying|notice|unlicense)/i.test(f) && statSync(join(dir, f)).isFile());
    return `${'='.repeat(70)}\n${p.name} ${p.version}\n라이선스: ${p.license}\n${p.authors.map((a) => a.replace(/\s*<.*>/, '')).join(', ')}\n${p.repository ?? ''}\n\n${texts.map((f) => readFileSync(join(dir, f), 'utf8')).join('\n\n')}`;
  });
  writeFileSync(join(out, 'licenses', 'naga.txt'), `naga ${NAGA_VERSION} (셰이더 고쳐 보기가 쓰는 WGSL 번역기)와 그 안에 든 크레이트\n\n${parts.join('\n\n')}\n`);
}
// 리눅스는 한글 글꼴이 없는 배포판이 많다. 웹 엔진처럼 나눔고딕(OFL, licenses/nanum-gothic-OFL.txt)을 함께 넣는다
if (os === 'linux') copyFileSync('/usr/share/fonts/truetype/nanum/NanumGothic.ttf', join(out, 'ui.ttf'));

// 빌드한 사람의 폴더 이름이 남지 않았는지, 이 컴퓨터에만 있는 라이브러리에 기대지 않는지
const list = (dir) => readdirSync(dir, {withFileTypes: true}).flatMap((e) => (e.isDirectory() ? list(join(dir, e.name)) : [join(dir, e.name)]));
for (const f of list(out)) {
  const bytes = readFileSync(f);
  for (const text of [homedir(), root])
    if (text.length > 3 && (bytes.includes(text) || bytes.includes(Buffer.from(text, 'utf16le')))) throw new Error(`${relative(out, f)}에 이 컴퓨터의 경로가 들어 있음: ${text}`);
}
for (const f of [`prism_editor_host${exe}`, `naga${exe}`].map((n) => join(out, n)).filter((f) => existsSync(f))) {
  if (os === 'mac') {
    const bad = execFileSync('otool', ['-L', f]).toString().split('\n').slice(1).map((l) => l.trim().split(' ')[0]).filter((l) => l && !/^\/(usr\/lib|System\/Library)\//.test(l));
    if (bad.length) throw new Error(`맥에 없는 라이브러리에 기댐: ${bad.join(', ')}`);
  } else if (os === 'linux') {
    const need = execFileSync('objdump', ['-p', f]).toString().match(/(?<=NEEDED\s+)\S+/g) ?? [];
    const bad = need.filter((l) => !/^(libc|libm|libdl|libpthread|librt|libvulkan|libgcc_s|ld-linux-x86-64)\.so/.test(l));
    if (bad.length) throw new Error(`배포판에 없을 수 있는 라이브러리에 기댐: ${bad.join(', ')}`);
  }
}
console.log(`${target}: ${list(out).map((f) => `${relative(out, f)} ${(statSync(f).size / 1e6).toFixed(1)}MB`).join(', ')} → ${out}`);
