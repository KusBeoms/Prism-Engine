// 자동 업데이트: GitHub 릴리즈를 보고, 새 설치 파일을 뒤에서 받아 두었다가, 앱을 끌 때(또는 "다시 시작"을 누를 때) 바꿔 끼운다.
// 개발자 서명이 없어 Electron 기본 업데이트(맥 Squirrel)는 쓸 수 없다. 그래서 릴리즈에 올린 설치 파일을 그대로 쓴다.
//   맥       dmg 안의 앱을 옆에 복사해 두고 이름을 바꿔 끼운다
//   윈도우   설치 파일(NSIS)을 조용히 돌린다
//   리눅스   AppImage는 파일을 바꿔 끼우고, deb는 관리자 확인(pkexec)을 받아 깐다("다시 시작"을 누를 때만)
// 받은 파일은 GitHub가 알려 준 크기·SHA-256과 같을 때만 쓴다. 바꾸지 못하면 앱은 그대로 두고 받는 곳을 알려 준다.
import {execFile, spawn} from 'node:child_process';
import {createHash} from 'node:crypto';
import {accessSync, chmodSync, constants, copyFileSync, createWriteStream, existsSync, mkdirSync, mkdtempSync, renameSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import * as path from 'node:path';
import {promisify} from 'node:util';
import type {UpdateState} from '../app/platform.js';

export const FEED = 'https://api.github.com/repos/KusBeoms/Prism-Engine/releases?per_page=20';
export const RELEASES_PAGE = 'https://github.com/KusBeoms/Prism-Engine/releases';
const DOWNLOADS = 'https://github.com/KusBeoms/Prism-Engine/releases/download/';

export interface Release {
  tag_name: string;
  draft?: boolean;
  assets?: {name: string; size: number; digest?: string | null; browser_download_url: string}[];
}
export interface Update {version: string; name: string; url: string; size: number; sha256: string}

/** 이 앱을 어떻게 바꿔 끼우는가. file은 릴리즈 파일 이름의 끝, target은 바꿀 앱(파일이나 .app 폴더) */
export interface Target {kind: 'mac' | 'win' | 'appimage' | 'deb'; file: string; target: string}

const parts = (v: string) => /^v?(\d+)\.(\d+)\.(\d+)$/.exec(v)?.slice(1).map(Number);

/** a가 b보다 새 판인가. 1.2.3 모양이 아니면 아니라고 본다 */
export function isNewer(a: string, b: string): boolean {
  const x = parts(a), y = parts(b);
  if (!x || !y) return false;
  const i = x.findIndex((n, k) => n !== y[k]);
  return i >= 0 && x[i] > y[i];
}

/** 지금 판보다 새 릴리즈 가운데 가장 새것의 이 컴퓨터용 파일. 크기·해시·주소가 확실한 것만 */
export function pickUpdate(releases: Release[], current: string, file: string, from: string = DOWNLOADS): Update | null {
  let best: Update | null = null;
  for (const r of releases) {
    if (r.draft || !isNewer(r.tag_name, best?.version ?? current)) continue;
    const a = r.assets?.find((x) => x.name.endsWith(file));
    const sha256 = /^sha256:([0-9a-f]{64})$/.exec(a?.digest ?? '')?.[1];
    if (!a || !sha256 || !(a.size > 0) || path.basename(a.name) !== a.name || !a.browser_download_url.startsWith(from)) continue;
    best = {version: r.tag_name.replace(/^v/, ''), name: a.name, url: a.browser_download_url, size: a.size, sha256};
  }
  return best;
}

/** 지금 켜진 앱을 바꿔 끼울 수 있는가. 못 하면 까닭 */
export function findTarget(exe: string, env: NodeJS.ProcessEnv = process.env, platform = process.platform, arch: string = process.arch): Target | string {
  if (platform === 'darwin') {
    const target = path.resolve(exe, '../../..');
    if (!target.endsWith('.app')) return '앱 묶음이 아님';
    if (target.startsWith('/Volumes/') && !writable(path.dirname(target)) || target.includes('/AppTranslocation/'))
      return '앱을 Applications 폴더로 옮긴 뒤 다시 켜면 업데이트할 수 있습니다';
    if (!writable(path.dirname(target))) return `${path.dirname(target)}에 쓸 권한이 없습니다`;
    return {kind: 'mac', file: `_mac-${arch}.dmg`, target};
  }
  if (platform === 'win32') return {kind: 'win', file: `_win-${arch}.exe`, target: exe};
  if (env.APPIMAGE) return writable(path.dirname(env.APPIMAGE)) ? {kind: 'appimage', file: `_linux-${arch}.AppImage`, target: env.APPIMAGE}
    : `${path.dirname(env.APPIMAGE)}에 쓸 권한이 없습니다`;
  if (exe.startsWith('/opt/') && existsSync('/usr/bin/dpkg') && existsSync('/usr/bin/pkexec')) return {kind: 'deb', file: `_linux-${arch}.deb`, target: exe};
  return '이 설치 방식은 직접 받아 깔아야 합니다';
}

function writable(dir: string): boolean {
  try {
    accessSync(dir, constants.W_OK);
    return true;
  } catch {
    return false;
  }
}

/** 받으면서 크기와 해시를 센다. 다르면 지우고 실패 */
export async function download(u: Update, dir: string, get: (url: string) => Promise<Response>, onProgress: (ratio: number) => void): Promise<string> {
  const r = await get(u.url);
  if (!r.ok || !r.body) throw new Error(`내려받기 실패 (${r.status})`);
  mkdirSync(dir, {recursive: true});
  const file = path.join(dir, u.name);
  const hash = createHash('sha256');
  const out = createWriteStream(file);
  let got = 0;
  try {
    for await (const chunk of r.body as unknown as AsyncIterable<Uint8Array>) {
      got += chunk.length;
      if (got > u.size) break;
      hash.update(chunk);
      if (!out.write(chunk)) await new Promise<void>((ok, no) => {out.once('drain', ok); out.once('error', no);});
      onProgress(got / u.size);
    }
    await new Promise<void>((ok, no) => {out.once('error', no); out.end(() => ok());});
    if (got !== u.size || hash.digest('hex') !== u.sha256) throw new Error('받은 파일이 릴리즈의 파일과 다릅니다');
    return file;
  } catch (e) {
    out.destroy();
    rmSync(file, {force: true});
    throw e;
  }
}

const run = promisify(execFile);
/** 앱 옆에 두는 새 앱과 옛 앱 */
export const sideNames = (target: string) => {
  const at = (tag: string) => path.join(path.dirname(target), `.${path.basename(target)}.${tag}`);
  return {next: at('next'), old: at('old')};
};

/** 바꿔 끼울 것을 앱 옆에 준비한다. 앱은 아직 그대로다 */
export async function prepare(t: Target, file: string): Promise<void> {
  const {next} = sideNames(t.target);
  if (t.kind === 'appimage') {
    copyFileSync(file, next);
    chmodSync(next, 0o755);
  } else if (t.kind === 'mac') {
    const mount = mkdtempSync(path.join(tmpdir(), 'prism-update-'));
    await run('/usr/bin/hdiutil', ['attach', file, '-nobrowse', '-readonly', '-noautoopen', '-mountpoint', mount]);
    try {
      rmSync(next, {recursive: true, force: true});
      await run('/usr/bin/ditto', [path.join(mount, 'Prism Engine.app'), next]);
      await run('/usr/bin/codesign', ['--verify', '--deep', '--strict', next]);
    } catch (e) {
      rmSync(next, {recursive: true, force: true});
      throw e;
    } finally {
      await run('/usr/bin/hdiutil', ['detach', mount, '-force']).catch(() => {});
    }
  }
}

/** 바꿔 끼운다. 두 번째 이름 바꾸기가 안 되면 옛 앱을 되돌려 놓는다 */
export function swap(target: string): void {
  const {next, old} = sideNames(target);
  rmSync(old, {recursive: true, force: true});
  renameSync(target, old);
  try {
    renameSync(next, target);
  } catch (e) {
    renameSync(old, target);
    throw e;
  }
}

export interface UpdaterOptions {
  version: string;
  target: Target | string;
  /** 받은 파일을 두는 폴더 */
  dir: string;
  auto: boolean;
  feed?: string;
  get(url: string): Promise<Response>;
  relaunch(exe?: string): void;
  quit(): void;
  changed(s: UpdateState): void;
}

export class Updater {
  state: UpdateState;
  private file: string | null = null;
  private busy = false;
  private restart = false;
  private applied = false;

  constructor(private o: UpdaterOptions) {
    this.state = {phase: 'idle', current: o.version, auto: o.auto, ...(typeof o.target === 'string' ? {message: o.target} : {})};
    // 지난번에 바꿔 끼우고 남은 것
    rmSync(o.dir, {recursive: true, force: true});
    if (typeof o.target !== 'string' && (o.target.kind === 'mac' || o.target.kind === 'appimage'))
      for (const p of Object.values(sideNames(o.target.target))) try {rmSync(p, {recursive: true, force: true});} catch { /* 다음에 켤 때 다시 */ }
  }

  private set(s: Partial<UpdateState>): void {
    this.state = {...this.state, message: undefined, ...s};
    this.o.changed(this.state);
  }

  setAuto(auto: boolean): void {
    this.set({auto, message: this.state.message});
  }

  /** 새 판이 있으면 받아서 준비까지 한다. quiet면 인터넷이 안 되는 것 같은 실패를 알리지 않는다 */
  async check(quiet = false): Promise<void> {
    if (this.busy || this.state.phase === 'ready') return;
    this.busy = true;
    const {target: t, feed = FEED} = this.o;
    try {
      this.set({phase: 'checking'});
      const r = await this.o.get(feed);
      if (!r.ok) throw new Error(`새 버전을 확인하지 못했습니다 (${r.status})`);
      const list = await r.json() as Release[];
      const from = feed === FEED ? undefined : new URL('.', feed).href;
      if (typeof t === 'string') {
        const newer = list.find((x) => !x.draft && isNewer(x.tag_name, this.o.version));
        return this.set(newer ? {phase: 'manual', version: newer.tag_name.replace(/^v/, ''), message: t} : {phase: 'latest'});
      }
      const u = pickUpdate(list, this.o.version, t.file, from);
      if (!u) return this.set({phase: 'latest'});
      this.set({phase: 'downloading', version: u.version, progress: 0});
      let shown = 0;
      this.file = await download(u, this.o.dir, this.o.get, (p) => {
        if (p - shown < 0.01) return;
        shown = p;
        this.set({phase: 'downloading', progress: p});
      });
      await prepare(t, this.file);
      this.set({phase: 'ready', progress: 1});
    } catch (e) {
      const message = (e as Error).message.split('\n')[0];
      console.error('업데이트:', message);
      this.set(this.state.version ? {phase: 'manual', message} : quiet ? {phase: 'idle'} : {phase: 'error', message});
    } finally {
      this.busy = false;
    }
  }

  /** "다시 시작": deb는 먼저 관리자 확인을 받아 깔고, 나머지는 앱이 꺼지는 순간 바꾼다 */
  async apply(): Promise<void> {
    if (this.state.phase !== 'ready' || typeof this.o.target === 'string' || this.busy) return;
    if (this.o.target.kind === 'deb') {
      this.busy = true;
      try {
        await run('/usr/bin/pkexec', ['/usr/bin/dpkg', '-i', this.file!]);
      } catch {
        return this.set({phase: 'ready', message: '깔지 못했습니다. 관리자 확인을 취소했다면 다시 누르세요'});
      } finally {
        this.busy = false;
      }
    }
    this.restart = true;
    this.o.quit();
  }

  /** 앱이 꺼질 때. "다시 시작"을 누르지 않고 끈 것이면 바꾸기만 하고 다시 켜지 않는다 */
  onQuit(): void {
    const t = this.o.target;
    if (this.applied || this.state.phase !== 'ready' || typeof t === 'string') return;
    this.applied = true;
    try {
      if (t.kind === 'win') {
        // --force-run: 다 깔고 나서 앱을 켠다
        spawn(this.file!, ['/S', '--updated', ...(this.restart ? ['--force-run'] : [])], {detached: true, stdio: 'ignore'}).unref();
        return;
      }
      if (t.kind !== 'deb') swap(t.target);
    } catch (e) {
      console.error('업데이트를 끼우지 못함(앱은 그대로):', (e as Error).message);
    }
    if (this.restart) this.o.relaunch(t.kind === 'appimage' ? t.target : undefined);
  }
}
