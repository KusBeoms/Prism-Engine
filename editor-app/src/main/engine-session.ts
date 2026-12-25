// 이번 실행의 엔진: 네이티브 호스트를 띄우고, 못 띄우거나 도중에 죽으면 까닭과 함께 웹 엔진으로 돌아간다.
// 엔진이 바뀔 때는 앱을 다시 켜지 않고 페이지만 다시 읽는다. 하던 작업은 프로젝트 파일 하나로 옮긴다(carry).
//   고르기: PRISM_ENGINE > 이번 실행에서 사람이 바꾼 것 > 저장한 설정(engine.json) > 기본값
import * as fs from 'node:fs';
import * as os from 'node:os';
import * as path from 'node:path';
import type {CarriedWork, EngineChoice, EngineKind, WorkToCarry} from '../app/platform.js';
import {HostProcess, rescueWork} from './host.js';
import {isInside} from './paths.js';

/** 엔진의 자료 폴더 (C++ Editor::default_data_dir과 같은 규칙) */
export function engineDataDir(env = process.env, platform: string = process.platform, home = os.homedir()): string {
  if (env.PRISM_HOME) return env.PRISM_HOME;
  if (platform === 'win32') return path.join(env.APPDATA ?? path.join(home, 'AppData', 'Roaming'), 'Prism');
  if (platform === 'darwin') return path.join(home, 'Library', 'Application Support', 'Prism');
  return path.join(env.XDG_CONFIG_HOME ?? path.join(home, '.config'), 'prism');
}

export interface SessionOptions {
  /** 앱 자료 폴더 (engine.json, 옮긴 작업) */
  userData: string;
  fallback: EngineKind;
  findExe(): string | null;
  /** 사람이 대화 상자로 고른 파일인가 (옮긴 작업을 그 파일에 이어 저장해도 되는가) */
  isChosen(file: string): boolean;
  /** 페이지에 알린다: 엔진이 죽어 웹 엔진으로 옮기는 중 */
  onLost(why: string): void;
  /** 페이지를 다시 읽는다 (새 엔진으로) */
  reload(): void;
}

const KEEP_RESCUED = 3;

export class EngineSession {
  host: HostProcess | null = null;
  private starting: Promise<EngineChoice> | null = null;
  private note = '';
  private broken = false;                    // 이번 실행에서 네이티브가 못 떴거나 죽었다
  private picked: EngineKind | null = null;  // 이번 실행에서 사람이 바꾼 것
  private carried: {file: string; work: Omit<CarriedWork, 'files' | 'placed'>} | null = null;
  /** 지금 연 프로젝트 파일 (페이지가 알린다). 죽었을 때 살린 작업을 여기에 잇는다 */
  document: string | null = null;
  private moving: Promise<void> | null = null;
  private closed = false;

  constructor(private readonly o: SessionOptions) {}

  private get prefFile(): string {return path.join(this.o.userData, 'engine.json');}
  private get rescuedDir(): string {return path.join(this.o.userData, 'rescued');}

  wanted(): EngineKind {
    if (this.picked) return this.picked;
    const env = process.env.PRISM_ENGINE;
    if (env === 'native' || env === 'wasm') return env;
    try {
      const saved = (JSON.parse(fs.readFileSync(this.prefFile, 'utf8')) as {engine?: string}).engine;
      if (saved === 'native' || saved === 'wasm') return saved;
    } catch {/* 고른 적 없음 */}
    return this.o.fallback;
  }

  /** 페이지가 뜰 때마다 부른다. 네이티브면 호스트가 준비된 뒤 답한다 */
  start(): Promise<EngineChoice> {
    return (this.starting ??= this.begin().finally(() => {this.starting = null;}));
  }

  private async begin(): Promise<EngineChoice> {
    await this.moving;  // 죽은 엔진의 작업을 옮기는 중이면 끝난 뒤에
    if (this.wanted() !== 'native' || this.broken) return {kind: 'wasm', note: this.note || undefined};
    if (this.host?.alive) return {kind: 'native', root: this.host.root};
    const exe = this.o.findExe();
    if (!exe) return this.giveUp('이 앱에 네이티브 엔진(prism_editor_host)이 들어 있지 않음');
    try {
      const host: HostProcess = await HostProcess.start(exe, {onLost: (why) => this.lost(host, why)});
      this.host = host;
      if (this.closed) await this.close();
      if (!host.alive) return this.giveUp('엔진이 켜지자마자 끝남');
      return {kind: 'native', root: host.root};
    } catch (e) {
      return this.giveUp((e as Error).message);
    }
  }

  private giveUp(why: string): EngineChoice {
    this.broken = true;
    this.note = `네이티브 엔진을 띄우지 못해 웹 엔진으로 켬: ${why}`;
    return {kind: 'wasm', note: this.note};
  }

  /** 호스트가 갑자기 끝났다: 적어 둔 작업을 살려 웹 엔진으로 옮긴다 */
  private lost(host: HostProcess, why: string): void {
    if (this.host !== host || this.broken || this.closed) return;
    this.host = null;
    this.broken = true;
    this.note = `네이티브 엔진이 멈춰 웹 엔진으로 바꿈: ${why}`;
    this.o.onLost(why);
    this.moving = (async () => {
      try {
        const file = this.newRescuedPath();
        if (await rescueWork(host.exe, host.journal, file))
          this.carried = {file, work: {...this.target(this.document), dirty: true, kept: file}};
        host.cleanup();
      } catch (e) {
        // 프로젝트로 못 만들었으면 적어 둔 것을 그대로 남긴다: 지우지 않는다
        this.note += `. 하던 작업을 옮기지 못함 (${(e as Error).message}). 적어 둔 것: ${host.journal}`;
      }
    })().finally(() => {this.moving = null;});
    void this.moving.then(() => this.o.reload());
  }

  /** 이어서 저장할 파일과 엔진 안에서 쓸 이름. 이름이 같아야 그 파일에 다시 쓴다 */
  private target(file: string | null | undefined): {path: string; name: string} {
    return file && this.o.isChosen(file) ? {path: file, name: path.basename(file)} : {path: '', name: 'work.prism'};
  }

  private newRescuedPath(): string {
    fs.mkdirSync(this.rescuedDir, {recursive: true});
    const old = fs.readdirSync(this.rescuedDir).filter((f) => f.endsWith('.prism')).sort().reverse();
    for (const f of old.slice(KEEP_RESCUED - 1)) fs.rmSync(path.join(this.rescuedDir, f), {force: true});
    return path.join(this.rescuedDir, `${new Date().toISOString().replace(/[:.]/g, '-')}.prism`);
  }

  /** 사람이 엔진을 바꾼다. work는 지금 하던 작업(페이지가 사본으로 저장해 넘긴다) */
  async switchTo(kind: EngineKind, work: WorkToCarry | null): Promise<void> {
    if (work) {
      const file = this.newRescuedPath();
      try {
        if (work.from !== undefined) {
          if (!this.host) throw new Error('네이티브 엔진이 켜져 있지 않음');
          await fs.promises.copyFile(this.host.resolve(work.from), file, fs.constants.COPYFILE_FICLONE);
        } else await fs.promises.writeFile(file, work.bytes ?? new Uint8Array());
      } catch (e) {
        fs.rmSync(file, {force: true});
        throw new Error(`하던 작업을 옮기지 못해 엔진을 바꾸지 않음: ${(e as Error).message}`);
      }
      this.carried = {file, work: {...this.target(work.target), dirty: work.dirty}};
    }
    fs.mkdirSync(this.o.userData, {recursive: true});
    fs.writeFileSync(this.prefFile, JSON.stringify({engine: kind}));
    this.picked = kind;
    this.broken = false;
    this.note = '';
    const host = this.host;
    this.host = null;
    await host?.stop({carried: !!work});
    this.o.reload();
  }

  /** 옮겨 온 작업을 한 번 넘긴다. 파일은 되살린 것만 남긴다(다시 죽어도 잃지 않게) */
  async takeCarried(): Promise<CarriedWork | null> {
    const c = this.carried;
    if (!c) return null;
    if (this.host?.alive) {
      const placed = path.join(this.host.root, 'work', 'carried', c.work.name);
      await fs.promises.mkdir(path.dirname(placed), {recursive: true});
      await fs.promises.copyFile(c.file, placed, fs.constants.COPYFILE_FICLONE);
      return {...c.work, files: [], placed};
    }
    return {...c.work, files: [{rel: c.work.name, bytes: new Uint8Array(await fs.promises.readFile(c.file))}]};
  }

  /** 페이지가 옮겨 온 작업을 열었는지 알린다. 못 열었으면 파일이 남은 자리를 돌려준다 */
  carriedOpened(ok: boolean): string | null {
    const c = this.carried;
    this.carried = null;
    if (!c) return null;
    if (ok && !c.work.kept) fs.rmSync(c.file, {force: true});
    return ok ? null : c.file;
  }

  // ---- 웹 엔진의 자료(설정, 내 에셋)를 네이티브 자료 폴더로 한 번 옮긴다

  private get importedMark(): string {return path.join(this.o.userData, 'web-data-imported');}
  /** 네이티브로 켜는데 아직 옮긴 적이 없는가 */
  needsWebData(): boolean {
    return this.wanted() === 'native' && !this.broken && !this.host && !fs.existsSync(this.importedMark);
  }
  /** 없는 파일만 쓴다: 네이티브 쪽에 이미 있는 것은 그대로 둔다 */
  importWebData(files: {rel: string; bytes: Uint8Array}[], dir = engineDataDir()): number {
    let n = 0;
    for (const f of files) {
      const to = path.resolve(dir, f.rel);
      if (!isInside(path.resolve(dir), to) || fs.existsSync(to)) continue;
      fs.mkdirSync(path.dirname(to), {recursive: true});
      fs.writeFileSync(to, f.bytes, {flag: 'wx'});
      ++n;
    }
    fs.mkdirSync(this.o.userData, {recursive: true});
    fs.writeFileSync(this.importedMark, '');
    return n;
  }

  /** 앱을 끝낼 때: 호스트가 저장 안 한 작업을 복구 파일에 다 적을 때까지 기다린다 */
  async close(): Promise<void> {
    this.closed = true;
    await this.host?.stop();
    this.host = null;  // 다 끝난 뒤에: main은 이것으로 앱을 끝내도 되는지 본다
  }
}
