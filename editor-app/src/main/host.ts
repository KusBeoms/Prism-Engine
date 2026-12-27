// 네이티브 엔진 호스트(prism_editor_host)를 띄우고 말을 잇는다.
// - 명령: 관 두 개로 한 줄 JSON. 페이지의 엔진 명령은 동기라(웹 판과 같은 Engine 접점), main이 관에 쓰고 답 한 줄을 막고 읽는다.
// - 그림: 다 그리면 따로 둔 관으로 알리고, 픽셀(머리 16바이트 + RGBA)은 맥·리눅스는 소켓(fd 3)으로, 윈도우는 번갈아 쓰는 파일 둘로 온다.
//   맥에서 파일을 프레임마다 덮어쓰면 디스크로 나가는 것이 밀려 100 ms 넘게 막힌다.
//   main은 그 관을 막지 않고 기다려, 그리는 동안 창과 메뉴가 멈추지 않는다.
// - 파일: 네이티브 엔진은 진짜 디스크를 쓴다. 엔진 FS 대신 이번 실행의 임시 폴더(root) 안만 페이지에 내준다.
// 관: 맥·리눅스는 이름 있는 관(FIFO, main이 만든다), 윈도우는 \\.\pipe\ 이름 있는 파이프(호스트가 만든다).
import {spawn, execFile, execFileSync, type ChildProcess} from 'node:child_process';
import {randomBytes} from 'node:crypto';
import * as fs from 'node:fs';
import * as os from 'node:os';
import * as path from 'node:path';
import type {Readable} from 'node:stream';

export interface HostFrame {seq: number; width: number; height: number; pixels: Uint8Array}

const windows = process.platform === 'win32';
const EXE = windows ? 'prism_editor_host.exe' : 'prism_editor_host';

/** 호스트 실행 파일: PRISM_HOST_EXE, 설치한 앱이면 앱 안(resources/host), 아니면 저장소의 네이티브 빌드 */
export function findHostExe(appRoot: string, resources?: string): string | null {
  const env = process.env.PRISM_HOST_EXE;
  if (env) return fs.existsSync(env) ? path.resolve(env) : null;
  const places = resources ? [path.join(resources, 'host', EXE)]
    : ['native-release', 'native', 'mac'].flatMap((preset) => ['engine/apps/host', 'engine/apps/host/Release']
      .map((sub) => path.resolve(appRoot, '..', 'build', preset, sub, EXE)));
  return places.find((p) => fs.existsSync(p)) ?? null;
}

/** 호스트에 줄 환경: 앱에 함께 넣은 셰이더 번역기(naga)와 글꼴(리눅스)을 알린다. 사람이 정한 것이 앞선다 */
export function hostEnv(exe: string, env: NodeJS.ProcessEnv = process.env): NodeJS.ProcessEnv {
  const beside = (name: string) => {
    const p = path.join(path.dirname(exe), name);
    return fs.existsSync(p) ? p : undefined;
  };
  // 윈도우: Vulkan 로더(vulkan-1.dll)는 그래픽 드라이버가 깐 것을 먼저, 없으면 Electron에 든 것을 쓴다. 아예 없으면 시스템이 오류 창을 띄운다
  if (windows) {
    const key = Object.keys(env).find((k) => k.toUpperCase() === 'PATH') ?? 'PATH';
    env = {...env, [key]: `${env[key] ?? ''};${path.dirname(process.execPath)}`};
  }
  const naga = env.PRISM_NAGA ?? beside(windows ? 'naga.exe' : 'naga'), font = env.PRISM_FONT ?? beside('ui.ttf');
  return {...env, ...(naga ? {PRISM_NAGA: naga} : {}), ...(font ? {PRISM_FONT: font} : {}),
    ...(env.PRISM_EDITOR_HIDDEN === '1' ? {SDL_AUDIO_DRIVER: 'dummy'} : {})};  // 숨긴 시험은 소리도 내지 않는다
}

/** 호스트가 끝난 까닭을 사람이 읽을 글로 */
export function exitReason(code: number | null, signal: string | null, stderr: string): string {
  const said = stderr.trim().split('\n').filter((l) => l.startsWith('[host]')).at(-1)?.replace(/^\[host\]\s*/, '');
  if (code === 0xc0000135 || code === -1073741515 || code === 127 || /Library not loaded|error while loading shared libraries/.test(stderr))
    return '필요한 라이브러리가 없음 (그래픽 드라이버를 새로 깔면 풀릴 수 있음)';
  const how = signal ? `신호 ${signal}` : `코드 ${code}`;
  return code === 3 && said ? said : `엔진이 갑자기 끝남 (${how})`;
}

const sleep = (ms: number) => new Promise((r) => setTimeout(r, ms));

export class HostProcess {
  readonly root: string;  // 페이지에 내주는 파일 자리 (엔진 FS 대신)
  /** 저장 안 한 작업을 호스트가 때때로 적어 두는 파일. 갑자기 끝나면 rescue가 읽는다 */
  readonly journal: string;
  private child: ChildProcess | null = null;
  private fdIn = -1;
  private fdOut = -1;
  private fdFrames = -1;
  private buf = Buffer.alloc(0);
  private frameBuf = Buffer.alloc(0);
  private next = 1;
  private frameTail: Promise<unknown> = Promise.resolve();
  private readonly framesPath: string;
  private readonly pixels = [Buffer.alloc(0), Buffer.alloc(0)];  // 번갈아 쓴다: 앞 그림을 페이지로 넘기는 동안 다음 것이 덮지 않게
  private socket: Readable | null = null;
  private wake: (() => void) | null = null;
  private stderr = '';
  private dead = '';
  private stopping = false;

  private constructor(readonly exe: string, private readonly dir: string, private readonly onLost: (why: string) => void) {
    this.root = path.join(dir, 'fs');
    this.journal = path.join(dir, 'work.json');
    this.framesPath = path.join(dir, 'frame');
  }

  /** 띄우고 말이 통할 때까지 기다린다. 못 띄우면 까닭을 담아 던진다. 뒤에 갑자기 끝나면 onLost를 한 번 부른다 */
  static async start(exe: string, opts: {args?: string[]; dir?: string; timeoutMs?: number; onLost?: (why: string) => void} = {}): Promise<HostProcess> {
    const h = new HostProcess(exe, opts.dir ?? fs.mkdtempSync(path.join(os.tmpdir(), 'prism-host-')), opts.onLost ?? (() => {}));
    try {
      await h.open(opts.args ?? ['--need-gpu'], opts.timeoutMs ?? 60_000);
      return h;
    } catch (e) {
      h.stopping = true;
      h.dead ||= (e as Error).message;
      h.child?.kill('SIGKILL');
      h.closeAll();
      h.cleanup();
      throw new Error(h.dead);
    }
  }

  private async open(args: string[], timeoutMs: number): Promise<void> {
    fs.mkdirSync(this.root, {recursive: true});
    const base = windows ? `\\\\.\\pipe\\prism-${process.pid}-${randomBytes(12).toString('hex')}-` : this.dir + path.sep;
    const [inPath, outPath, donePath] = ['in', 'out', 'done'].map((n) => base + n);
    if (!windows) execFileSync('mkfifo', ['-m', '600', inPath, outPath, donePath]);
    const child = spawn(this.exe, ['--in', inPath, '--out', outPath, '--frames', windows ? this.framesPath : 'fd:3', '--frame-out', donePath, '--journal', this.journal, ...args],
      {stdio: windows ? ['ignore', 'ignore', 'pipe'] : ['ignore', 'ignore', 'pipe', 'pipe'], windowsHide: true,
        env: hostEnv(this.exe)});
    this.child = child;
    if (!windows) {
      this.socket = child.stdio[3] as Readable;
      for (const e of ['readable', 'end', 'close', 'error']) this.socket.on(e, () => this.wake?.());
    }
    child.stderr!.setEncoding('utf8').on('data', (s: string) => {
      this.stderr = (this.stderr + s).slice(-8192);
      process.stderr.write(s);
    });
    child.on('error', (e) => this.lost(`실행하지 못함: ${e.message}`));
    child.on('close', (code, signal) => this.lost(exitReason(code, signal, this.stderr)));
    // 호스트가 준비되면 관을 연다. 그 앞에 죽을 수 있으니 막고 기다리지 않는다
    const until = Date.now() + timeoutMs;
    const open = async (file: string, flags: string | number) => {
      for (;;) {
        if (this.dead) throw new Error(this.dead);
        if (Date.now() > until) throw new Error(`${timeoutMs / 1000}초 안에 준비되지 않음`);
        try {
          return fs.openSync(file, flags);
        } catch (e) {
          const code = (e as NodeJS.ErrnoException).code;
          if (code !== 'ENXIO' && code !== 'ENOENT' && code !== 'EBUSY') throw e;
          await sleep(5);
        }
      }
    };
    this.fdIn = await open(inPath, windows ? 'r+' : fs.constants.O_WRONLY | fs.constants.O_NONBLOCK);
    if (!windows) {  // 큰 요청이 잘리지 않게 막는 쓰기로 다시 연다 (호스트가 읽고 있어 바로 열린다)
      const blocking = fs.openSync(inPath, 'w');
      fs.closeSync(this.fdIn);
      this.fdIn = blocking;
    }
    // 윈도우의 호스트는 앞의 관이 이어진 뒤에야 다음 관을 만든다: 하나하나 생길 때까지 기다린다
    this.fdOut = await open(outPath, windows ? 'r+' : 'r');
    this.fdFrames = await open(donePath, windows ? 'r+' : 'r');
    this.ready = true;
  }

  get alive(): boolean {return !this.dead;}

  private lost(why: string): void {
    const first = !this.dead;
    this.dead ||= why;
    if (this.stopping) return this.cleanup();
    if (!this.ready) return;  // 뜨기 전에 죽은 것은 start가 던져 알린다
    if (first || !this.told) {
      this.told = true;
      this.dead = why;  // 관이 닫힌 것을 먼저 봤으면 까닭을 바로잡는다
      this.onLost(why);
    }
  }
  private told = false;
  private ready = false;

  private send(req: Record<string, unknown>): number {
    if (this.dead) throw new Error(this.dead);
    const id = this.next++;
    const line = Buffer.from(JSON.stringify({id, ...req}) + '\n');
    try {
      for (let at = 0; at < line.length;) at += fs.writeSync(this.fdIn, line, at);
    } catch (e) {
      this.dead ||= `엔진 호스트에 쓰지 못함: ${(e as Error).message}`;
      throw new Error(this.dead);
    }
    return id;
  }

  /** 요청 하나를 보내고 답을 기다린다 (막는다) */
  request(req: Record<string, unknown>): unknown {
    const id = this.send(req);
    const chunk = Buffer.alloc(1 << 16);
    for (;;) {
      const nl = this.buf.indexOf(10);
      if (nl >= 0) {
        const line = this.buf.subarray(0, nl).toString('utf8');
        this.buf = this.buf.subarray(nl + 1);
        const msg = JSON.parse(line) as {id: number; reply: unknown};
        if (msg.id === id) return msg.reply;
        continue;  // 늦게 온 지난 답은 버린다
      }
      // 큰 답은 여러 조각으로 온다: 줄이 끝날 때까지 모아 한 번만 잇는다
      const parts = [this.buf];
      for (;;) {
        const n = fs.readSync(this.fdOut, chunk, 0, chunk.length, null);
        if (n <= 0) {
          this.dead ||= '엔진 호스트가 답 없이 닫힘';
          throw new Error(this.dead);
        }
        parts.push(Buffer.from(chunk.subarray(0, n)));
        if (chunk.subarray(0, n).includes(10)) break;
      }
      this.buf = Buffer.concat(parts);
    }
  }

  call(name: string, args: unknown, origin: string): unknown {
    return this.request({call: name, args: args ?? {}, origin});
  }

  private readFrames(chunk: Buffer): Promise<number> {
    return new Promise((ok, bad) => fs.read(this.fdFrames, chunk, 0, chunk.length, null, (e, n) => (e ? bad(e) : ok(n))));
  }

  /** 한 프레임을 그리게 하고 그림을 받는다. main을 막지 않는다. 겹쳐 불러도 차례대로 답한다 */
  frame(width: number, height: number, ratio: number, dt: number, input: unknown[]): Promise<HostFrame | {error: string}> {
    let id: number;
    try {
      id = this.send({frame: {width, height, ratio, dt}, input});
    } catch (e) {
      return Promise.resolve({error: (e as Error).message});
    }
    const run = this.frameTail.then(() => this.takeFrame(id));
    this.frameTail = run.catch(() => {});
    return run.catch((e: Error) => ({error: e.message}));
  }

  private async takeFrame(id: number): Promise<HostFrame | {error: string}> {
    const chunk = Buffer.alloc(4096);
    let nl: number;
    while ((nl = this.frameBuf.indexOf(10)) < 0) {
      if (this.fdFrames < 0) throw new Error(this.dead || '엔진 호스트를 멈춤');
      const n = await this.readFrames(chunk);
      if (n <= 0) {
        this.dead ||= '엔진 호스트가 답 없이 닫힘';
        throw new Error(this.dead);
      }
      this.frameBuf = Buffer.concat([this.frameBuf, chunk.subarray(0, n)]);
    }
    const msg = JSON.parse(this.frameBuf.subarray(0, nl).toString('utf8')) as
      {id: number; reply: {ok: boolean; seq: number; width: number; height: number; error?: string}};
    this.frameBuf = this.frameBuf.subarray(nl + 1);
    if (msg.id !== id) throw new Error('그림 차례가 맞지 않음');
    const r = msg.reply;
    if (!r.ok) return {error: r.error ?? '그리지 못함'};
    const size = 16 + r.width * r.height * 4;
    if (this.pixels[r.seq & 1].length < size) this.pixels[r.seq & 1] = Buffer.allocUnsafeSlow(size);
    const b = this.pixels[r.seq & 1];
    if (this.socket) await this.readSocket(this.socket, b, size);
    else if (!await this.readFile(b, size, r.seq)) return {error: '그림 파일이 짧음'};
    if (b.toString('latin1', 0, 4) !== 'PRFM' || b.readUInt32LE(4) !== r.seq || b.readUInt32LE(8) !== r.width || b.readUInt32LE(12) !== r.height)
      return {error: '그림이 맞지 않음'};
    return {seq: r.seq, width: r.width, height: r.height, pixels: new Uint8Array(b.buffer, b.byteOffset + 16, size - 16)};
  }

  private async readSocket(from: Readable, to: Buffer, size: number): Promise<void> {
    for (let at = 0; at < size;) {
      const piece = from.read(Math.min(size - at, from.readableLength) || undefined) as Buffer | null;
      if (piece) {
        at += piece.copy(to, at);
        continue;
      }
      if (from.destroyed || from.readableEnded) throw new Error(this.dead || '엔진 호스트가 그림을 보내다 끝남');
      await new Promise<void>((r) => {this.wake = r;});
      this.wake = null;
    }
  }

  private async readFile(to: Buffer, size: number, seq: number): Promise<boolean> {
    const file = await fs.promises.open(`${this.framesPath}.${seq & 1}`, 'r');
    try {
      for (let at = 0; at < size;) {
        const {bytesRead} = await file.read(to, at, size - at, at);
        if (bytesRead <= 0) return false;
        at += bytesRead;
      }
    } finally {
      await file.close();
    }
    return true;
  }

  /** 페이지가 준 경로(엔진이 받는 진짜 경로)가 이 실행의 파일 자리 안인지 본다 (밖이면 던진다) */
  resolve(p: string): string {
    const full = path.resolve(p);
    if (full !== this.root && !full.startsWith(this.root + path.sep)) throw new Error(`파일 자리 밖: ${p}`);
    return full;
  }

  private closeAll(): void {
    for (const fd of [this.fdIn, this.fdOut, this.fdFrames]) if (fd >= 0) try {fs.closeSync(fd);} catch {/* 닫힘 */}
    this.fdIn = this.fdOut = this.fdFrames = -1;
  }

  /** 이 실행의 임시 폴더를 지운다 (rescue가 끝난 뒤에) */
  cleanup(): void {
    try {
      fs.rmSync(this.dir, {recursive: true, force: true, maxRetries: 3});
    } catch {/* 다음에 운영체제가 치운다 */}
  }

  /**
   * 끝내라고 하고 끝날 때까지 기다린다: 호스트가 저장 안 한 작업을 복구 파일에 적을 시간을 준다.
   * waitMs를 넘기면 강제로 끝낸다. carried면 작업을 이미 옮겨 복구 파일을 남기지 않는다.
   */
  async stop({waitMs = 10_000, carried = false} = {}): Promise<void> {
    if (this.stopping) return;
    this.stopping = true;
    const child = this.child;
    if (!this.dead) {
      try {this.send({quit: true, carried});} catch {/* 이미 닫힘 */}
      const gone = new Promise<void>((r) => child?.once('close', () => r()));
      const timer = setTimeout(() => child?.kill('SIGKILL'), waitMs);
      await gone;
      clearTimeout(timer);
    }
    this.dead ||= '엔진 호스트를 멈춤';
    await this.frameTail;
    this.closeAll();
    this.cleanup();
  }
}

/** 갑자기 끝난 호스트가 적어 둔 작업(journal)을 프로젝트 파일 하나로 만든다. 화면 없이 도는 새 호스트가 한다. 적어 둔 것이 없으면 거짓 */
export async function rescueWork(exe: string, journal: string, out: string): Promise<boolean> {
  if (!fs.existsSync(journal)) return false;
  await new Promise<void>((ok, bad) => execFile(exe, ['--no-gpu', '--rescue', journal, out], {timeout: 180_000, windowsHide: true},
    (e, _o, err) => (e ? bad(new Error(err.trim().split('\n').at(-1) || e.message)) : ok())));
  return fs.existsSync(out);
}
