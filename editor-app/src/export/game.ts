// 앱으로 내보내기: 미리 빌드한 플레이어에 프로젝트(.prism)와 이름·아이콘·버전을 입힌다. 컴파일러가 필요 없다.
// 에디터 main(src/main/export.ts)과 명령줄(tools/export-game.mjs)이 같이 쓴다.
//
// 결과 (폴더는 부른 쪽이 정한다. 이미 있는 이름이면 "이름 (2)"로 비켜 가고 덮어쓰지 않는다)
//   mac-*      <이름>-<버전>-mac-*.zip, 맥에서 만들면 .dmg도
//   win-x64    <이름>-<버전>-win-x64.zip
//   linux-x64  <이름>-<버전>-linux-x64.tar.gz
//   web        <이름>-<버전>-web/ (정적 서버에 올린다)
import {execFile} from 'node:child_process';
import {createHash} from 'node:crypto';
import {constants, existsSync, promises as fsp} from 'node:fs';
import {homedir, tmpdir} from 'node:os';
import * as path from 'node:path';
import {promisify} from 'node:util';
import {writeTarGz, writeZip, type AppFile} from './archive.js';
import {icns, ico, readPng, resize, writePng, type Image} from './image.js';
import {readProject, type GameSettings, type ProjectInfo} from './project.js';
import {brandExe} from './windows.js';

export const TARGETS = ['mac-arm64', 'mac-x64', 'win-x64', 'linux-x64', 'web'] as const;
export type Target = typeof TARGETS[number];

export interface Kit {
  /** 플레이어 폴더(<대상>/player.json …). tools/build-player.mjs가 만든다 */
  players: string;
  /** 웹 플레이어 페이지(index.html, player.js, ui-preview.html) */
  page: string;
  /** WASM 엔진(prism_viewer.js·.wasm·.data) */
  engine: string;
  /** 웹 판에 넣을 라이선스 글 */
  licenses: string;
  /** 아이콘을 정하지 않은 게임의 아이콘 */
  icon: string;
}

export interface ExportOptions {
  project: string;
  out: string;
  targets: Target[];
  kit: Kit;
  step?(text: string): void;
  signal?: AbortSignal;
  /** 이 컴퓨터의 홈 폴더. 결과물에 들어가면 안 되는 것 (시험에서 바꾼다) */
  home?: string;
  /** 맥 서명에 쓸 개발자 인증서 이름. 비우면 임시 서명 */
  identity?: string;
  /** 시험용: 지금 운영체제 대신 */
  platform?: NodeJS.Platform;
}

export interface Made {target: Target; path: string; size: number}
export interface ExportResult {files: Made[]; missing: string[]; notes: string[]}

const run = promisify(execFile);
const BUILD_WEB = 'cd editor-app && npm run build, 그리고 웹 엔진 빌드';

/** 만들 수 없으면 그 까닭. 만들 수 있으면 null */
export async function targetProblem(target: Target, kit: Kit): Promise<string | null> {
  if (target === 'web') {
    if (!existsSync(path.join(kit.page, 'player.js'))) return `웹 플레이어 페이지가 없음 (${BUILD_WEB})`;
    return existsSync(path.join(kit.engine, 'prism_viewer.wasm')) ? null : `웹 엔진이 없음 (${BUILD_WEB})`;
  }
  return existsSync(path.join(kit.players, target, 'player.json')) ? null
    : `플레이어(${target})가 없음. 설치한 에디터에는 들어 있고, 소스에서 켰으면 그 운영체제에서 node tools/build-player.mjs로 만든다`;
}

interface Player {files: Map<string, Buffer>}
/** 플레이어를 읽으며 크기와 SHA-256을 맞춰 본다 */
async function readPlayer(dir: string, target: Target): Promise<Player> {
  const j = JSON.parse(await fsp.readFile(path.join(dir, target, 'player.json'), 'utf8')) as {format?: number; target?: string; files?: {path: string; size: number; sha256: string}[]};
  if (j.format !== 1 || j.target !== target || !j.files) throw new Error(`플레이어 목록이 이상함: ${target}`);
  const files = new Map<string, Buffer>();
  for (const f of j.files) {
    if (path.isAbsolute(f.path) || f.path.split(/[\\/]/).includes('..')) throw new Error(`플레이어 목록이 이상함: ${f.path}`);
    const b = await fsp.readFile(path.join(dir, target, f.path));
    if (b.length !== f.size || createHash('sha256').update(b).digest('hex') !== f.sha256) throw new Error(`${target} 플레이어가 깨짐: ${f.path}. 에디터를 다시 설치하세요`);
    files.set(f.path, b);
  }
  return {files};
}

const xml = (s: string) => s.replace(/[&<>"]/g, (c) => ({'&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;'})[c]!);
/** 집 안의 서버(ws://)에 닿으려면 맥에 알려야 한다. wss://는 필요 없다 */
const LOCAL_SERVER = `  <key>NSAppTransportSecurity</key><dict><key>NSAllowsLocalNetworking</key><true/></dict>
  <key>NSLocalNetworkUsageDescription</key><string>같은 네트워크의 게임 서버에 연결합니다</string>
`;
export function infoPlist(s: GameSettings): string {
  const text: Record<string, string> = {
    CFBundleDevelopmentRegion: 'ko', CFBundleDisplayName: s.name, CFBundleExecutable: 'game', CFBundleIconFile: 'icon',
    CFBundleIdentifier: s.id, CFBundleInfoDictionaryVersion: '6.0', CFBundleName: s.name, CFBundlePackageType: 'APPL',
    CFBundleShortVersionString: s.version, CFBundleVersion: s.version, LSApplicationCategoryType: 'public.app-category.games',
    LSMinimumSystemVersion: '13.3', NSPrincipalClass: 'NSApplication',
  };
  return `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
${Object.entries(text).map(([k, v]) => `  <key>${k}</key><string>${xml(v)}</string>`).join('\n')}
  <key>NSHighResolutionCapable</key><true/>
  <key>LSSupportsGameMode</key><true/>
${s.server?.startsWith('ws://') ? LOCAL_SERVER : ''}</dict>
</plist>
`;
}

export const gameJson = (s: GameSettings) => `${JSON.stringify({format: 1, name: s.name, id: s.id, version: s.version, scene: s.scene,
  width: s.width, height: s.height, fullscreen: s.fullscreen}, null, 1)}\n`;

/** 플레이어 하나에 게임을 입힌 파일 목록. 맨 앞 폴더는 압축을 풀 때 생기는 폴더다 */
export function appFiles(target: Exclude<Target, 'web'>, player: Player, s: GameSettings, project: string, icon: Image): AppFile[] {
  const need = (name: string) => {
    const b = player.files.get(name);
    if (!b) throw new Error(`${target} 플레이어에 ${name}이 없음`);
    return b;
  };
  const text = (t: string) => Buffer.from(t);
  const notices = (dir: string): AppFile[] => [...player.files].filter(([p]) => p.startsWith('licenses/')).map(([p, data]) => ({path: dir + p, mode: 0o644, data}));
  const game = (dir: string): AppFile[] => [{path: `${dir}game/game.json`, mode: 0o644, data: text(gameJson(s))}, {path: `${dir}game/game.prism`, mode: 0o644, file: project}];
  if (target.startsWith('mac')) {
    const c = `${s.name}.app/Contents/`;
    return [
      {path: `${c}Info.plist`, mode: 0o644, data: text(infoPlist(s))},
      {path: `${c}PkgInfo`, mode: 0o644, data: text('APPL????')},
      {path: `${c}MacOS/game`, mode: 0o755, data: need('prism_app')},
      {path: `${c}Resources/icon.icns`, mode: 0o644, data: icns(icon)},
      ...notices(`${c}Resources/`), ...game(`${c}Resources/`),
    ];
  }
  const d = `${s.name}/`;
  if (target === 'win-x64') return [{path: `${d}${s.name}.exe`, mode: 0o755, data: brandExe(need('prism_app.exe'), s, ico(icon))}, ...notices(d), ...game(d)];
  return [
    {path: `${d}${s.name}`, mode: 0o755, data: need('prism_app')}, {path: `${d}prism_webview.so`, mode: 0o755, data: need('prism_webview.so')},
    {path: `${d}icon.png`, mode: 0o644, data: writePng(resize(icon, 256))}, ...notices(d), ...game(d),
  ];
}

async function put(dir: string, files: AppFile[]): Promise<void> {
  for (const f of files) {
    const to = path.join(dir, ...f.path.split('/'));
    await fsp.mkdir(path.dirname(to), {recursive: true});
    if (f.file) await fsp.copyFile(f.file, to, constants.COPYFILE_FICLONE);
    else await fsp.writeFile(to, f.data!);
    await fsp.chmod(to, f.mode);
  }
}

const sizeOf = async (p: string): Promise<number> => {
  const st = await fsp.stat(p);
  if (!st.isDirectory()) return st.size;
  return (await Promise.all((await fsp.readdir(p)).map((n) => sizeOf(path.join(p, n))))).reduce((a, b) => a + b, 0);
};

/** 없는 이름을 고른다: a.zip, a (2).zip, … */
export function freePath(dir: string, base: string, ext: string): string {
  for (let i = 1; ; ++i) {
    const p = path.join(dir, `${base}${i > 1 ? ` (${i})` : ''}${ext}`);
    if (!existsSync(p)) return p;
  }
}

/** 다 만든 다음에만 제 이름을 갖는다. 만들다 만 것은 지운다 (우리가 만든 .part만) */
async function finish(dir: string, base: string, ext: string, make: (part: string) => Promise<void>): Promise<string> {
  const part = freePath(dir, `.${base}-${process.pid}`, `${ext}.part`);
  try {
    await make(part);
    const to = freePath(dir, base, ext);
    await fsp.rename(part, to);
    return to;
  } catch (e) {
    await fsp.rm(part, {recursive: true, force: true});
    throw e;
  }
}

export async function exportGame(o: ExportOptions): Promise<ExportResult> {
  const step = (t: string) => {
    o.signal?.throwIfAborted();
    o.step?.(t);
  };
  const alive = () => o.signal?.throwIfAborted();
  const platform = o.platform ?? process.platform;
  if (!o.targets.length) throw new Error('대상을 하나 이상 고르세요');
  step('프로젝트를 살펴보는 중');
  const info = await readProject(o.project, o.home ?? homedir());
  if (info.problems.length) throw new Error(info.problems.join('\n'));
  const why = (await Promise.all(o.targets.map((t) => targetProblem(t, o.kit)))).filter(Boolean);
  if (why.length) throw new Error(why.join('\n'));
  if (!(await fsp.stat(o.out).catch(() => null))?.isDirectory()) throw new Error(`폴더가 없음: ${o.out}`);
  const s = info.settings, icon = readPng(info.icon ?? await fsp.readFile(o.kit.icon));
  const made: Made[] = [], notes = new Set<string>();
  const add = async (target: Target, p: string) => {made.push({target, path: p, size: await sizeOf(p)});};

  for (const target of o.targets) {
    const base = `${s.name}-${s.version}-${target}`;
    step(`${target} 만드는 중`);
    if (target === 'web') {
      await add(target, await finish(o.out, base, '', (part) => makeWeb(part, o, info, icon)));
      notes.add('브라우저 판은 폴더를 웹 서버(https)에 올려야 열립니다. index.html을 바로 두 번 누르면 열리지 않습니다. WebGPU가 되는 브라우저가 필요하고, 하드웨어 레이트레이싱은 브라우저에 없어 소프트웨어 방식으로 돕니다.');
      continue;
    }
    const files = appFiles(target, await readPlayer(o.kit.players, target), s, o.project, icon);
    if (target.startsWith('mac')) {
      if (platform === 'darwin') await makeMac(target, base, files, o, add, step);
      else {
        await add(target, await finish(o.out, base, '.zip', (part) => writeZip(part, files, alive)));
        notes.add('맥이 아닌 곳에서 만들어 앱 전체를 서명하지 못했고, 맥의 서명 검사(codesign --verify)를 통과하지 못합니다. 인터넷으로 받은 맥에서는 열리지 않을 수 있습니다. 맥에서 내보내거나, 받은 쪽이 터미널에서 codesign --force --sign - "<앱>"과 xattr -dr com.apple.quarantine "<앱>"을 실행해야 합니다.');
      }
      if (!o.identity) notes.add('맥 앱은 개발자 인증서로 서명·공증하지 않았습니다. 받은 사람이 처음 열 때 경고가 뜨고, 시스템 설정 > 개인정보 보호 및 보안에서 "그래도 열기"를 눌러야 합니다.');
    } else if (target === 'win-x64') {
      await add(target, await finish(o.out, base, '.zip', (part) => writeZip(part, files, alive)));
      notes.add('윈도우 앱은 서명하지 않았습니다. 처음 열 때 SmartScreen 경고가 뜨면 "추가 정보 > 실행"을 누릅니다. 압축을 모두 푼 뒤 켜야 합니다.');
    } else {
      await add(target, await finish(o.out, base, '.tar.gz', (part) => writeTarGz(part, files, alive)));
      notes.add('리눅스에서 게임의 2D 화면은 WebKitGTK 4.1(libwebkit2gtk-4.1-0)과 X11 또는 XWayland가 있어야 보입니다. 없으면 3D만 나옵니다.');
    }
  }
  if (info.missing.length) notes.add(`프로젝트에 빠진 에셋이 있습니다: ${info.missing.join(', ')}`);
  return {files: made, missing: info.missing, notes: [...notes]};
}

/** 맥에서: 임시 폴더에 펴서 서명하고 zip과 dmg를 만든다 */
async function makeMac(target: Target, base: string, files: AppFile[], o: ExportOptions, add: (t: Target, p: string) => Promise<void>, step: (t: string) => void): Promise<void> {
  const tmp = await fsp.mkdtemp(path.join(tmpdir(), 'prism-export-'));
  try {
    await put(tmp, files);
    const app = files[0].path.split('/')[0], at = path.join(tmp, app);
    step(`${target} 서명하는 중`);
    await run('codesign', ['--force', ...(o.identity ? ['--options', 'runtime', '--timestamp'] : []), '--sign', o.identity || '-', at]);
    await run('codesign', ['--verify', '--deep', '--strict', at]);
    // 서명이 바꾼 것은 실행 파일과 _CodeSignature뿐이다. 나머지는 그대로 담는다
    const seal = '/Contents/_CodeSignature/CodeResources', exe = '/Contents/MacOS/game';
    const code = await fsp.readFile(at + exe);
    const signed: AppFile[] = files.map((f) => (f.path === app + exe ? {...f, data: code} : f));
    signed.push({path: app + seal, mode: 0o644, data: await fsp.readFile(at + seal)});
    step(`${target} 압축하는 중`);
    await add(target, await finish(o.out, base, '.zip', (part) => writeZip(part, signed, () => o.signal?.throwIfAborted())));
    step(`${target} dmg 만드는 중`);
    await fsp.symlink('/Applications', path.join(tmp, 'Applications'));
    const dmg = path.join(await fsp.mkdtemp(path.join(tmpdir(), 'prism-dmg-')), 'game.dmg');
    try {
      await run('hdiutil', ['create', '-quiet', '-fs', 'APFS', '-format', 'UDZO', '-volname', app.replace(/\.app$/, ''), '-srcfolder', tmp, dmg]);
      await add(target, await finish(o.out, base, '.dmg', (part) => fsp.copyFile(dmg, part, constants.COPYFILE_EXCL)));
    } finally {
      await fsp.rm(path.dirname(dmg), {recursive: true, force: true});
    }
  } finally {
    await fsp.rm(tmp, {recursive: true, force: true});
  }
}

async function makeWeb(dir: string, o: ExportOptions, info: ProjectInfo, icon: Image): Promise<void> {
  const {kit} = o, s = info.settings;
  await fsp.mkdir(path.join(dir, 'engine'), {recursive: true});
  await fsp.mkdir(path.join(dir, 'game'));
  await fsp.mkdir(path.join(dir, 'licenses'));
  const page = await fsp.readFile(path.join(kit.page, 'index.html'), 'utf8');
  await fsp.writeFile(path.join(dir, 'index.html'), page.replaceAll('{{이름}}', () => xml(s.name)).replace('{{서버}}', () => (s.server ? ` ${s.server}` : '')));
  for (const f of ['player.js', 'player.css', 'ui-preview.html']) await fsp.copyFile(path.join(kit.page, f), path.join(dir, f));
  for (const f of await fsp.readdir(kit.engine)) if (/^prism_viewer\.(js|wasm|data)$/.test(f)) await fsp.copyFile(path.join(kit.engine, f), path.join(dir, 'engine', f));
  for (const f of await fsp.readdir(kit.licenses)) if (f.endsWith('.txt')) await fsp.copyFile(path.join(kit.licenses, f), path.join(dir, 'licenses', f));
  await fsp.writeFile(path.join(dir, 'icon.png'), writePng(resize(icon, 256)));
  await fsp.writeFile(path.join(dir, 'game/game.json'), gameJson(s));
  await fsp.copyFile(o.project, path.join(dir, 'game/game.prism'), constants.COPYFILE_FICLONE);
}
