// 앱 포장: dist/(node build.mjs)와 웹 빌드의 WASM 엔진을 Electron 앱 하나로 묶고, 운영체제에 맞는 설치 파일로 낸다. 릴리즈 워크플로가 운영체제마다 부른다.
//   node package.mjs [arch…]   지금 운영체제용. arch는 x64, arm64 (비우면 이 컴퓨터). 엔진 폴더는 PRISM_ENGINE_DIR
//   네이티브 엔진은 PRISM_HOST_DIR(기본 host/)의 <mac|win|linux>-<arch>에서 넣는다 (tools/build-host.mjs). none이면 웹 엔진만 든 앱
// 결과: release/PrismEngine_v<버전>_<mac|win|linux>-<arch>.<확장자>
//   맥 dmg(Applications로 끌어 놓기, 복사 단추가 있는 '여는 법'), 윈도우 exe(NSIS), 리눅스 deb·AppImage
import {packager} from '@electron/packager';
import {Arch, build, Platform} from 'electron-builder';
import {execFileSync} from 'node:child_process';
import {chmodSync, cpSync, existsSync, mkdirSync, readFileSync, readdirSync, renameSync, rmSync, writeFileSync} from 'node:fs';
import * as path from 'node:path';

const {version} = JSON.parse(readFileSync('package.json', 'utf8'));
const electronVersion = JSON.parse(readFileSync('node_modules/electron/package.json', 'utf8')).version;
const engineDir = path.resolve(process.env.PRISM_ENGINE_DIR ?? '../build/web/engine/apps/viewer');
if (!existsSync(path.join(engineDir, 'prism_viewer.wasm'))) {
  console.error(`엔진이 없습니다: ${engineDir}/prism_viewer.wasm (먼저 웹 빌드)`);
  process.exit(1);
}
const os = {darwin: 'mac', win32: 'win', linux: 'linux'}[process.platform];
const arches = process.argv.length > 2 ? process.argv.slice(2) : [process.arch];
const hostRoot = process.env.PRISM_HOST_DIR === 'none' ? null : path.resolve(process.env.PRISM_HOST_DIR ?? 'host');
for (const arch of hostRoot ? arches : [])
  if (!existsSync(path.join(hostRoot, `${os}-${arch}`, `prism_editor_host${os === 'win' ? '.exe' : ''}`))) {
    console.error(`네이티브 엔진이 없습니다: ${hostRoot}/${os}-${arch} (먼저 node tools/build-host.mjs --arch ${arch}, 웹 엔진만 넣으려면 PRISM_HOST_DIR=none)`);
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
cpSync('dist/player', path.join(stage, 'app/dist/player'), noMaps);  // 내보낸 게임의 브라우저 판
// 내보내기에 쓰는 플레이어(tools/build-player.mjs). 없는 대상은 내보내기 창이 까닭을 알린다
mkdirSync(path.join(stage, 'players'));
if (existsSync('players')) cpSync('players', path.join(stage, 'players'), {recursive: true});
console.log(`플레이어: ${readdirSync(path.join(stage, 'players')).join(', ') || '없음'}`);
cpSync('icons/icon.png', path.join(stage, 'app/icons/icon.png'));  // 리눅스 창 아이콘
writeFileSync(path.join(stage, 'app/package.json'),
  JSON.stringify({name: 'prism-engine', productName: 'Prism Engine', version, main: 'dist/main/main.cjs', license: 'MIT',
    author: 'Prism Engine', description: 'Prism 엔진 에디터',  // author: 윈도우 실행 파일 정보에 꼭 있어야 한다
    homepage: 'https://github.com/KusBeoms/Prism-Engine'}));
for (const f of readdirSync(engineDir))
  if (/^prism_viewer\.(js|wasm|data)$/.test(f)) cpSync(path.join(engineDir, f), path.join(stage, 'engine', f));

// 라이선스: 엔진이 쓰는 것과, 페이지 묶음에 실제로 들어간 npm 패키지
cpSync('../LICENSE', path.join(stage, 'licenses/prism-engine.txt'));
cpSync('../engine/third_party_notices', path.join(stage, 'licenses'), {recursive: true});
// 터미널의 셸(node-pty)은 네이티브 모듈이라 묶지 않고 폴더째 넣는다
const packages = new Set(JSON.parse(readFileSync('dist/inputs.json', 'utf8'))
  .map((f) => /.*node_modules\/((?:@[^/]+\/)?[^/]+)\//.exec(f)?.[0]).filter(Boolean));
packages.add('node_modules/node-pty/');
// monaco-editor는 쓰는 패키지를 자기 안에 베껴 넣어 위 목록에 안 잡힌다. 그 라이선스와 아이콘 글꼴의 출처도 싣는다
const monaco = [...packages].find((d) => d.endsWith('/monaco-editor/'));
if (monaco) {
  for (const d of Object.keys(JSON.parse(readFileSync(path.join(monaco, 'package.json'), 'utf8')).dependencies)) packages.add(`node_modules/${d}/`);
  writeFileSync(path.join(stage, 'licenses', 'codicons.txt'),
    'Codicons (monaco-editor에 든 아이콘 글꼴, 고치지 않음)\nCopyright (c) Microsoft Corporation\nCC BY 4.0: https://creativecommons.org/licenses/by/4.0/\nhttps://github.com/microsoft/vscode-codicons\n');
}
for (const dir of packages) {
  const p = JSON.parse(readFileSync(path.join(dir, 'package.json'), 'utf8'));
  const file = readdirSync(dir).find((f) => /^licen[sc]e/i.test(f));
  const who = typeof p.author === 'string' ? p.author : p.author?.name ?? '';
  writeFileSync(path.join(stage, 'licenses', `${p.name.replace('/', '-')}.txt`),
    `${p.name} ${p.version}\n라이선스: ${p.license}\n${who}\n${p.homepage ?? ''}\n\n${[file, ...readdirSync(dir).filter((f) => /^third.?party.?notices/i.test(f))]
      .filter(Boolean).map((f) => readFileSync(path.join(dir, f), 'utf8')).join('\n\n')}`);  // 그 패키지 안에 든 남의 코드 고지까지
}

cpSync('node_modules/node-pty/deps/winpty/LICENSE', path.join(stage, 'licenses/winpty.txt'));  // node-pty가 옛 윈도우에서 쓴다
// AI CLI가 띄울 MCP 서버. 도움말이 이 자리(resources/mcp/server.mjs)를 알려 준다
cpSync('../mcp/server.mjs', path.join(stage, 'mcp/server.mjs'));
/** node-pty에서 이 운영체제·아키텍처에 쓰는 것만. 리눅스는 미리 빌드한 것이 없어 npm ci가 빌드한 것을 쓴다 */
function stagePty(arch) {
  const from = 'node_modules/node-pty', to = path.join(stage, 'node-pty'), prebuilt = `prebuilds/${process.platform}-${arch}`;
  rmSync(to, {recursive: true, force: true});
  cpSync(`${from}/package.json`, `${to}/package.json`);
  cpSync(`${from}/lib`, `${to}/lib`, {recursive: true, filter: (f) => !/\.(map|test\.js)$/.test(f)});
  if (existsSync(`${from}/${prebuilt}`)) cpSync(`${from}/${prebuilt}`, `${to}/${prebuilt}`, {recursive: true, filter: (f) => !/\.pdb$|[\\/]conpty$/.test(f)});  // conpty 폴더는 쓰지 않는다(운영체제 것을 쓴다)
  else {
    if (arch !== process.arch || !existsSync(`${from}/build/Release/pty.node`)) throw new Error(`node-pty가 ${process.platform}-${arch}용으로 빌드되어 있지 않음 (npm ci를 다시)`);
    cpSync(`${from}/build/Release/pty.node`, `${to}/build/Release/pty.node`);
  }
  if (process.platform === 'darwin') chmodSync(`${to}/${prebuilt}/spawn-helper`, 0o755);  // 받아 온 것에 실행 권한이 빠져 있다
  return to;
}

// 설치 파일 모양. 앱은 위에서 이미 묶었으므로 electron-builder는 설치 파일만 만든다
const project = path.join(stage, 'installer');  // electron-builder는 이 폴더 밖의 파일을 받지 않는다
const mac = path.join(project, 'mac');
cpSync('installer/mac', mac, {recursive: true});
cpSync('icons', path.join(project, 'icons'), {recursive: true});
cpSync(path.join(stage, 'app/package.json'), path.join(project, 'package.json'));
// 두 번 누르면 에디터로 열리는 파일. 아이콘은 앱 아이콘을 쓴다. 맥은 앱을 packager가 묶으므로 아래 macTypes로 Info.plist에 적는다
const fileAssociations = [
  {ext: 'prism', name: 'Prism 프로젝트', description: 'Prism 프로젝트', mimeType: 'application/x-prism-project', role: 'Editor'},
  {ext: 'pscene', name: 'Prism 씬', description: 'Prism 씬', mimeType: 'application/x-prism-scene', role: 'Editor'},
];
const macTypes = {
  UTExportedTypeDeclarations: fileAssociations.map((f) => ({UTTypeIdentifier: `io.github.kusbeoms.prism-engine.${f.ext}`,
    UTTypeDescription: f.name, UTTypeConformsTo: ['public.data', 'public.content'], UTTypeTagSpecification: {'public.filename-extension': [f.ext], 'public.mime-type': [f.mimeType]}})),
  CFBundleDocumentTypes: fileAssociations.map((f) => ({CFBundleTypeName: f.name, CFBundleTypeRole: 'Editor', LSHandlerRank: 'Owner',
    CFBundleTypeIconFile: 'electron.icns', LSItemContentTypes: [`io.github.kusbeoms.prism-engine.${f.ext}`]})),
};
const targets = {darwin: ['dmg'], win32: ['nsis'], linux: ['deb', 'AppImage']}[process.platform];
const installer = {
  appId: 'io.github.kusbeoms.prism-engine', productName: 'Prism Engine', fileAssociations,
  mac: {icon: path.join(project, 'icons/icon.icns')},
  win: {icon: path.join(project, 'icons/icon.ico')},
  dmg: {
    title: `Prism Engine ${version}`, background: path.join(mac, 'background.png'), window: {width: 660, height: 512},  // 배경 480 + 제목 막대 32
    iconSize: 96, iconTextSize: 13, sign: false, writeUpdateInfo: false,
    contents: [  // 자리는 background.html과 맞춘다. 이름은 디스크와 같은 자모 분리형이어야 자리가 먹는다
      {x: 170, y: 130, type: 'file'},
      {x: 490, y: 130, type: 'link', path: '/Applications'},
      {x: 330, y: 342, type: 'file', name: '여는 법.html'.normalize('NFD'), path: path.join(mac, 'open-help.html')},
    ],
  },
  // 관리자 권한 없이 내 계정에 깔고, 폴더를 고를 수 있다. 시작 메뉴·바탕화면 바로 가기와 제거 프로그램이 생긴다
  nsis: {oneClick: false, perMachine: false, allowToChangeInstallationDirectory: true, differentialPackage: false},
  // 네이티브 엔진은 Vulkan 드라이버를 쓴다. 없어도 웹 엔진으로 켜지므로 꼭 필요한 것으로 두지 않는다
  deb: {recommends: ['libappindicator3-1', 'libvulkan1', 'mesa-vulkan-drivers']},
  linux: {icon: path.join(project, 'icons/icon.png'), executableName: 'prism-engine', category: 'Development', maintainer: 'Prism Engine <kusbeoms@users.noreply.github.com>'},
};

for (const arch of arches) {
  const extraResource = [path.join(stage, 'engine'), path.join(stage, 'players'), path.join(stage, 'licenses'), path.join(stage, 'mcp'), stagePty(arch)];
  if (hostRoot) {
    // 네이티브 엔진은 앱 안 resources/host에. 라이선스는 다른 것과 한 폴더에 모은다
    const host = path.join(stage, 'host');
    rmSync(host, {recursive: true, force: true});
    cpSync(path.join(hostRoot, `${os}-${arch}`), host, {recursive: true, filter: (f) => path.basename(f) !== 'licenses'});
    cpSync(path.join(hostRoot, `${os}-${arch}`, 'licenses'), path.join(stage, 'licenses'), {recursive: true});
    extraResource.push(host);
  }
  const [dir] = await packager({
    dir: path.join(stage, 'app'), out: 'release', overwrite: true, platform: process.platform, arch, electronVersion, prune: false,
    name: 'Prism Engine', executableName: process.platform === 'linux' ? 'prism-engine' : undefined,
    appBundleId: 'io.github.kusbeoms.prism-engine', appVersion: version, asar: true,
    icon: path.resolve('icons/icon'),  // 확장자는 운영체제에 맞게 붙는다(.icns, .ico). 리눅스는 데스크톱 파일이 정한다
    extendInfo: process.platform === 'darwin' ? macTypes : undefined,
    extraResource,
  });
  chmodSync(dir, 0o755);  // packager는 0700으로 만든다. 그대로 deb에 담기면 깐 뒤 일반 사용자가 켤 수 없다
  const file = `PrismEngine_v${version}_${os}-${arch}.\${ext}`;
  if (process.platform === 'darwin') {
    // 개발자 인증서가 없어 임시 서명만 한다. 서명이 아예 없으면 애플 실리콘에서 켜지지 않는다
    run('codesign', ['--force', '--deep', '--sign', '-', 'Prism Engine.app'], dir);
    run('codesign', ['--verify', '--deep', '--strict', 'Prism Engine.app'], dir);
  }
  const made = await build({
    targets: Platform.current().createTarget(targets, Arch[arch]),
    prepackaged: path.resolve(dir, process.platform === 'darwin' ? 'Prism Engine.app' : '.'),
    projectDir: project, publish: 'never',
    config: {...installer, electronVersion, artifactName: file, directories: {output: path.resolve('release/out')}},
  });
  for (const f of made.filter((f) => /\.(dmg|exe|deb|AppImage)$/.test(f))) {
    renameSync(f, path.resolve('release', path.basename(f)));
    console.log(`설치 파일: release/${path.basename(f)}`);
  }
}
rmSync('release/out', {recursive: true, force: true});
rmSync(stage, {recursive: true});
