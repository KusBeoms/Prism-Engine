// 엔진 다리: 창 코드는 이것만 부른다. 엔진 상태를 바꾸는 일은 모두 명령 한 번 부르기다.
// 1단계는 WASM+WebGPU 엔진(prism_viewer --host)을 3D 뷰 캔버스에 띄운다. 2단계에서 같은 접점 뒤에 네이티브 호스트가 온다.
import {wasmCommandApi, type NativeCallResult, type NativeCommandApi, type NativeCommandInfo, type PrismWasmModule}
  from '../../../editor/native-bridge.js';
import type {ChangeStamp} from './topics.js';
import type {FileSet} from './platform.js';

export class CommandError extends Error {
  constructor(readonly command: string, message: string) {super(`${command}: ${message}`);}
}

/** 엔진 안 파일(Emscripten FS) 중 에디터가 쓰는 만큼 */
export interface EngineFs {
  mkdirTree(path: string): void;
  writeFile(path: string, data: Uint8Array): void;
  readFile(path: string): Uint8Array;
  readdir(path: string): string[];
  isDir(path: string): boolean;
  exists(path: string): boolean;
}

export interface Engine {
  list(): NativeCommandInfo[];
  /** 명령을 부르고 결과를 돌려준다. 실패하면 CommandError를 던진다. 부른 쪽은 사람(editor)으로 기록된다. */
  call<T = unknown>(name: string, args?: unknown): T;
  tryCall(name: string, args?: unknown): NativeCallResult;
  /** 부른 쪽을 밝혀 부른다(MCP 다리는 "mcp"). 엔진이 MCP 규칙(읽기 전용, 사람 확인)을 이것으로 지킨다. */
  callAs(name: string, args: unknown, origin: string): NativeCallResult;
  /** 지난번 뒤로 바뀐 것이 있으면 한 묶음, 없으면 null. 프레임마다 한 번만 부른다. */
  poll(): ChangeStamp | null;
  fs: EngineFs;
  /** 엔진이 쓰는 파일 자리의 맨 앞. 웹은 ''(엔진 FS), 네이티브는 이번 실행의 임시 폴더(진짜 디스크) */
  fsRoot: string;
  /** 'wasm' 또는 'native' */
  kind: 'wasm' | 'native';
}

/** 명령 API와 파일, 변경 묶음으로 Engine을 만든다(테스트는 가짜를 넣는다). */
export function makeEngine(api: NativeCommandApi, fs: EngineFs, changes: () => string, fsRoot = '', kind: 'wasm' | 'native' = 'wasm'): Engine {
  return {
    list: () => api.list(),
    call<T>(name: string, args?: unknown): T {
      const r = api.call(name, args ?? {}, 'editor');
      if (!r.ok) throw new CommandError(name, r.error);
      return r.result as T;
    },
    tryCall: (name, args) => api.call(name, args ?? {}, 'editor'),
    callAs: (name, args, origin) => api.call(name, args ?? {}, origin),
    poll() {
      const s = changes();
      return s ? (JSON.parse(s) as ChangeStamp) : null;
    },
    fs,
    fsRoot,
    kind,
  };
}

interface ViewerModule extends PrismWasmModule {
  _prism_changes(): number;
  FS: {
    mkdirTree(p: string): void;
    writeFile(p: string, d: Uint8Array): void;
    readFile(p: string): Uint8Array;
    readdir(p: string): string[];
    stat(p: string): {mode: number};
    isDir(mode: number): boolean;
    analyzePath(p: string): {exists: boolean};
  };
}

type Factory = (opts: Record<string, unknown>) => Promise<ViewerModule>;

function loadScript(src: string): Promise<void> {
  return new Promise((resolve, reject) => {
    const s = document.createElement('script');
    s.src = src;
    s.onload = () => resolve();
    s.onerror = () => reject(new Error(`엔진 파일을 읽지 못함: ${src}`));
    document.head.appendChild(s);
  });
}

/** WASM 엔진을 읽어 canvas(id="canvas")에 3D 뷰를 띄운다. */
export async function loadWasmEngine(base: string, canvas: HTMLCanvasElement, log: (line: string) => void): Promise<Engine> {
  if (canvas.id !== 'canvas') throw new Error('엔진은 id="canvas"인 캔버스에 그린다');
  await loadScript(`${base}prism_viewer.js`);
  const factory = (globalThis as unknown as {createPrismViewer?: Factory}).createPrismViewer;
  if (!factory) throw new Error('prism_viewer.js에 createPrismViewer가 없음');
  const m = await factory({canvas, arguments: ['--host'], print: log, printErr: log,
    locateFile: (f: string) => `${base}${f}`});
  const fs: EngineFs = {
    mkdirTree: (p) => m.FS.mkdirTree(p),
    writeFile: (p, d) => m.FS.writeFile(p, d),
    readFile: (p) => m.FS.readFile(p),
    readdir: (p) => m.FS.readdir(p).filter((n) => n !== '.' && n !== '..'),
    isDir: (p) => m.FS.isDir(m.FS.stat(p).mode),
    exists: (p) => m.FS.analyzePath(p).exists,
  };
  return makeEngine(wasmCommandApi(m), fs, () => {
    const p = m._prism_changes();
    return p ? m.UTF8ToString(p) : '';
  });
}

// ------------------------------------------------------------------ 파일 열기·저장

/** 연 씬 파일 하나: 운영체제 쪽 경로와 엔진 FS 안 거울 경로 */
export interface OpenDoc {
  target: string;   // 운영체제 경로(브라우저는 파일 이름)
  name: string;     // 씬 파일 이름
  enginePath: string;
}

let mirrorSeq = 0;
const mirrorDir = (engine: Engine) => `${engine.fsRoot}/work/${++mirrorSeq}`;

/** 고른 파일들을 엔진 FS에 내려 놓고 file.open으로 연다. */
export function openFileSet(engine: Engine, set: FileSet): OpenDoc {
  const dir = mirrorDir(engine);
  for (const f of set.files) {
    if (f.rel.split('/').some((p) => p === '..' || p === '')) throw new Error(`잘못된 파일 경로: ${f.rel}`);
    const path = `${dir}/${f.rel}`;
    engine.fs.mkdirTree(path.slice(0, path.lastIndexOf('/')));
    engine.fs.writeFile(path, f.bytes);
  }
  const enginePath = `${dir}/${set.name}`;
  engine.call('file.open', {path: enginePath});
  engine.tryCall('ui.root.set', {path: uiRoot(enginePath), load: true});
  return {target: set.path, name: set.name, enginePath};
}

/** 씬의 2D 화면 폴더: <씬 폴더>/<이름>.assets/ui (씬과 같이 저장된다) */
export function uiRoot(enginePath: string): string {
  return `${enginePath.replace(/\.pscene$/, '')}.assets/ui`;
}

/** 씬 파일과 그 옆 <이름>.assets/ 폴더의 파일을 엔진 FS에서 모은다(씬 파일 폴더 기준 경로). */
export function collectSaved(engine: Engine, enginePath: string): {rel: string; bytes: Uint8Array}[] {
  const dir = enginePath.slice(0, enginePath.lastIndexOf('/'));
  const name = enginePath.slice(dir.length + 1);
  const out = [{rel: name, bytes: engine.fs.readFile(enginePath)}];
  const assets = `${name.replace(/\.pscene$/, '')}.assets`;
  const walk = (rel: string) => {
    const abs = `${dir}/${rel}`;
    if (!engine.fs.exists(abs)) return;
    for (const n of engine.fs.readdir(abs)) {
      const r = `${rel}/${n}`;
      if (engine.fs.isDir(`${dir}/${r}`)) walk(r);
      else out.push({rel: r, bytes: engine.fs.readFile(`${dir}/${r}`)});
    }
  };
  walk(assets);
  return out;
}

/** 모은 파일들의 지문(FNV-1a 32비트). 엔진이 새로 썼는지 비교하는 데만 쓴다. */
export function fingerprint(files: {rel: string; bytes: Uint8Array}[]): number {
  let h = 0x811c9dc5;
  const mix = (b: number) => {h ^= b; h = Math.imul(h, 0x01000193) >>> 0;};
  for (const f of files) {
    for (let i = 0; i < f.rel.length; ++i) mix(f.rel.charCodeAt(i) & 0xff);
    mix(0);
    for (const b of f.bytes) mix(b);
    mix(f.bytes.length & 0xff);
  }
  return h;
}

/** 운영체제 경로의 파일 이름 */
export function baseName(path: string): string {
  return path.split(/[\\/]/).pop() || path;
}

/** 다른 이름으로 저장: 엔진에 새 거울 경로로 저장시키고 모은 파일을 돌려준다. */
export function saveAs(engine: Engine, target: string): {doc: OpenDoc; files: {rel: string; bytes: Uint8Array}[]} {
  let name = baseName(target);
  if (!name.endsWith('.pscene')) name += '.pscene';
  const dir = mirrorDir(engine);
  engine.fs.mkdirTree(dir);
  const enginePath = `${dir}/${name}`;
  engine.call('file.save.as', {path: enginePath});
  // 2D 화면은 씬 옆 <씬>.assets/ui에 둔다: 지금 화면을 새 자리에 쓴다 (ui 플러그인이 없으면 넘어간다)
  engine.tryCall('ui.root.set', {path: uiRoot(enginePath), load: false});
  return {doc: {target, name, enginePath}, files: collectSaved(engine, enginePath)};
}

/** 저장: 지난 경로로 엔진이 쓰고, 쓴 파일들을 돌려준다. */
export function save(engine: Engine, doc: OpenDoc): {rel: string; bytes: Uint8Array}[] {
  engine.call('file.save', {path: doc.enginePath});
  return collectSaved(engine, doc.enginePath);
}
