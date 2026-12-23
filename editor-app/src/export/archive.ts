// 묶음 쓰기: ZIP(ZIP64, 유닉스 모드·심볼릭 링크)과 tar.gz. 다른 ZIP의 항목은 풀지 않고 압축된 채로 옮길 수 있다.
import {open, type FileHandle} from 'node:fs/promises';
import {promisify} from 'node:util';
import {crc32, createGzip, deflateRaw} from 'node:zlib';
import {createWriteStream} from 'node:fs';
import {once} from 'node:events';
import {pipeline} from 'node:stream/promises';
import type {ByteSource, Zip, ZipEntry} from '../player/zip.js';

const deflate = promisify(deflateRaw);
const S_IFREG = 0o100000, S_IFLNK = 0o120000;

/** 앱에 넣을 파일 하나. link면 data가 가리키는 곳이다 */
export interface AppFile {
  path: string;
  /** 권한 (0o644, 0o755) */
  mode: number;
  link?: boolean;
  /** 고치지 않고 다른 ZIP에서 옮길 것 */
  from?: {zip: Zip; entry: ZipEntry};
  data?: Uint8Array;
  /** 디스크의 큰 파일(게임 프로젝트). 조각으로 읽는다 */
  file?: string;
}

export async function fileSource(file: string): Promise<ByteSource & {close(): Promise<void>}> {
  const f = await open(file, 'r');
  const {size} = await f.stat();
  return {
    size, close: () => f.close(),
    async read(offset, length) {
      if (offset < 0 || offset + length > size) throw new Error(`파일이 짧음: ${file}`);
      const b = new Uint8Array(length);
      for (let at = 0; at < length;) {
        const {bytesRead} = await f.read(b, at, length - at, offset + at);
        if (!bytesRead) throw new Error(`파일이 짧음: ${file}`);
        at += bytesRead;
      }
      return b;
    },
  };
}

export async function contents(f: AppFile): Promise<Uint8Array> {
  if (f.data) return f.data;
  if (f.from) return (await f.from.zip.read(f.from.entry.name))!;
  throw new Error(`내용이 없음: ${f.path}`);
}

const CHUNK = 4 << 20;
export async function* chunks(file: string): AsyncGenerator<Uint8Array> {
  const s = await fileSource(file);
  try {
    for (let o = 0; o < s.size; o += CHUNK) yield await s.read(o, Math.min(CHUNK, s.size - o));
  } finally {
    await s.close();
  }
}

// 모든 파일에 같은 시각을 적는다: 같은 입력이면 같은 묶음이 나오고, 만든 때가 새지 않는다 (2020-01-01)
const DOS_DATE = (2020 - 1980) << 9 | 1 << 5 | 1, UNIX_TIME = 1577836800;
const BIG = 0xffffffff;

class Out {
  at = 0;
  constructor(private f: FileHandle) {}
  async write(b: Uint8Array): Promise<void> {
    for (let o = 0; o < b.length;) o += (await this.f.write(b, o, b.length - o, this.at + o)).bytesWritten;
    this.at += b.length;
  }
}

export async function writeZip(target: string, files: AppFile[], step: (done: number) => void = () => {}): Promise<void> {
  const f = await open(target, 'wx');
  try {
    const out = new Out(f);
    const dir: Buffer[] = [];
    let done = 0;
    for (const x of files) {
      const name = Buffer.from(x.path);
      const offset = out.at;
      let method = 0, crc = 0, size = 0, packed = 0;
      let body: Uint8Array | null = null;
      if (x.from) {
        ({method, crc, size, packed} = x.from.entry);
        body = await x.from.zip.raw(x.from.entry);
      } else if (x.file) {  // .prism은 이미 압축돼 있다: 그대로 담는다
        for await (const c of chunks(x.file)) {
          crc = crc32(c, crc);
          size += c.length;
        }
        packed = size;
      } else {
        const data = x.data!;
        crc = crc32(data);
        size = data.length;
        const small = x.link ? data : await deflate(data);
        method = small.length < size ? 8 : 0;
        body = method ? small : data;
        packed = body.length;
      }
      const big = size >= BIG || packed >= BIG;
      const extra = big ? Buffer.alloc(20) : Buffer.alloc(0);
      if (big) {
        extra.writeUInt16LE(1, 0);
        extra.writeUInt16LE(16, 2);
        extra.writeBigUInt64LE(BigInt(size), 4);
        extra.writeBigUInt64LE(BigInt(packed), 12);
      }
      const head = Buffer.alloc(30);
      head.writeUInt32LE(0x04034b50, 0);
      head.writeUInt16LE(big ? 45 : 20, 4);
      head.writeUInt16LE(0x800, 6);  // UTF-8 이름
      head.writeUInt16LE(method, 8);
      head.writeUInt16LE(DOS_DATE, 12);
      head.writeUInt32LE(crc >>> 0, 14);
      head.writeUInt32LE(big ? BIG : packed, 18);
      head.writeUInt32LE(big ? BIG : size, 22);
      head.writeUInt16LE(name.length, 26);
      head.writeUInt16LE(extra.length, 28);
      await out.write(Buffer.concat([head, name, extra]));
      if (body) await out.write(body);
      else for await (const c of chunks(x.file!)) await out.write(c);
      const far = big || offset >= BIG;
      const cx = far ? Buffer.alloc(28) : Buffer.alloc(0);
      if (far) {
        cx.writeUInt16LE(1, 0);
        cx.writeUInt16LE(24, 2);
        cx.writeBigUInt64LE(BigInt(size), 4);
        cx.writeBigUInt64LE(BigInt(packed), 12);
        cx.writeBigUInt64LE(BigInt(offset), 20);
      }
      const c = Buffer.alloc(46);
      c.writeUInt32LE(0x02014b50, 0);
      c.writeUInt16LE(3 << 8 | 45, 4);  // 유닉스에서 만든 것으로 적는다(모드가 살아 있게)
      c.writeUInt16LE(far ? 45 : 20, 6);
      c.writeUInt16LE(0x800, 8);
      c.writeUInt16LE(method, 10);
      c.writeUInt16LE(DOS_DATE, 14);
      c.writeUInt32LE(crc >>> 0, 16);
      c.writeUInt32LE(far ? BIG : packed, 20);
      c.writeUInt32LE(far ? BIG : size, 24);
      c.writeUInt16LE(name.length, 28);
      c.writeUInt16LE(cx.length, 30);
      c.writeUInt32LE((((x.link ? S_IFLNK | 0o755 : S_IFREG | x.mode) << 16) >>> 0), 38);
      c.writeUInt32LE(far ? BIG : offset, 42);
      dir.push(c, name, cx);
      step(++done);
    }
    const start = out.at, body = Buffer.concat(dir);
    await out.write(body);
    if (files.length >= 0xffff || start >= BIG || body.length >= BIG) {
      const e = Buffer.alloc(76);
      e.writeUInt32LE(0x06064b50, 0);
      e.writeBigUInt64LE(44n, 4);
      e.writeUInt16LE(3 << 8 | 45, 12);
      e.writeUInt16LE(45, 14);
      e.writeBigUInt64LE(BigInt(files.length), 24);
      e.writeBigUInt64LE(BigInt(files.length), 32);
      e.writeBigUInt64LE(BigInt(body.length), 40);
      e.writeBigUInt64LE(BigInt(start), 48);
      e.writeUInt32LE(0x07064b50, 56);
      e.writeBigUInt64LE(BigInt(start + body.length), 64);
      e.writeUInt32LE(1, 72);
      await out.write(e);
    }
    const n = Math.min(files.length, 0xffff);
    const end = Buffer.alloc(22);
    end.writeUInt32LE(0x06054b50, 0);
    end.writeUInt16LE(n, 8);
    end.writeUInt16LE(n, 10);
    end.writeUInt32LE(Math.min(body.length, BIG), 12);
    end.writeUInt32LE(Math.min(start, BIG), 16);
    await out.write(end);
  } finally {
    await f.close();
  }
}

/** ustar 머리. 긴 이름·한글 이름·8GB 넘는 크기는 앞에 pax 머리를 하나 더 둔다 */
function tarHead(name: string, size: number, mode: number, type: string, link = ''): Buffer {
  const make = (n: string, s: number, t: string, l: string) => {
    const b = Buffer.alloc(512);
    b.write(n, 0, 100);
    b.write(mode.toString(8).padStart(7, '0'), 100);
    b.write('0000000', 108);
    b.write('0000000', 116);
    b.write(Math.min(s, 0o77777777777).toString(8).padStart(11, '0'), 124);
    b.write(UNIX_TIME.toString(8).padStart(11, '0'), 136);
    b.write('        ', 148);
    b.write(t, 156);
    b.write(l, 157, 100);
    b.write('ustar\x0000', 257);
    b.write(b.reduce((a, x) => a + x, 0).toString(8).padStart(6, '0') + '\0 ', 148);
    return b;
  };
  const extra: [string, string][] = [];
  const plain = (s: string) => /^[\x20-\x7e]{0,99}$/.test(s);
  if (!plain(name)) extra.push(['path', name]);
  if (!plain(link)) extra.push(['linkpath', link]);
  if (size > 0o77777777777) extra.push(['size', String(size)]);
  if (!extra.length) return make(name, size, type, link);
  const text = Buffer.concat(extra.map(([k, v]) => {
    const rest = Buffer.byteLength(` ${k}=${v}\n`);
    let n = rest + 1;
    while (String(n).length + rest !== n) ++n;
    return Buffer.from(`${n} ${k}=${v}\n`);
  }));
  return Buffer.concat([make('pax', text.length, 'x', ''), text, Buffer.alloc(-text.length & 511), make('file', size, type, '')]);
}

export async function writeTarGz(target: string, files: AppFile[], step: (done: number) => void = () => {}): Promise<void> {
  const gz = createGzip({level: 6});
  const done = pipeline(gz, createWriteStream(target, {flags: 'wx'}));
  const put = async (b: Uint8Array) => {if (!gz.write(b)) await Promise.race([once(gz, 'drain'), done]);};
  try {
    let n = 0;
    for (const f of files) {
      if (f.file) {
        const s = await fileSource(f.file);
        await s.close();
        await put(tarHead(f.path, s.size, f.mode, '0'));
        for await (const c of chunks(f.file)) await put(c);
        await put(Buffer.alloc(-s.size & 511));
      } else {
        const data = await contents(f);
        if (f.link) await put(tarHead(f.path, 0, 0o755, '2', Buffer.from(data).toString()));
        else {
          await put(tarHead(f.path, data.length, f.mode, '0'));
          await put(data);
          await put(Buffer.alloc(-data.length & 511));
        }
      }
      step(++n);
    }
    await put(Buffer.alloc(1024));
    gz.end();
    await done;
  } catch (e) {
    gz.destroy();
    await done.catch(() => {});
    throw e;
  }
}
