// 디스크의 모델 파일 하나와 그 파일이 가리키는 것(.bin, .mtl, 그림)을 읽는다. AI가 경로로 부르는 file.import가 쓴다.
// 읽는 것은 모델 파일과 거기 적힌 파일뿐이다. 웹 엔진은 디스크를 못 보므로, 엔진이 찾아볼 자리(mesh_io의 규칙)에 맞춰 넘긴다.
import {promises as fsp, constants} from 'node:fs';
import {homedir} from 'node:os';
import * as path from 'node:path';
import type {FileSet} from '../app/platform.js';

const MODEL = /\.(gltf|glb|fbx|obj|usd|usda|usdz|dae|3ds|stl|ply)$/i;
const IMAGE = 'png|jpeg|jpg|ktx2|tga|bmp|webp|hdr|exr|dds|tiff|tif|psd|gif';
const IS_IMAGE = new RegExp(`\\.(${IMAGE})$`, 'i');
const MB = 1024 * 1024;
/** 웹 엔진이 한 번에 받는 양. 엔진 메모리는 2 GB가 끝이고 모델은 읽는 동안 파일 크기의 8배쯤 쓴다(213 MB GLB에 1.7 GB).
 *  넘치면 엔진이 멈춰 하던 작업을 잃으므로 미리 막는다. 그림은 엔진 메모리 밖(엔진 FS)에 있어 따로 센다 */
export const WEB_LIMIT = {model: 128 * MB, images: 512 * MB};

const unescapeUri = (s: string) => s.replace(/(%[0-9a-f]{2})+/gi, (m) => Buffer.from(m.replace(/%/g, ''), 'hex').toString('utf8'));

/** 이진 파일(FBX·3DS)이나 글에서 그림 이름으로 끝나는 글자열을 모은다 */
function imageNames(bytes: Buffer): string[] {
  const text = bytes.toString('latin1'), out = new Set<string>();
  for (const m of text.matchAll(new RegExp(`\\.(?:${IMAGE})`, 'gi'))) {
    let from = m.index;
    while (from > 0 && m.index - from < 1024 && text.charCodeAt(from - 1) >= 32 && !'"<>|'.includes(text[from - 1])) --from;
    out.add(Buffer.from(text.slice(from, m.index + m[0].length), 'latin1').toString('utf8').trim());
  }
  return [...out];
}

/** glTF가 가리키는 파일: 버퍼와 그림 (안에 든 data: 는 뺀다) */
function gltfRefs(bytes: Buffer, glb: boolean): string[] {
  try {
    const doc = JSON.parse((glb ? bytes.subarray(20, 20 + bytes.readUInt32LE(12)) : bytes).toString('utf8')) as Record<'buffers' | 'images', {uri?: unknown}[] | undefined>;
    const uris = (list?: {uri?: unknown}[]) => (list ?? []).map((x) => x.uri).filter((u): u is string => typeof u === 'string' && !u.startsWith('data:')).map(unescapeUri);
    return [...uris(doc.buffers), ...uris(doc.images).filter((u) => IS_IMAGE.test(u))];
  } catch {
    return [];  // 깨진 파일: 엔진이 까닭을 말한다
  }
}

/** key로 시작하는 줄의 나머지 글 */
function lines(bytes: Buffer, key: string): string[] {
  const out: string[] = [];
  for (let at = 0; (at = bytes.indexOf(key, at)) >= 0;) {
    const start = bytes.lastIndexOf(10, at) + 1, nl = bytes.indexOf(10, at), end = nl < 0 ? bytes.length : nl;
    if (!bytes.toString('latin1', start, at).trim()) out.push(bytes.toString('utf8', at + key.length, end).trim());
    at = end;
  }
  return out;
}

/** 엔진의 find_texture가 찾아보는 차례: 적힌 대로, 없으면 모델 옆·textures·../textures에서 이름만으로 */
function textureTries(written: string): string[] {
  const w = written.replace(/^file:\/\//, '').replace(/\\/g, '/').replace(/&amp;/g, '&');
  const plain = unescapeUri(w), name = path.posix.basename(plain), ext = path.posix.extname(name);
  const names = [name];
  if (/^\.jpe?g$/i.test(ext)) names.push(name.slice(0, -ext.length) + (ext.toLowerCase() === '.jpg' ? '.jpeg' : '.jpg'));
  return [w, plain, ...['', 'textures/', '../textures/'].flatMap((d) => names.map((n) => d + n))];
}

const why = (e: unknown, file: string) => {
  const code = (e as NodeJS.ErrnoException).code;
  if (code === 'ENOENT' || code === 'ENOTDIR') return new Error(`파일이 없음: ${file}`);
  if (code === 'EACCES' || code === 'EPERM') return new Error(`읽을 권한이 없음: ${file}`);
  return new Error(`파일을 읽지 못함: ${file} (${(e as Error).message})`);
};

/** 모델 파일을 읽는다. direct(네이티브 엔진)면 엔진이 디스크를 바로 읽으므로 있는지만 보고 자리를 돌려준다.
 *  아니면 디스크의 폴더 모양 그대로 담아(rel) ../textures 같은 경로도 엔진 안에서 이어지게 한다. "/"로 시작하는 rel은 파일에 절대 경로로 적힌 것이다 */
export async function readModel(given: string, direct: boolean, limit = WEB_LIMIT): Promise<FileSet> {
  const file = path.normalize(given.replace(/^~(?=[\\/])/, () => homedir()));
  if (!path.isAbsolute(file)) throw new Error(`경로는 절대 경로로 준다: ${given}`);
  if (!MODEL.test(file)) throw new Error(`가져올 수 없는 형식: ${path.basename(file)} (glTF, GLB, FBX, OBJ, USD/USDA/USDZ, STL, PLY, DAE, 3DS)`);
  try {
    if (!(await fsp.stat(file)).isFile()) throw new Error('폴더');
    await fsp.access(file, constants.R_OK);
  } catch (e) {
    throw (e as Error).message === '폴더' ? new Error(`파일이 아니라 폴더임: ${file}`) : why(e, file);
  }
  const name = path.basename(file), dir = path.dirname(file);
  if (direct) return {path: file, name, files: [], placed: file};

  const inside = dir.replace(/^([a-z]):/i, '$1').split(path.sep).filter(Boolean).join('/');  // C:\a\b → C/a/b
  const files = new Map<string, Uint8Array>();
  const used = {model: 0, images: 0};
  const read = async (disk: string, rel: string): Promise<Buffer> => {
    try {
      const kind = IS_IMAGE.test(disk) ? 'images' : 'model';
      used[kind] += (await fsp.stat(disk)).size;
      if (used[kind] > limit[kind]) throw new RangeError(`너무 큼: ${name}의 ${kind === 'model' ? '모양' : '그림'} 파일이 ${Math.round(limit[kind] / MB)} MB를 넘음. 웹 엔진의 한도이니 사람이 네이티브 엔진(창 > 엔진)으로 바꾸거나 파일을 나눈다`);
      const bytes = await fsp.readFile(disk);
      files.set(rel, new Uint8Array(bytes.buffer, bytes.byteOffset, bytes.length));
      return bytes;
    } catch (e) {
      throw e instanceof RangeError ? e : why(e, disk);
    }
  };
  /** 적힌 경로들 중 처음 있는 파일을 엔진이 찾아볼 자리에 담는다. 없으면 엔진이 빠진 파일로 알린다 */
  const bring = async (...tries: string[]): Promise<Buffer | null> => {
    for (const t of tries) {
      const disk = path.resolve(dir, t), rel = t.startsWith('/') ? path.posix.normalize(t) : path.posix.join(inside, t);
      if (!t || rel.startsWith('..') || !(await fsp.stat(disk).catch(() => null))?.isFile()) continue;
      return files.has(rel) ? null : read(disk, rel);
    }
    return null;
  };

  const main = `${inside}/${name}`.replace(/^\//, '');
  const bytes = await read(file, main);
  const ext = path.extname(name).toLowerCase();
  if (ext === '.gltf' || ext === '.glb') {
    for (const r of gltfRefs(bytes, ext === '.glb')) await bring(r);
  } else if (ext === '.obj') {
    for (const lib of lines(bytes, 'mtllib')) {
      const mtl = /\.mtl$/i.test(lib) && await bring(lib);
      for (const map of mtl ? lines(mtl, 'map_Kd') : []) {
        const image = map.split(/\s+/).at(-1)!;  // 앞의 것은 -s 1 1 1 같은 옵션
        if (IS_IMAGE.test(image)) await bring(image);
      }
    }
  } else if (ext === '.usda' || ext === '.usd') {
    for (const [, r] of bytes.toString('utf8').matchAll(/@([^@\r\n]+)@/g)) if (IS_IMAGE.test(r)) await bring(r);
  } else if (ext === '.fbx' || ext === '.dae' || ext === '.3ds') {
    for (const r of imageNames(bytes)) await bring(...textureTries(r));
  }
  return {path: file, name: main, files: [...files].map(([rel, b]) => ({rel, bytes: b}))};
}
