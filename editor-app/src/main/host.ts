// 네이티브 엔진 호스트(prism_editor_host)를 띄우고 말을 잇는다 (에디터 재구성 계획서 4단계).
// - 묻고 답하기: 이름 있는 관(FIFO) 두 개로 한 줄 JSON. 페이지의 엔진 명령은 동기라(웹 판과 같은 Engine 접점),
//   main이 관에 쓰고 답 한 줄을 막고 읽는다 (명령 한 번은 1ms 안팎).
// - 그림: 호스트가 그림 파일(머리 16바이트 + RGBA)에 쓰고, 답을 받은 뒤 main이 읽어 페이지에 넘긴다 (방식 B: 복사).
// - 파일: 네이티브 엔진은 진짜 디스크를 쓴다. 엔진 FS 대신 이번 실행의 임시 폴더(root) 안만 페이지에 내준다.
// 윈도에는 이 FIFO가 없어 아직 웹 엔진만 쓴다.
import {spawn, execFileSync, type ChildProcess} from 'node:child_process';
import * as fs from 'node:fs';
import * as os from 'node:os';
import * as path from 'node:path';

export interface HostFrame {seq: number; width: number; height: number; pixels: Uint8Array}

/** 호스트 실행 파일: PRISM_HOST_EXE, 아니면 저장소의 네이티브 빌드 */
export function findHostExe(appRoot: string): string | null {
  const env = process.env.PRISM_HOST_EXE;
  if (env) return fs.existsSync(env) ? path.resolve(env) : null;
  const name = process.platform === 'win32' ? 'prism_editor_host.exe' : 'prism_editor_host';
  for (const preset of ['native', 'mac', 'native-release'])
    for (const sub of ['engine/apps/host', 'engine/apps/host/Release']) {
      const p = path.resolve(appRoot, '..', 'build', preset, sub, name);
      if (fs.existsSync(p)) return p;
    }
  return null;
}

export class HostProcess {
  readonly root: string;          // 페이지에 내주는 파일 자리 (엔진 FS 대신)
  private child: ChildProcess | null = null;
  private fdIn = -1;
  private fdOut = -1;
  private buf = Buffer.alloc(0);
  private next = 1;
  private readonly framesPath: string;
  private dead = '';

  constructor(private exe: string, args: string[] = [], dir = fs.mkdtempSync(path.join(os.tmpdir(), 'prism-host-'))) {
    if (process.platform === 'win32') throw new Error('윈도에서는 아직 네이티브 엔진을 띄우지 못함 (웹 엔진을 쓴다)');
    this.root = path.join(dir, 'fs');
    fs.mkdirSync(this.root, {recursive: true});
    const inPath = path.join(dir, 'in'), outPath = path.join(dir, 'out');
    this.framesPath = path.join(dir, 'frame.bin');
    execFileSync('mkfifo', [inPath, outPath]);
    this.child = spawn(exe, ['--in', inPath, '--out', outPath, '--frames', this.framesPath, ...args], {stdio: ['ignore', 'inherit', 'inherit']});
    this.child.on('exit', (code) => {
      this.dead = `엔진 호스트가 끝남 (코드 ${code})`;
    });
    // 호스트는 in을 읽기로 연 다음 out을 쓰기로 연다: 같은 차례로 열어야 서로 기다리다 멈추지 않는다
    this.fdIn = fs.openSync(inPath, 'w');
    this.fdOut = fs.openSync(outPath, 'r');
  }

  get alive(): boolean {return !this.dead;}

  /** 요청 하나를 보내고 답을 기다린다 (막는다) */
  request(req: Record<string, unknown>): unknown {
    if (this.dead) throw new Error(this.dead);
    const id = this.next++;
    fs.writeSync(this.fdIn, JSON.stringify({id, ...req}) + '\n');
    for (;;) {
      const nl = this.buf.indexOf(10);
      if (nl >= 0) {
        const line = this.buf.subarray(0, nl).toString('utf8');
        this.buf = this.buf.subarray(nl + 1);
        const msg = JSON.parse(line) as {id: number; reply: unknown};
        if (msg.id === id) return msg.reply;
        continue;  // 늦게 온 지난 답은 버린다
      }
      const chunk = Buffer.alloc(1 << 16);
      const n = fs.readSync(this.fdOut, chunk, 0, chunk.length, null);
      if (n <= 0) {
        this.dead ||= '엔진 호스트가 답 없이 닫힘';
        throw new Error(this.dead);
      }
      this.buf = Buffer.concat([this.buf, chunk.subarray(0, n)]);
    }
  }

  call(name: string, args: unknown, origin: string): unknown {
    return this.request({call: name, args: args ?? {}, origin});
  }

  frame(width: number, height: number, ratio: number, dt: number, input: unknown[]): HostFrame | {error: string} {
    const r = this.request({frame: {width, height, ratio, dt}, input}) as {ok: boolean; seq: number; width: number; height: number; error?: string};
    if (!r.ok) return {error: r.error ?? '그리지 못함'};
    const b = fs.readFileSync(this.framesPath);
    if (b.length < 16 || b.toString('latin1', 0, 4) !== 'PRFM') return {error: '그림 파일이 맞지 않음'};
    const w = b.readUInt32LE(8), h = b.readUInt32LE(12);
    return {seq: b.readUInt32LE(4), width: w, height: h, pixels: new Uint8Array(b.buffer, b.byteOffset + 16, w * h * 4)};
  }

  /** 페이지가 준 경로(엔진이 받는 진짜 경로)가 이 실행의 파일 자리 안인지 본다 (밖이면 던진다) */
  resolve(p: string): string {
    const full = path.resolve(p);
    if (full !== this.root && !full.startsWith(this.root + path.sep)) throw new Error(`파일 자리 밖: ${p}`);
    return full;
  }

  stop(): void {
    if (!this.dead) {
      try {
        fs.writeSync(this.fdIn, JSON.stringify({id: this.next++, quit: true}) + '\n');
      } catch {
        // 이미 닫힘
      }
    }
    for (const fd of [this.fdIn, this.fdOut]) if (fd >= 0) try {fs.closeSync(fd);} catch {/* 닫힘 */}
    this.fdIn = this.fdOut = -1;
    this.child?.kill();
    this.child = null;
    this.dead ||= '엔진 호스트를 멈춤';
  }
}
