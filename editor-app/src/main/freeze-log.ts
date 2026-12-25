// 멈춤 기록: 에디터가 멈췄을 때 무엇을 하고 있었는지 사용자 폴더의 logs/에 남긴다. 밖으로 보내지 않는다.
// - 적는 것: 시각, 명령 이름, 걸린 시간, 프로세스가 끝난 까닭과 코드. 명령 인자, 씬 내용, 파일 경로는 적지 않는다.
// - 도는 명령은 공유 메모리에 두고 감시 스레드가 본다. 네이티브 엔진처럼 main까지 막혀도 "아직 도는 중"이 남는다.
// - 화면(페이지)이 막힌 것은 main이 물음(ping)을 보내 답이 늦는지로 안다.
import {appendFileSync, mkdirSync, renameSync, rmSync, statSync} from 'node:fs';
import * as path from 'node:path';
import {Worker} from 'node:worker_threads';

export const SLOW_MS = 500;
const NAME_MAX = 64;
/** 공유 메모리: Int32 [도는 차례 번호(0이면 없음), 이름 길이], Float64 시작 시각, 이름(ASCII) */
const HEAD = 16;

export interface FreezeLogOptions {
  slowMs?: number;
  maxBytes?: number;
  /** 지금 파일까지 모두 몇 개 */
  keep?: number;
}

/** 페이지가 보낸 글이 그대로 파일에 들어가지 않게, 명령 이름 꼴만 받는다 */
export const commandName = (v: unknown): string => typeof v === 'string' && v.length <= NAME_MAX && /^[A-Za-z0-9.]+$/.test(v) ? v : '?';
const word = (v: unknown): string => String(v ?? '').replace(/[^A-Za-z0-9 ._-]/g, '').slice(0, 40) || '?';
const sec = (ms: number) => `${(ms / 1000).toFixed(1)}초`;

/** 오류 글에서 종류만 뽑는다. 글에는 경로나 씬 이름이 들어 있을 수 있어 그대로 적지 않는다 */
export function errorKind(message: unknown): string {
  const m = String(message);
  const type = /\b(RuntimeError|RangeError|TypeError|ReferenceError|SyntaxError|OutOfMemoryError)\b/.exec(m)?.[1] ?? 'Error';
  const why = [[/out of memory|OOM|enlarge memory/i, '메모리 부족'], [/abort/i, '엔진 중단'], [/unreachable/i, 'unreachable'],
    [/out of bounds/i, '메모리 밖 접근'], [/call stack/i, '스택 넘침']].find(([re]) => (re as RegExp).test(m))?.[1];
  return why ? `${type} (${why as string})` : type;
}

/** 감시 스레드. 기다리는 시간을 두 배로 늘려 가며 적어, 끝나지 않는 명령도 파일을 채우지 않는다 */
const WATCHER = `
const {workerData: d} = require('node:worker_threads');
const {appendFileSync} = require('node:fs');
const head = new Int32Array(d.shared, 0, 2), start = new Float64Array(d.shared, 8, 1), name = new Uint8Array(d.shared, ${HEAD});
let seen = 0, next = d.slowMs;
setInterval(() => {
  const seq = Atomics.load(head, 0);
  if (!seq) return;
  if (seq !== seen) {seen = seq; next = d.slowMs;}
  const ms = Date.now() - start[0];
  if (ms < next) return;
  const text = Buffer.from(name.slice(0, head[1])).toString('latin1');
  if (Atomics.load(head, 0) !== seq) return;
  while (next <= ms) next *= 2;
  try {appendFileSync(d.file, new Date().toISOString() + ' 명령 도는 중 ' + text + ' ' + (ms / 1000).toFixed(1) + '초째\\n');} catch {}
}, Math.min(250, d.slowMs / 2));
`;

export class FreezeLog {
  readonly file: string;
  private readonly slowMs: number;
  private readonly maxBytes: number;
  private readonly keep: number;
  private readonly shared = new SharedArrayBuffer(HEAD + NAME_MAX);
  private readonly head = new Int32Array(this.shared, 0, 2);
  private readonly start = new Float64Array(this.shared, 8, 1);
  private readonly name = Buffer.from(this.shared, HEAD);
  private readonly worker: Worker;
  private seq = 0;
  private running = '';
  private last: {name: string; at: number} | null = null;
  private readonly errors = new Map<string, number>();
  // 화면 물음: 답을 기다리기 시작한 때
  private asked = 0;
  private warnAt = 0;
  private tickAt = 0;

  constructor(readonly dir: string, opts: FreezeLogOptions = {}) {
    this.slowMs = opts.slowMs ?? SLOW_MS;
    this.maxBytes = opts.maxBytes ?? 512 * 1024;
    this.keep = opts.keep ?? 4;
    this.file = path.join(dir, 'freeze.log');
    try {mkdirSync(dir, {recursive: true});} catch { /* 못 쓰면 write가 조용히 넘어간다 */ }
    this.worker = new Worker(WATCHER, {eval: true, workerData: {shared: this.shared, file: this.file, slowMs: this.slowMs}});
    this.worker.on('error', () => {});
    this.worker.unref();
  }

  /** 한 줄. 기록을 못 해도 에디터는 그대로 돈다 */
  write(text: string): void {
    try {
      let size = 0;
      try {size = statSync(this.file).size;} catch { /* 아직 없음 */ }
      if (size >= this.maxBytes) this.rotate();
      appendFileSync(this.file, `${new Date().toISOString()} ${text}\n`);
    } catch { /* 디스크가 찼거나 권한이 없음 */ }
  }

  private rotate(): void {
    const old = (n: number) => path.join(this.dir, `freeze.${n}.log`);
    rmSync(old(this.keep - 1), {force: true});
    for (let n = this.keep - 2; n >= 1; --n) try {renameSync(old(n), old(n + 1));} catch { /* 없음 */ }
    renameSync(this.file, old(1));
  }

  begin(command: unknown): void {
    this.running = commandName(command);
    this.head[1] = this.name.write(this.running, 'latin1');
    this.start[0] = Date.now();
    this.seq = this.seq % 0x7ffffffe + 1;
    Atomics.store(this.head, 0, this.seq);
  }

  end(command: unknown, ms: unknown): void {
    Atomics.store(this.head, 0, 0);
    this.running = '';
    const name = commandName(command);
    this.last = {name, at: Date.now()};
    if (typeof ms === 'number' && ms >= this.slowMs) this.write(`느린 명령 ${name} ${Math.round(ms)} ms`);
  }

  /** 명령 표시 하나 (ms < 0이면 시작) */
  mark(command: unknown, ms: unknown): void {
    if (typeof ms === 'number' && ms < 0) this.begin(command);
    else this.end(command, ms);
  }

  /** 막고 도는 일 하나를 시작과 끝으로 감싼다 */
  around<T>(command: string, fn: () => T): T {
    const t0 = performance.now();
    this.begin(command);
    try {return fn();} finally {this.end(command, performance.now() - t0);}
  }

  /** 네이티브 3D 뷰 한 프레임. 도는 동안만 표시하고 바로 앞 명령은 그대로 둔다 */
  frame<T>(fn: () => T): T {
    this.begin('frame');
    try {return fn();} finally {
      Atomics.store(this.head, 0, 0);
      this.running = '';
    }
  }

  private doing(): string {
    if (this.running) return `도는 명령 ${this.running}`;
    return this.last ? `바로 앞 명령 ${this.last.name} (${sec(Date.now() - this.last.at)} 전)` : '부른 명령 없음';
  }

  /** 페이지가 잰 긴 일 (명령 밖에서 막힌 것까지) */
  longTask(ms: unknown): void {
    if (typeof ms === 'number' && ms >= this.slowMs) this.write(`화면 막힘 ${Math.round(ms)} ms, ${this.doing()}`);
  }

  /** 페이지에서 잡히지 않은 오류. 프레임마다 되풀이될 수 있어 같은 종류는 1분에 한 번만 */
  pageError(message: unknown, now = Date.now()): void {
    const kind = errorKind(message);
    if (now - (this.errors.get(kind) ?? -Infinity) < 60_000) return;
    this.errors.set(kind, now);
    this.write(`화면 오류 ${kind}, ${this.doing()}`);
    if (/중단|부족/.test(kind)) {  // 멈춘 엔진은 끝을 알리지 않는다
      Atomics.store(this.head, 0, 0);
      this.running = '';
    }
  }

  /**
   * everyMs마다 부른다. 새 물음을 보내야 하면 참. 답이 없으면 기다린 시간을 두 배로 늘려 가며 적는다.
   * 이 타이머 자체가 크게 늦었으면(잠자기, main이 막힘) 화면 탓이 아니므로 새로 센다.
   */
  tick(everyMs: number, now = Date.now()): boolean {
    const late = this.tickAt > 0 && now - this.tickAt > everyMs * 2;
    this.tickAt = now;
    if (!this.asked || late) {
      this.asked = now;
      this.warnAt = everyMs;
      return true;
    }
    const waited = now - this.asked;
    if (waited >= this.warnAt) {
      this.write(`화면 답 없음 ${sec(waited)}째, ${this.doing()}`);
      while (this.warnAt <= waited) this.warnAt *= 2;
    }
    return false;
  }

  /** 페이지의 답. everyMs보다 오래 걸렸으면 풀렸다고 적는다 */
  answered(everyMs: number, now = Date.now()): void {
    if (this.asked && now - this.asked >= everyMs) this.write(`화면 다시 답함, ${sec(now - this.asked)} 만에`);
    this.asked = 0;
  }

  /** 프로세스가 끝남 등. 까닭은 정해진 짧은 낱말만 */
  gone(what: string, reason: unknown, code: unknown): void {
    this.write(`${what} 끝남: ${word(reason)}, 코드 ${Number(code)}, ${this.doing()}`);
    Atomics.store(this.head, 0, 0);
    this.running = '';
    this.asked = 0;
  }

  close(): void {
    void this.worker.terminate();
  }
}
