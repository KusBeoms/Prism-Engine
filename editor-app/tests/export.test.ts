// @vitest-environment node
// 앱으로 내보내기: 묶음 구성, 덮어쓰지 않기, 이 컴퓨터의 이름·경로가 새지 않기. 진짜 플레이어로 켜 보는 것은 e2e/exported.mjs
import {execFileSync} from 'node:child_process';
import {createHash} from 'node:crypto';
import {existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import * as ResEdit from 'resedit';
import {afterAll, describe, expect, it} from 'vitest';
import {defaultTargets} from '../../engine/plugins/game/editor/export.js';
import {writeTarGz, writeZip, type AppFile} from '../src/export/archive.js';
import {exportGame, freePath, infoPlist, targetProblem, type Kit, type Target} from '../src/export/game.js';
import {ico, icns, readPng, resize, writePng} from '../src/export/image.js';
import {cleanName, readProject} from '../src/export/project.js';
import {bytesSource, openZip, type Zip} from '../src/player/zip.js';

const HOME = '/Users/hong-gildong';
const made: string[] = [];
const tmp = () => {
  const dir = mkdtempSync(path.join(tmpdir(), 'prism-exp-'));
  made.push(dir);
  return dir;
};
afterAll(() => {for (const dir of made) rmSync(dir, {recursive: true, force: true});});
const png = (size: number) => writePng({size, rgba: new Uint8Array(size * size * 4).fill(200)});
const text = (s: string) => new Uint8Array(Buffer.from(s));
const zipOf = (file: string) => openZip(bytesSource(new Uint8Array(readFileSync(file))));

async function project(dir: string, change: {game?: object; scene?: object; files?: Record<string, Uint8Array>} = {}): Promise<string> {
  const files: Record<string, Uint8Array> = {
    'project.json': text(JSON.stringify({format: 'prism.project', id: '0123456789abcdef0123456789abcdef', start: '마당', scenes: [{name: '마당', file: 'scenes/마당.pscene'}, {name: '집', file: 'scenes/집.pscene'}],
      game: {name: '별 모으기', id: 'com.example.stars', version: '1.2.3', scene: '집', width: 800, height: 600, fullscreen: true, icon: 'assets/icon.png', ...change.game}})),
    'scenes/마당.pscene': text(JSON.stringify({nodes: [], ...change.scene})), 'scenes/집.pscene': text('{"nodes":[]}'),
    'assets/icon.png': png(64), ...change.files,
  };
  const file = path.join(dir, '내 게임.prism');
  await writeZip(file, Object.entries(files).map(([p, data]) => ({path: p, mode: 0o644, data})));
  return file;
}

function kit(dir: string): Kit {
  const players = path.join(dir, 'players'), page = path.join(dir, 'page'), engine = path.join(dir, 'engine'), licenses = path.join(page, 'licenses');
  for (const [target, names] of [['mac-arm64', ['prism_app']], ['win-x64', ['prism_app.exe']], ['linux-x64', ['prism_app', 'prism_webview.so']]] as const) {
    mkdirSync(path.join(players, target, 'licenses'), {recursive: true});
    const files = [...names, 'licenses/SDL3.txt'].map((p) => {
      const data = p.endsWith('.exe') ? Buffer.from(ResEdit.NtExecutable.createEmpty(false, false).generate()) : Buffer.from(`내용 ${p}`);
      writeFileSync(path.join(players, target, p), data);
      return {path: p, size: data.length, sha256: createHash('sha256').update(data).digest('hex')};
    });
    writeFileSync(path.join(players, target, 'player.json'), JSON.stringify({format: 1, target, version: '1.0.0', files}));
  }
  mkdirSync(licenses, {recursive: true});
  mkdirSync(engine);
  writeFileSync(path.join(page, 'index.html'), '<meta content="connect-src \'self\'{{서버}};"><title>{{이름}}</title>');
  for (const f of ['player.js', 'player.css', 'ui-preview.html']) writeFileSync(path.join(page, f), f);
  writeFileSync(path.join(licenses, 'Prism Engine.txt'), 'MIT');
  for (const f of ['prism_viewer.js', 'prism_viewer.wasm', '딴것.txt']) writeFileSync(path.join(engine, f), f);
  writeFileSync(path.join(dir, 'icon.png'), png(32));
  return {players, page, engine, licenses, icon: path.join(dir, 'icon.png')};
}

async function make(targets: Target[], change = {}, more = {}) {
  const dir = tmp(), out = path.join(dir, 'out');
  mkdirSync(out);
  const o = {project: await project(dir, change), out, targets, kit: kit(dir), home: HOME, platform: 'linux' as const, ...more};
  return {o, out, r: await exportGame(o)};
}

async function dump(zip: Zip): Promise<[string, Buffer][]> {
  const all: [string, Buffer][] = [];
  for (const n of zip.entries.keys()) {
    const data = Buffer.from((await zip.read(n))!);
    all.push([n, data]);
    if (n.endsWith('.prism')) all.push(...await dump(await openZip(bytesSource(new Uint8Array(data)))));
  }
  return all;
}

describe('묶음 파일', () => {
  const files: AppFile[] = [{path: '앱/실행', mode: 0o755, data: text('실행'.repeat(500))}, {path: `앱/${'긴이름'.repeat(20)}.txt`, mode: 0o644, data: text('가')}];
  it('ZIP: 한글 이름과 권한', async () => {
    const f = path.join(tmp(), 'a.zip');
    await writeZip(f, files);
    const z = await zipOf(f);
    expect([...z.entries.values()].map((e) => e.mode)).toEqual([0o100755, 0o100644]);
    expect(Buffer.from((await z.read('앱/실행'))!).toString()).toBe('실행'.repeat(500));
    await expect(writeZip(f, files)).rejects.toThrow(/EEXIST/);
  });
  it.skipIf(process.platform === 'win32')('tar.gz: 운영체제의 tar가 푼다', async () => {
    const dir = tmp(), f = path.join(dir, 'a.tar.gz');
    await writeTarGz(f, files);
    execFileSync('tar', ['-xzf', f, '-C', dir]);
    expect(readdirSync(path.join(dir, '앱')).map((n) => n.normalize('NFC')).sort()).toEqual(['실행', `${'긴이름'.repeat(20)}.txt`].sort());
    expect(readFileSync(path.join(dir, '앱/실행'), 'utf8')).toBe('실행'.repeat(500));
  });
});

describe('아이콘', () => {
  it('PNG 하나에서 맥·윈도우 아이콘을 만든다', () => {
    const img = readPng(png(64));
    expect(resize(img, 16).rgba[0]).toBe(200);
    expect(icns(img).subarray(0, 4).toString()).toBe('icns');
    expect(ico(img).readUInt16LE(4)).toBe(7);
    expect(() => readPng(text('그림 아님'))).toThrow('PNG가 아님');
  });
});

describe('프로젝트 살펴보기', () => {
  it('설정이 비면 파일 이름과 보던 씬, 프로젝트마다 다른 앱 id를 쓴다', async () => {
    const f = await project(tmp(), {game: {name: '', id: '', scene: '', version: '', width: undefined}});
    const {settings, problems} = await readProject(f, HOME);
    expect(problems).toEqual([]);
    expect(settings).toMatchObject({name: '내 게임', id: 'prism.game.g0123456789abcdef', scene: '마당', version: '1.0.0', width: 1280});
    expect(cleanName('../a:b.')).toBe('_a_b');
  });
  it('빠진 에셋은 알리고, 없는 첫 씬은 막는다', async () => {
    const f = await project(tmp(), {game: {scene: '없는 씬'}, scene: {nodes: [{components: {audio: {clip: 'assets/bell.wav'}, mesh: {asset: 'f'.repeat(32)}}}]}});
    const r = await readProject(f, HOME);
    expect(r.missing).toEqual(['bell.wav', `메시 ${'f'.repeat(8)}`]);
    expect(r.problems[0]).toContain('첫 씬이 프로젝트에 없음');
  });
  it('이 컴퓨터의 폴더 이름이 씬이나 그림에 있으면 막는다', async () => {
    const f = await project(tmp(), {scene: {note: `${HOME}/그림/a.png`}, files: {'assets/b.png': text(`xx${HOME}/b.psd`)}});
    const [why] = (await readProject(f, HOME)).problems;
    expect(why).toContain('scenes/마당.pscene');
    expect(why).toContain('assets/b.png');
    expect((await readProject(await project(tmp(), {scene: {note: `${HOME}-2/a`}}), HOME)).problems).toEqual([]);
  });
});

describe('내보내기', () => {
  it('브라우저 판은 프로젝트에 정한 게임 서버에만 닿는다', async () => {
    const page = async (server: unknown) => {
      const {r} = await make(['web'], {files: {'scripts/scripts.json': text(JSON.stringify({files: [], net: {server}}))}});
      return readFileSync(path.join(r.files[0].path, 'index.html'), 'utf8').split('"')[1];
    };
    expect(await page('wss://play.example.com:8443/room')).toBe("connect-src 'self' wss://play.example.com:8443;");
    expect(await page("wss://a.com; script-src *")).toBe("connect-src 'self';");
    expect(await page(7)).toBe("connect-src 'self';");
  });
  it('운영체제마다 켤 수 있는 모양으로 담고, 경로·이름·토큰을 남기지 않는다', async () => {
    const {r, o} = await make(['mac-arm64', 'win-x64', 'linux-x64', 'web']);
    expect(r.files.map((f) => path.basename(f.path))).toEqual(['별 모으기-1.2.3-mac-arm64.zip', '별 모으기-1.2.3-win-x64.zip', '별 모으기-1.2.3-linux-x64.tar.gz', '별 모으기-1.2.3-web']);
    const mac = await zipOf(r.files[0].path), win = await zipOf(r.files[1].path);
    const c = '별 모으기.app/Contents/';
    expect([...mac.entries.keys()]).toEqual(['Info.plist', 'PkgInfo', 'MacOS/game', 'Resources/icon.icns', 'Resources/licenses/SDL3.txt', 'Resources/game/game.json', 'Resources/game/game.prism'].map((n) => c + n));
    expect(mac.entries.get(`${c}MacOS/game`)!.mode & 0o777).toBe(0o755);
    expect([...win.entries.keys()]).toEqual(['별 모으기.exe', 'licenses/SDL3.txt', 'game/game.json', 'game/game.prism'].map((n) => `별 모으기/${n}`));
    expect(JSON.parse(Buffer.from((await win.read('별 모으기/game/game.json'))!).toString())).toEqual(
      {format: 1, name: '별 모으기', id: 'com.example.stars', version: '1.2.3', scene: '집', width: 800, height: 600, fullscreen: true});
    // 윈도우 실행 파일의 이름·버전·아이콘
    const res = ResEdit.NtExecutableResource.from(ResEdit.NtExecutable.from((await win.read('별 모으기/별 모으기.exe'))!));
    const info = ResEdit.Resource.VersionInfo.fromEntries(res.entries)[0];
    expect(info.getStringValues({lang: 1033, codepage: 1200})).toMatchObject({ProductName: '별 모으기', FileVersion: '1.2.3'});
    expect(ResEdit.Resource.IconGroupEntry.fromEntries(res.entries)[0].icons).toHaveLength(7);
    // 브라우저 판: 엔진 폴더의 딴 파일은 담지 않는다
    const web = r.files[3].path;
    expect(readdirSync(path.join(web, 'engine')).sort()).toEqual(['prism_viewer.js', 'prism_viewer.wasm']);
    expect(readFileSync(path.join(web, 'index.html'), 'utf8')).toBe('<meta content="connect-src \'self\';"><title>별 모으기</title>');
    expect(existsSync(path.join(web, 'licenses/Prism Engine.txt'))).toBe(true);
    // 새는 것이 없는지: 홈 폴더, 만든 폴더, 원래 파일 이름, 토큰
    const all = [...await dump(mac), ...await dump(win)];
    for (const f of readdirSync(web, {recursive: true, withFileTypes: true})) if (f.isFile()) all.push([f.name, readFileSync(path.join(f.parentPath, f.name))]);
    all.push(['tar', execFileSync('gzip', ['-dc', r.files[2].path])]);
    for (const [name, data] of all)
      for (const bad of [HOME, 'hong-gildong', path.dirname(o.project), 'mcp-token', '내 게임']) expect(data.includes(bad) || name.includes(bad), `${name}: ${bad}`).toBe(false);
    expect(r.notes.join()).toContain('codesign');
    expect(readdirSync(o.out).filter((n) => n.includes('.part'))).toEqual([]);
  });
  it('이미 있는 것은 덮어쓰지 않고 번호를 붙인다', async () => {
    const {o, out} = await make(['linux-x64', 'web']);
    const first = path.join(out, '별 모으기-1.2.3-linux-x64.tar.gz');
    writeFileSync(first, '내 파일');
    const again = await exportGame(o);
    expect(again.files.map((f) => path.basename(f.path))).toEqual(['별 모으기-1.2.3-linux-x64 (2).tar.gz', '별 모으기-1.2.3-web (2)']);
    expect(readFileSync(first, 'utf8')).toBe('내 파일');
    expect(freePath(out, '새것', '.zip')).toBe(path.join(out, '새것.zip'));
  });
  it('깨진 플레이어, 없는 대상, 그만두기: 아무것도 남기지 않는다', async () => {
    const {o, out} = await make(['linux-x64']);
    const before = readdirSync(out);
    await expect(exportGame({...o, targets: ['linux-x64', 'mac-x64']})).rejects.toThrow('플레이어(mac-x64)가 없음');
    expect(await targetProblem('web', {...o.kit, engine: '/없음'})).toContain('웹 엔진이 없음');
    const stop = new AbortController();
    await expect(exportGame({...o, signal: stop.signal, step: (t) => {if (t.startsWith('linux')) stop.abort(new Error('그만둠'));}})).rejects.toThrow('그만둠');
    writeFileSync(path.join(o.kit.players, 'linux-x64/prism_app'), '바뀜');
    await expect(exportGame(o)).rejects.toThrow('플레이어가 깨짐');
    expect(readdirSync(out)).toEqual(before);
  });
  it('이름의 특수 글자를 plist에 안전하게 쓰고, 이 컴퓨터의 대상을 먼저 고른다', () => {
    const plain = {name: 'A', id: 'a.b', version: '1.0.0', scene: '', width: 1, height: 1, fullscreen: false};
    expect(infoPlist({...plain, server: 'ws://192.168.0.2:7777'})).toContain('NSAllowsLocalNetworking');
    expect(infoPlist({...plain, server: 'wss://a.com'})).not.toContain('NSAllowsLocalNetworking');
    expect(infoPlist({name: 'A & <B>', id: 'a.b', version: '1.0.0', scene: '', width: 1, height: 1, fullscreen: false})).toContain('<string>A &amp; &lt;B&gt;</string>');
    expect(defaultTargets(['mac-arm64', 'mac-x64', 'win-x64'], 'Macintosh')).toEqual(['mac-arm64']);
    expect(defaultTargets(['web'], 'Windows NT')).toEqual(['web']);
  });
});
