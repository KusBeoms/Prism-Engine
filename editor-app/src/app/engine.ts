// 엔진 다리: 창 코드는 이것만 부른다. 엔진 상태를 바꾸는 일은 모두 명령 한 번 부르기다.
// 웹 엔진은 WASM+WebGPU(prism_viewer --host)를 3D 뷰 캔버스에 띄운다. 같은 접점 뒤의 네이티브 엔진은 native-engine.ts.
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
  /** 크기와 바뀐 시각을 이은 글. 큰 파일이 새로 쓰였는지 읽지 않고 본다 */
  stamp(path: string): string;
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
  /** 연 파일에 든 2D 화면 스크립트를 막아 두었는가. 사람이 2D 화면 창에서 켜기 전에는 돌리지 않는다 */
  scriptsBlocked: boolean;
  /** 받은 파일의 2D 화면과 게임 스크립트를 켠다. 사람이 단추를 눌렀을 때만 부른다 */
  allowScripts(): void;
  /** 명령을 부르기 직전에 할 일(고친 스크립트를 바꿔 넣기 등). 이름을 보고 거른다 */
  before: Set<(command: string) => void>;
}

const BRINGS_SCREENS = new Set(['file.open', 'file.recover', 'ui.root.set']);

/** 명령 API와 파일, 변경 묶음으로 Engine을 만든다(테스트는 가짜를 넣는다). */
export function makeEngine(api: NativeCommandApi, fs: EngineFs, changes: () => string, fsRoot = '', kind: 'wasm' | 'native' = 'wasm'): Engine {
  const run = (name: string, args: unknown, origin: string): NativeCallResult => {
    for (const f of engine.before) f(name);
    const r = api.call(name, args ?? {}, origin);
    // 파일에서 2D 화면이 들어왔으면(사람이 열든, AI가 열든, 복구든) 그 스크립트를 막는다
    if (r.ok && BRINGS_SCREENS.has(name) && (args as {load?: boolean} | undefined)?.load !== false) {
      const ui = api.call('ui.get', {}, 'editor');
      engine.scriptsBlocked = ui.ok && !!(ui.result as {screens?: unknown[]} | null)?.screens?.length;
    }
    return r;
  };
  // 명령 목록(설명과 입력 스키마, 수백 KB)은 엔진이 알려 주는 번호가 그대로인 동안 들고 있는다.
  // 번호를 모르면(옛 엔진, 아직 한 번도 안 물음) 부를 때마다 묻는다
  let commands: ReturnType<NativeCommandApi['list']> | null = null;
  let known: number | undefined;
  const engine: Engine = {
    list: () => (known === undefined ? api.list() : (commands ??= api.list())),
    call<T>(name: string, args?: unknown): T {
      const r = run(name, args, 'editor');
      if (!r.ok) throw new CommandError(name, r.error);
      return r.result as T;
    },
    tryCall: (name, args) => run(name, args, 'editor'),
    callAs: (name, args, origin) => run(name, args, origin),
    poll() {
      const s = changes();
      if (!s) return null;
      const stamp = JSON.parse(s) as ChangeStamp;
      if (stamp.commands !== known) {known = stamp.commands; commands = null;}
      return stamp;
    },
    fs,
    fsRoot,
    kind,
    scriptsBlocked: false,
    allowScripts() {
      engine.scriptsBlocked = false;
      run('script.allow', {on: true}, 'editor');
    },
    before: new Set(),
  };
  return engine;
}

interface ViewerModule extends PrismWasmModule {
  _prism_changes(): number;
  FS: {
    mkdirTree(p: string): void;
    writeFile(p: string, d: Uint8Array): void;
    readFile(p: string): Uint8Array;
    readdir(p: string): string[];
    stat(p: string): {mode: number; size: number; mtime: Date | number};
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

/** WASM 엔진을 읽어 canvas(id="canvas")에 3D 뷰를 띄운다. onCommand는 명령의 시작(ms < 0)과 끝을 듣는다(프레임 안에서 부른 것까지). */
export async function loadWasmEngine(base: string, canvas: HTMLCanvasElement, log: (line: string) => void, args = ['--host'],
    onCommand?: (name: string, ms: number) => void, onAbort?: (message: string) => void): Promise<Engine> {
  if (canvas.id !== 'canvas') throw new Error('엔진은 id="canvas"인 캔버스에 그린다');
  await loadScript(`${base}prism_viewer.js`);
  const factory = (globalThis as unknown as {createPrismViewer?: Factory}).createPrismViewer;
  if (!factory) throw new Error('prism_viewer.js에 createPrismViewer가 없음');
  const m = await factory({canvas, arguments: args, print: log, printErr: log,
    locateFile: (f: string) => `${base}${f}`, ...(onCommand ? {prismCommand: onCommand} : {}),
    // 엔진이 중단되면 3D 뷰가 그대로 멈춘다. 부른 쪽이 오류를 잡아 버려도 알 수 있게 엔진에서 바로 듣는다
    ...(onAbort ? {onAbort: (what: unknown) => onAbort(`RuntimeError: Aborted ${String(what)}`)} : {})});
  const fs: EngineFs = {
    mkdirTree: (p) => m.FS.mkdirTree(p),
    writeFile: (p, d) => m.FS.writeFile(p, d),
    readFile: (p) => m.FS.readFile(p),
    readdir: (p) => m.FS.readdir(p).filter((n) => n !== '.' && n !== '..'),
    isDir: (p) => m.FS.isDir(m.FS.stat(p).mode),
    exists: (p) => m.FS.analyzePath(p).exists,
    stamp: (p) => {const s = m.FS.stat(p); return `${s.size}:${Number(s.mtime)}`;},
  };
  return makeEngine(wasmCommandApi(m), fs, () => {
    const p = m._prism_changes();
    return p ? m.UTF8ToString(p) : '';
  });
}

// ------------------------------------------------------------------ 파일 열기·저장

/** 연 파일 하나(프로젝트 .prism 또는 씬 .pscene): 운영체제 쪽 경로와 엔진 FS 안 거울 경로 */
export interface OpenDoc {
  target: string;   // 운영체제 경로(브라우저는 파일 이름)
  name: string;     // 파일 이름
  enginePath: string;
}

/** 저장해서 운영체제 파일로 보낼 것. from이 있으면 네이티브 엔진이 쓴 파일이라 main이 바로 옮긴다(페이지로 읽지 않는다) */
export interface SavedFile {rel: string; bytes?: Uint8Array; from?: string}

export const isProject = (name: string) => /\.prism$/i.test(name);

let mirrorSeq = 0;
const mirrorDir = (engine: Engine) => `${engine.fsRoot}/work/${++mirrorSeq}`;

/** 고른 파일들을 엔진 FS에 내려 놓고 file.open으로 연다. */
export function openFileSet(engine: Engine, set: FileSet, unsaved = false): OpenDoc {
  let enginePath = set.placed;
  if (!enginePath) {
    const dir = mirrorDir(engine);
    for (const f of set.files) {
      if (f.rel.split('/').some((p) => p === '..' || p === '')) throw new Error(`잘못된 파일 경로: ${f.rel}`);
      const path = `${dir}/${f.rel}`;
      engine.fs.mkdirTree(path.slice(0, path.lastIndexOf('/')));
      engine.fs.writeFile(path, f.bytes);
    }
    enginePath = `${dir}/${set.name}`;
  }
  engine.call('file.open', unsaved ? {path: enginePath, unsaved} : {path: enginePath});
  // 프로젝트는 엔진이 2D 화면과 스크립트까지 연다. .pscene은 옆 폴더의 것을 여기서 잇는다
  if (!isProject(set.name)) sceneFolders(engine, enginePath, true);
  return {target: set.path, name: set.name, enginePath};
}

/** 씬의 2D 화면과 스크립트 폴더: <씬 폴더>/<이름>.assets/ui, /scripts (씬과 같이 저장된다). 플러그인이 없으면 넘어간다 */
export function sceneFolders(engine: Engine, enginePath: string, load: boolean): void {
  const assets = `${enginePath.replace(/\.pscene$/, '')}.assets`;
  engine.tryCall('ui.root.set', {path: `${assets}/ui`, load});
  engine.tryCall('script.root.set', {path: `${assets}/scripts`, load});
}

/** 저장한 파일을 엔진 FS에서 모은다(그 파일이 있는 폴더 기준 경로). 프로젝트는 파일 하나, 씬은 옆 <이름>.assets/ 폴더까지. */
export function collectSaved(engine: Engine, enginePath: string): SavedFile[] {
  const dir = enginePath.slice(0, enginePath.lastIndexOf('/'));
  const name = enginePath.slice(dir.length + 1);
  if (isProject(name)) return [engine.kind === 'native' ? {rel: name, from: enginePath} : {rel: name, bytes: engine.fs.readFile(enginePath)}];
  const out: SavedFile[] = [{rel: name, bytes: engine.fs.readFile(enginePath)}];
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

/** 엔진이 새로 썼는지 비교하는 지문(FNV-1a 32비트). 프로젝트는 1GB도 되므로 읽지 않고 크기와 시각만 본다. */
export function savedStamp(engine: Engine, enginePath: string): number {
  if (isProject(enginePath)) return fingerprint([{rel: engine.fs.stamp(enginePath)}]);
  return fingerprint(collectSaved(engine, enginePath));
}

export function fingerprint(files: SavedFile[]): number {
  let h = 0x811c9dc5;
  const mix = (b: number) => {h ^= b; h = Math.imul(h, 0x01000193) >>> 0;};
  for (const f of files) {
    for (let i = 0; i < f.rel.length; ++i) mix(f.rel.charCodeAt(i) & 0xff);
    mix(0);
    for (const b of f.bytes ?? []) mix(b);
    mix((f.bytes?.length ?? 0) & 0xff);
  }
  return h;
}

/** 운영체제 경로의 파일 이름 */
export function baseName(path: string): string {
  return path.split(/[\\/]/).pop() || path;
}

/** 다른 이름으로 저장: 엔진에 새 거울 경로로 저장시키고 모은 파일을 돌려준다. */
export function saveAs(engine: Engine, target: string): {doc: OpenDoc; files: SavedFile[]} {
  let name = baseName(target);
  if (!isProject(name) && !name.endsWith('.pscene')) name += '.prism';
  const dir = mirrorDir(engine);
  engine.fs.mkdirTree(dir);
  const enginePath = `${dir}/${name}`;
  engine.call('file.save.as', {path: enginePath});
  if (!isProject(name)) sceneFolders(engine, enginePath, false);
  return {doc: {target, name, enginePath}, files: collectSaved(engine, enginePath)};
}

/** 엔진을 바꿀 때 옮길 사본: 열린 씬 모두를 프로젝트 하나로. 지금 연 파일과의 이음은 그대로다 */
export function saveCopy(engine: Engine): SavedFile {
  const dir = mirrorDir(engine);
  engine.fs.mkdirTree(dir);
  const path = `${dir}/work.prism`;
  engine.call('file.save.copy', {path});
  return engine.kind === 'native' ? {rel: 'work.prism', from: path} : {rel: 'work.prism', bytes: engine.fs.readFile(path)};
}

/** 저장: 지난 경로로 엔진이 쓰고, 쓴 파일들을 돌려준다. */
export function save(engine: Engine, doc: OpenDoc): SavedFile[] {
  engine.call('file.save', {path: doc.enginePath});
  return collectSaved(engine, doc.enginePath);
}
