// 앱 아이콘: PNG 하나에서 맥(.icns)·윈도우(.ico) 아이콘과 창 아이콘을 만든다. 그림 도구 없이 명령줄에서도 돈다.
import {crc32, deflateSync, inflateSync} from 'node:zlib';

export interface Image {size: number; rgba: Uint8Array}

const SIGN = Buffer.from([0x89, 0x50, 0x4e, 0x47, 13, 10, 26, 10]);

/** 정사각형 PNG를 읽는다: 8비트 회색·RGB·팔레트·투명, 한 번에 그리는 것만 */
export function readPng(data: Uint8Array): Image {
  const b = Buffer.from(data.buffer, data.byteOffset, data.byteLength);
  if (b.length < 33 || !b.subarray(0, 8).equals(SIGN)) throw new Error('아이콘이 PNG가 아님');
  const w = b.readUInt32BE(16), h = b.readUInt32BE(20), depth = b[24], type = b[25];
  if (w !== h) throw new Error(`아이콘이 정사각형이 아님 (${w}×${h})`);
  if (w < 16 || w > 4096) throw new Error(`아이콘 크기는 16~4096 (${w})`);
  const channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[type];
  if (depth !== 8 || !channels || b[28] !== 0) throw new Error('아이콘은 8비트 PNG여야 함 (16비트·인터레이스는 받지 않음)');
  const parts: Buffer[] = [];
  let plte: Buffer = Buffer.alloc(0), trns: Buffer = Buffer.alloc(0);
  for (let p = 8; p + 12 <= b.length;) {
    const n = b.readUInt32BE(p), k = b.toString('latin1', p + 4, p + 8), d = b.subarray(p + 8, p + 8 + n);
    if (k === 'IDAT') parts.push(d);
    else if (k === 'PLTE') plte = d;
    else if (k === 'tRNS') trns = d;
    p += 12 + n;
  }
  const row = w * channels;
  const raw = inflateSync(Buffer.concat(parts), {maxOutputLength: (row + 1) * h});
  if (raw.length !== (row + 1) * h) throw new Error('아이콘 PNG가 깨짐');
  const px = new Uint8Array(row * h);
  for (let y = 0; y < h; ++y) {
    const f = raw[y * (row + 1)];
    for (let x = 0; x < row; ++x) {
      const left = x >= channels ? px[y * row + x - channels] : 0, up = y ? px[(y - 1) * row + x] : 0;
      const corner = y && x >= channels ? px[(y - 1) * row + x - channels] : 0;
      let add = 0;
      if (f === 1) add = left;
      else if (f === 2) add = up;
      else if (f === 3) add = (left + up) >> 1;
      else if (f === 4) {
        const e = left + up - corner, a = Math.abs(e - left), c = Math.abs(e - up), d = Math.abs(e - corner);
        add = a <= c && a <= d ? left : c <= d ? up : corner;
      } else if (f) throw new Error('아이콘 PNG가 깨짐');
      px[y * row + x] = raw[y * (row + 1) + 1 + x] + add;
    }
  }
  const rgba = new Uint8Array(w * h * 4);
  for (let i = 0; i < w * h; ++i) {
    const s = px.subarray(i * channels, (i + 1) * channels);
    if (type === 3) rgba.set([plte[s[0] * 3], plte[s[0] * 3 + 1], plte[s[0] * 3 + 2], trns[s[0]] ?? 255], i * 4);
    else if (channels < 3) rgba.set([s[0], s[0], s[0], channels === 2 ? s[1] : 255], i * 4);
    else rgba.set([s[0], s[1], s[2], channels === 4 ? s[3] : 255], i * 4);
  }
  return {size: w, rgba};
}

export function writePng({size, rgba}: Image): Buffer {
  const raw = Buffer.alloc((size * 4 + 1) * size);
  for (let y = 0; y < size; ++y) raw.set(rgba.subarray(y * size * 4, (y + 1) * size * 4), y * (size * 4 + 1) + 1);
  const chunk = (k: string, d: Buffer) => {
    const body = Buffer.concat([Buffer.from(k), d]), out = Buffer.alloc(body.length + 8);
    out.writeUInt32BE(d.length, 0);
    out.set(body, 4);
    out.writeUInt32BE(crc32(body) >>> 0, body.length + 4);
    return out;
  };
  const head = Buffer.alloc(13);
  head.writeUInt32BE(size, 0);
  head.writeUInt32BE(size, 4);
  head.set([8, 6, 0, 0, 0], 8);
  return Buffer.concat([SIGN, chunk('IHDR', head), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]);
}

/** 넓이 평균으로 크기를 바꾼다 (투명한 점의 색이 번지지 않게 알파를 곱해 더한다) */
export function resize(img: Image, size: number): Image {
  if (img.size === size) return img;
  const out = new Uint8Array(size * size * 4), k = img.size / size;
  for (let y = 0; y < size; ++y)
    for (let x = 0; x < size; ++x) {
      let r = 0, g = 0, b = 0, a = 0, sum = 0;
      const y1 = (y + 1) * k, x1 = (x + 1) * k;
      for (let j = Math.floor(y * k); j < Math.min(img.size, Math.ceil(y1 - 1e-9)); ++j)
        for (let i = Math.floor(x * k); i < Math.min(img.size, Math.ceil(x1 - 1e-9)); ++i) {
          const cover = (Math.min(j + 1, y1) - Math.max(j, y * k)) * (Math.min(i + 1, x1) - Math.max(i, x * k));
          const p = (j * img.size + i) * 4, w = cover * img.rgba[p + 3];
          r += img.rgba[p] * w;
          g += img.rgba[p + 1] * w;
          b += img.rgba[p + 2] * w;
          a += w;
          sum += cover;
        }
      if (a > 0) out.set([Math.round(r / a), Math.round(g / a), Math.round(b / a), Math.round(a / sum)], (y * size + x) * 4);
    }
  return {size, rgba: out};
}

export function icns(img: Image): Buffer {
  const parts = ([['ic07', 128], ['ic08', 256], ['ic09', 512], ['ic10', 1024]] as const).map(([kind, size]) => {
    const png = writePng(resize(img, size)), head = Buffer.alloc(8);
    head.write(kind, 0);
    head.writeUInt32BE(png.length + 8, 4);
    return Buffer.concat([head, png]);
  });
  const head = Buffer.alloc(8), body = Buffer.concat(parts);
  head.write('icns', 0);
  head.writeUInt32BE(body.length + 8, 4);
  return Buffer.concat([head, body]);
}

export function ico(img: Image): Buffer {
  const sizes = [16, 24, 32, 48, 64, 128, 256], pngs = sizes.map((s) => writePng(resize(img, s)));
  const head = Buffer.alloc(6 + 16 * sizes.length);
  head.writeUInt16LE(1, 2);
  head.writeUInt16LE(sizes.length, 4);
  let at = head.length;
  sizes.forEach((s, i) => {
    const p = 6 + 16 * i;
    head.set([s & 255, s & 255, 0, 0, 1, 0, 32, 0], p);
    head.writeUInt32LE(pngs[i].length, p + 8);
    head.writeUInt32LE(at, p + 12);
    at += pngs[i].length;
  });
  return Buffer.concat([head, ...pngs]);
}
