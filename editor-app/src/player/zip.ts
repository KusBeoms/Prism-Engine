// ZIP 읽기: .prism과 Electron 배포 파일을 푼다. 플레이어 페이지, 에디터 main, 명령줄이 같이 쓴다(Node에 기대지 않는다).
// 그대로 담기와 deflate, UTF-8 이름, ZIP64. 암호·나눈 파일은 받지 않는다. 쓰기는 src/export/archive.ts.
export interface ByteSource {
  size: number;
  read(offset: number, length: number): Promise<Uint8Array<ArrayBuffer>>;
}

export interface ZipEntry {
  name: string;
  /** 0 그대로, 8 deflate */
  method: number;
  crc: number;
  size: number;
  packed: number;
  /** 로컬 머리 자리 */
  offset: number;
  /** 유닉스 모드(종류 비트까지). 유닉스에서 만든 것이 아니면 0 */
  mode: number;
}

export interface Zip {
  entries: Map<string, ZipEntry>;
  /** 압축된 그대로 */
  raw(e: ZipEntry): Promise<Uint8Array<ArrayBuffer>>;
  read(name: string): Promise<Uint8Array<ArrayBuffer> | null>;
}

export const bytesSource = (b: Uint8Array<ArrayBuffer>): ByteSource => ({size: b.length, read: async (o, n) => b.subarray(o, o + n)});

const view = (b: Uint8Array) => new DataView(b.buffer, b.byteOffset, b.byteLength);

async function inflate(data: Uint8Array<ArrayBuffer>, size: number): Promise<Uint8Array<ArrayBuffer>> {
  // 적힌 크기보다 많이 풀리면 멈춘다
  const out = new Uint8Array(size);
  let at = 0;
  const reader = new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate-raw')).getReader();
  for (let r = await reader.read(); !r.done; r = await reader.read()) {
    const part = r.value as Uint8Array;
    if (at + part.length > size) throw new Error('ZIP이 깨짐: 적힌 크기보다 큼');
    out.set(part, at);
    at += part.length;
  }
  if (at !== size) throw new Error('ZIP이 깨짐: 적힌 크기보다 작음');
  return out;
}

export async function openZip(src: ByteSource): Promise<Zip> {
  const tail = await src.read(Math.max(0, src.size - 65557), Math.min(src.size, 65557));
  const t = view(tail);
  let e = tail.length - 22;
  while (e >= 0 && t.getUint32(e, true) !== 0x06054b50) --e;
  if (e < 0) throw new Error('ZIP 파일이 아님');
  let count = t.getUint16(e + 10, true), size = t.getUint32(e + 12, true), start = t.getUint32(e + 16, true);
  if (count === 0xffff || size === 0xffffffff || start === 0xffffffff) {
    if (e < 20 || t.getUint32(e - 20, true) !== 0x07064b50) throw new Error('ZIP64 끝을 찾지 못함');
    const end = view(await src.read(Number(t.getBigUint64(e - 12, true)), 56));
    count = Number(end.getBigUint64(32, true));
    size = Number(end.getBigUint64(40, true));
    start = Number(end.getBigUint64(48, true));
  }
  const dir = await src.read(start, size);
  const d = view(dir);
  const entries = new Map<string, ZipEntry>();
  const text = new TextDecoder();
  for (let p = 0, i = 0; i < count; ++i) {
    if (p + 46 > dir.length || d.getUint32(p, true) !== 0x02014b50) throw new Error('ZIP 목록이 깨짐');
    const flags = d.getUint16(p + 8, true), method = d.getUint16(p + 10, true);
    const nameLen = d.getUint16(p + 28, true), extraLen = d.getUint16(p + 30, true), commentLen = d.getUint16(p + 32, true);
    const name = text.decode(dir.subarray(p + 46, p + 46 + nameLen));
    if (flags & 1 || (method !== 0 && method !== 8)) throw new Error(`풀 수 없는 압축: ${name}`);
    if (name.startsWith('/') || name.includes('\\') || name.split('/').includes('..')) throw new Error(`ZIP 안 이름이 이상함: ${name}`);
    const entry: ZipEntry = {name, method, crc: d.getUint32(p + 16, true), packed: d.getUint32(p + 20, true), size: d.getUint32(p + 24, true),
      offset: d.getUint32(p + 42, true), mode: d.getUint8(p + 5) === 3 ? d.getUint16(p + 40, true) : 0};
    for (let x = p + 46 + nameLen, end = x + extraLen; x + 4 <= end;) {
      const id = d.getUint16(x, true), n = d.getUint16(x + 2, true);
      if (id === 1) {
        let q = x + 4;
        for (const k of ['size', 'packed', 'offset'] as const)
          if (entry[k] === 0xffffffff) {
            entry[k] = Number(d.getBigUint64(q, true));
            q += 8;
          }
      }
      x += 4 + n;
    }
    entries.set(name, entry);
    p += 46 + nameLen + extraLen + commentLen;
  }
  const raw = async (z: ZipEntry) => {
    const head = view(await src.read(z.offset, 30));
    if (head.getUint32(0, true) !== 0x04034b50) throw new Error(`ZIP이 깨짐: ${z.name}`);
    return src.read(z.offset + 30 + head.getUint16(26, true) + head.getUint16(28, true), z.packed);
  };
  return {
    entries, raw,
    async read(name) {
      const z = entries.get(name);
      if (!z) return null;
      const data = await raw(z);
      return z.method === 8 ? inflate(data, z.size) : data;
    },
  };
}
