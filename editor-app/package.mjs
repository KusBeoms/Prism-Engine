// 앱 포장: dist/(node build.mjs)와 웹 빌드의 WASM 엔진을 Electron 앱 하나로 묶어 zip으로 낸다. 릴리즈 워크플로가 운영체제마다 부른다.
//   node package.mjs [arch…]   지금 운영체제용. arch는 x64, arm64 (비우면 이 컴퓨터). 엔진 폴더는 PRISM_ENGINE_DIR
// 결과: release/PrismEngine_v<버전>_<mac|win|linux>-<arch>.zip
import {packager} from '@electron/packager';
import {execFileSync} from 'node:child_process';
import {cpSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync} from 'node:fs';
import * as path from 'node:path';

const {version} = JSON.parse(readFileSync('package.json', 'utf8'));
const electronVersion = JSON.parse(readFileSync('node_modules/electron/package.json', 'utf8')).version;
const engineDir = path.resolve(process.env.PRISM_ENGINE_DIR ?? '../build/web/engine/apps/viewer');
if (!existsSync(path.join(engineDir, 'prism_viewer.wasm'))) {
  console.error(`엔진이 없습니다: ${engineDir}/prism_viewer.wasm (먼저 웹 빌드)`);
  process.exit(1);
}
const run = (cmd, args, cwd) => execFileSync(cmd, args, {cwd, stdio: 'inherit'});

// 앱에 들어갈 것만 모은 폴더. 페이지와 main은 이미 한 파일로 묶여 있어 node_modules가 필요 없다
const stage = path.resolve('release/stage');
rmSync('release', {recursive: true, force: true});
mkdirSync(path.join(stage, 'engine'), {recursive: true});
mkdirSync(path.join(stage, 'licenses'));
const noMaps = {recursive: true, filter: (f) => !f.endsWith('.map')};
cpSync('dist/app', path.join(stage, 'app/dist/app'), noMaps);
cpSync('dist/main', path.join(stage, 'app/dist/main'), noMaps);
writeFileSync(path.join(stage, 'app/package.json'),
  JSON.stringify({name: 'prism-engine', productName: 'Prism Engine', version, main: 'dist/main/main.cjs', license: 'MIT',
    author: 'Prism Engine'}));  // author: 윈도우 실행 파일 정보에 꼭 있어야 한다
for (const f of readdirSync(engineDir))
  if (/^prism_viewer\.(js|wasm|data)$/.test(f)) cpSync(path.join(engineDir, f), path.join(stage, 'engine', f));

// 라이선스: 엔진이 쓰는 것과, 페이지 묶음에 실제로 들어간 npm 패키지
cpSync('../LICENSE', path.join(stage, 'licenses/prism-engine.txt'));
cpSync('../engine/third_party_notices', path.join(stage, 'licenses'), {recursive: true});
const packages = new Set(JSON.parse(readFileSync('dist/inputs.json', 'utf8'))
  .map((f) => /.*node_modules\/((?:@[^/]+\/)?[^/]+)\//.exec(f)?.[0]).filter(Boolean));
for (const dir of packages) {
  const p = JSON.parse(readFileSync(path.join(dir, 'package.json'), 'utf8'));
  const file = readdirSync(dir).find((f) => /^licen[sc]e/i.test(f));
  const who = typeof p.author === 'string' ? p.author : p.author?.name ?? '';
  writeFileSync(path.join(stage, 'licenses', `${p.name.replace('/', '-')}.txt`),
    `${p.name} ${p.version}\n라이선스: ${p.license}\n${who}\n${p.homepage ?? ''}\n\n${file ? readFileSync(path.join(dir, file), 'utf8') : ''}`);
}

const os = {darwin: 'mac', win32: 'win', linux: 'linux'}[process.platform];
for (const arch of process.argv.length > 2 ? process.argv.slice(2) : [process.arch]) {
  const [dir] = await packager({
    dir: path.join(stage, 'app'), out: 'release', overwrite: true, platform: process.platform, arch, electronVersion, prune: false,
    name: 'Prism Engine', executableName: process.platform === 'linux' ? 'prism-engine' : undefined,
    appBundleId: 'io.github.kusbeoms.prism-engine', appVersion: version, asar: true,
    extraResource: [path.join(stage, 'engine'), path.join(stage, 'licenses')],
  });
  const zip = path.resolve(`release/PrismEngine_v${version}_${os}-${arch}.zip`);
  if (process.platform === 'darwin') {
    // 개발자 인증서가 없어 임시 서명만 한다. 서명이 아예 없으면 애플 실리콘에서 켜지지 않는다
    run('codesign', ['--force', '--deep', '--sign', '-', 'Prism Engine.app'], dir);
    run('codesign', ['--verify', '--deep', '--strict', 'Prism Engine.app'], dir);
    run('ditto', ['-c', '-k', '--sequesterRsrc', '--keepParent', 'Prism Engine.app', zip], dir);
  } else if (process.platform === 'win32') {
    run('powershell', ['-NoProfile', '-Command', `Compress-Archive -Path '${dir}\\*' -DestinationPath '${zip}'`]);
  } else {
    run('zip', ['-qry', zip, path.basename(dir)], path.dirname(dir));  // -y: 심볼릭 링크 그대로
  }
  console.log(`포장: ${zip}`);
}
rmSync(stage, {recursive: true});
