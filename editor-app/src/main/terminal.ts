// 터미널 창의 셸: 지금 연 프로젝트 폴더에서 사용자의 셸을 띄우고 글자를 페이지와 주고받는다.
// 셸은 main이 쥐고 있어, 엔진을 바꾸느라 페이지를 다시 읽어도 돌던 AI CLI가 끊기지 않는다(지난 글은 backlog로 다시 그린다).
// 의사 터미널은 node-pty(MIT, https://github.com/microsoft/node-pty)를 쓴다.
import {chmodSync, statSync} from 'node:fs';
import {homedir} from 'node:os';
import * as path from 'node:path';
import type {IPty} from 'node-pty';
import type {TerminalSession} from '../app/platform.js';

export type PtyModule = Pick<typeof import('node-pty'), 'spawn'>;

/** 네이티브 모듈이라 묶지 않고 폴더째 읽는다(개발판은 node_modules, 설치판은 resources). 처음 셸을 열 때만 부른다 */
export function loadPty(dir: string): PtyModule {
  // 맥용으로 받아 온 spawn-helper에는 실행 권한이 빠져 있다. 포장할 때는 package.mjs가 고친다
  if (process.platform === 'darwin') {
    const helper = path.join(dir, 'prebuilds', `darwin-${process.arch}`, 'spawn-helper');
    try {if (!(statSync(helper).mode & 0o100)) chmodSync(helper, 0o755);} catch { /* 없으면 아래에서 까닭이 나온다 */ }
  }
  return require(dir) as PtyModule;
}

/** 셸을 띄울 폴더: 연 프로젝트가 있는 곳. 저장 전이거나 폴더가 없어졌으면 홈 */
export function projectFolder(document: string | null, home = homedir()): string {
  if (!document) return home;
  const dir = path.dirname(document);
  try {return statSync(dir).isDirectory() ? dir : home;} catch {return home;}
}

/** 맥·리눅스는 로그인 셸: 화면에서 켠 앱의 짧은 PATH 대신 사용자가 셸 설정에 적은 PATH로 claude 같은 명령을 찾는다.
 *  윈도우는 cmd: 기본 설정의 PowerShell은 npm이 깐 명령(.ps1)을 막는다 */
export function shellCommand(env: NodeJS.ProcessEnv, platform: string = process.platform): {file: string; args: string[]} {
  if (platform === 'win32') return {file: env.COMSPEC || 'cmd.exe', args: []};
  return {file: env.SHELL || (platform === 'darwin' ? '/bin/zsh' : '/bin/bash'), args: ['-l']};
}

export function shellEnv(from: NodeJS.ProcessEnv, platform: string = process.platform): Record<string, string> {
  const env: Record<string, string> = {};
  const appDir = from.APPDIR;
  for (const [k, v] of Object.entries(from)) {
    if (v === undefined || /^(ELECTRON_RUN_AS_NODE|CHROME_DESKTOP)$/.test(k) || (appDir && /^(APPDIR|APPIMAGE|ARGV0|OWD)$/.test(k))) continue;
    // AppImage가 앞에 끼운 자기 폴더를 뺀다(남의 프로그램이 앱의 라이브러리를 읽지 않게)
    const value = appDir && v.includes(appDir) ? v.split(':').filter((p) => !p.startsWith(appDir)).join(':') : v;
    if (value || !v) env[k] = value;
  }
  Object.assign(env, {TERM: 'xterm-256color', COLORTERM: 'truecolor', TERM_PROGRAM: 'prism-engine'});
  // 화면에서 켠 앱에는 언어 설정이 없어 한글이 깨진다
  if (platform !== 'win32' && !env.LC_ALL && !env.LC_CTYPE && !env.LANG) env.LANG = platform === 'darwin' ? 'en_US.UTF-8' : 'C.UTF-8';
  return env;
}

const BACKLOG = 200_000;
/** 페이지가 아직 못 그린 글자가 이만큼 쌓이면 셸을 멈춰 두고, 줄면 다시 읽는다 */
const HIGH = 400_000, LOW = 100_000;
const clampSize = (n: unknown, fallback: number) => Math.min(1000, Math.max(2, Math.floor(Number(n)) || fallback));

export interface TerminalOptions {
  load(): PtyModule;
  folder(): string;
  onData(id: number, text: string): void;
  onExit(id: number, code: number): void;
  env?: NodeJS.ProcessEnv;
}

interface Shell {pty: IPty; title: string; cwd: string; backlog: string; waiting: number; paused: boolean}

export class Terminals {
  private shells = new Map<number, Shell>();
  private seq = 0;
  /** 아직 끝나지 않은 셸 전부(닫으라고 한 것도). 끝났다는 알림이 앱이 정리되는 중에 오면 node-pty가 앱을 죽인다 */
  private alive = new Map<IPty, Promise<void>>();
  constructor(private o: TerminalOptions) {}

  open(cols: unknown, rows: unknown, title: unknown = '셸'): {id: number; cwd: string} {
    const env = this.o.env ?? process.env, cwd = this.o.folder(), {file, args} = shellCommand(env);
    const pty = this.o.load().spawn(file, args, {name: 'xterm-256color', cols: clampSize(cols, 80), rows: clampSize(rows, 24), cwd, env: shellEnv(env)});
    const id = ++this.seq, s: Shell = {pty, title: String(title), cwd, backlog: '', waiting: 0, paused: false};
    this.shells.set(id, s);
    this.alive.set(pty, new Promise((done) => pty.onExit(() => {
      this.alive.delete(pty);
      done();
    })));
    pty.onData((text) => {
      s.backlog = (s.backlog + text).slice(-BACKLOG);
      s.waiting += text.length;
      if (!s.paused && s.waiting > HIGH) {
        s.paused = true;
        pty.pause();
      }
      this.o.onData(id, text);
    });
    pty.onExit(({exitCode}) => {
      if (this.shells.delete(id)) this.o.onExit(id, exitCode);
    });
    return {id, cwd};
  }

  /** 켜져 있는 셸들. 다시 읽은 페이지가 이어받는다 */
  list(): TerminalSession[] {
    return [...this.shells].map(([id, s]) => {
      s.waiting = 0;
      this.resume(s);
      return {id, title: s.title, cwd: s.cwd, backlog: s.backlog};
    });
  }

  write(id: unknown, text: unknown) {
    if (typeof text === 'string') this.shells.get(Number(id))?.pty.write(text);
  }

  resize(id: unknown, cols: unknown, rows: unknown) {
    try {this.shells.get(Number(id))?.pty.resize(clampSize(cols, 80), clampSize(rows, 24));} catch { /* 막 끝난 셸 */ }
  }

  /** 페이지가 n글자를 다 그렸다 */
  ack(id: unknown, n: unknown) {
    const s = this.shells.get(Number(id));
    if (!s) return;
    s.waiting = Math.max(0, s.waiting - (Number(n) || 0));
    if (s.waiting < LOW) this.resume(s);
  }

  close(id: unknown) {
    const s = this.shells.get(Number(id));
    if (!s) return;
    this.shells.delete(Number(id));
    this.resume(s);
    try {s.pty.kill();} catch { /* 이미 끝남 */ }
  }

  closeAll() {
    for (const id of [...this.shells.keys()]) this.close(id);
  }

  /** 끝나지 않은 셸이 있는가 */
  get busy() {return this.alive.size > 0;}

  /** 앱을 끄기 전에: 모두 닫고 정말 끝날 때까지 기다린다. 버티는 셸은 ms 뒤에 강제로 끝낸다 */
  async finish(ms = 1500): Promise<void> {
    this.closeAll();
    for (const force of [true, false]) {
      if (!this.busy) return;
      let timer: NodeJS.Timeout | undefined;
      await Promise.race([Promise.all(this.alive.values()), new Promise((r) => {timer = setTimeout(r, ms);})]);
      clearTimeout(timer);
      if (force) for (const pty of this.alive.keys()) try {pty.kill(process.platform === 'win32' ? undefined : 'SIGKILL');} catch { /* 이미 끝남 */ }
    }
  }

  private resume(s: Shell) {
    if (!s.paused) return;
    s.paused = false;
    s.pty.resume();
  }
}
