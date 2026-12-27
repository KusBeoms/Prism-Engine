// Platform 접점: 운영체제에 닿는 일(파일, 배치 저장, 운영체제 메뉴)은 모두 여기를 거친다.
// Electron 판은 preload가 내보낸 window.prismHost를 쓰고, 브라우저 판은 localStorage·파일 고르기·내려받기를 쓴다.
// 창 코드는 어느 판인지 모른다.
import {isProject, type SavedFile} from './engine.js';
import {readWebData} from './web-data.js';

/** 프로젝트 파일(.prism) 하나, 또는 씬 파일(.pscene)과 그 옆 에셋 폴더(<이름>.assets/)의 파일들. rel은 그 파일이 있는 폴더 기준 경로("/" 구분). */
export interface FileSet {
  /** 운영체제 경로(Electron) 또는 파일 이름(브라우저) */
  path: string;
  /** 파일 이름(예: city.prism) */
  name: string;
  files: {rel: string; bytes: Uint8Array}[];
  /** 네이티브 엔진: main이 이미 엔진 파일 자리에 둔 경로 (files는 비어 있다) */
  placed?: string;
}

export type MenuAction =
  | 'file.new' | 'file.open' | 'file.save' | 'file.saveAs' | 'file.saveScene' | 'file.import' | 'file.export'
  | 'edit.undo' | 'edit.redo' | 'layout.reset' | 'ui.palette' | 'engine.native' | 'engine.wasm';

/** 시스템 메뉴바로 넘길 메뉴 한 칸 (함수는 넘길 수 없어 켜짐 여부만 값으로) */
export interface MenuSpec {
  title: string;
  items: {label: string; keys?: string; sep?: boolean; enabled: boolean}[];
}

/** 어느 엔진으로 켰는가. native면 root는 엔진이 쓰는 파일 자리(진짜 디스크, 엔진 FS 대신) */
export type EngineChoice = {kind: 'wasm'; note?: string} | {kind: 'native'; root: string};
export type EngineKind = EngineChoice['kind'];

/** 엔진을 바꿀 때 옮길 작업: 사본으로 저장한 프로젝트 파일. from은 네이티브 엔진 파일 자리의 경로 */
export interface WorkToCarry {bytes?: Uint8Array; from?: string; target: string | null; dirty: boolean}
/** 옮겨 온 작업. path는 이어서 저장할 운영체제 파일(없으면 빈 글), kept는 되살린 작업이 남아 있는 파일 */
export interface CarriedWork extends FileSet {dirty: boolean; kept?: string}

/** 네이티브 엔진 호스트(prism_editor_host)에 닿는 길. sync는 막고 답을 받는다(명령은 웹 판처럼 동기) */
export interface NativeHostApi {
  sync(op: string, ...args: unknown[]): {ok: true; value: unknown} | {ok: false; error: string};
  frame(width: number, height: number, ratio: number, dt: number, input: unknown[]):
    Promise<{seq: number; width: number; height: number; pixels: Uint8Array} | {error: string}>;
}

/** 자동 업데이트의 지금 상태 */
export interface UpdateState {
  /** idle 아직 안 봄, latest 새것 없음, ready 받아 둠(끄거나 다시 시작하면 바뀐다), manual 새것이 있지만 직접 받아야 함 */
  phase: 'idle' | 'checking' | 'latest' | 'downloading' | 'ready' | 'manual' | 'error';
  /** 지금 앱의 버전 */
  current: string;
  /** 새 버전 */
  version?: string;
  progress?: number;
  message?: string;
  /** 켤 때와 몇 시간마다 저절로 확인 */
  auto: boolean;
}

/** 자동 업데이트 (설치한 Electron 앱에만 있다) */
export interface UpdateApi {
  get(): Promise<UpdateState>;
  check(): void;
  /** 받아 둔 새 버전으로 다시 시작 */
  apply(): void;
  setAuto(auto: boolean): void;
  /** 브라우저로 릴리즈 쪽을 연다 */
  openPage(): void;
  /** 돌려주는 함수를 부르면 끊는다 */
  onChange(fn: (s: UpdateState) => void): () => void;
}

/** 켜져 있는 셸 하나. backlog는 지금까지 나온 글의 끝부분 */
export interface TerminalSession {id: number; title: string; cwd: string; backlog: string}

/** 터미널 창의 셸 (Electron 에디터에만 있다). 어느 셸을 어느 폴더에서 띄울지는 main이 정한다(src/main/terminal.ts) */
export interface TerminalApi {
  /** 지금 프로젝트 폴더에서 셸을 띄운다 */
  open(cols: number, rows: number, title?: string): Promise<{id: number; cwd: string}>;
  /** 새 셸이 열릴 폴더와, 페이지를 다시 읽기 전부터 켜져 있던 셸 */
  list(): Promise<{folder: string; sessions: TerminalSession[]}>;
  write(id: number, text: string): void;
  resize(id: number, cols: number, rows: number): void;
  /** 받은 글을 그만큼 그렸다. 알리지 않으면 셸이 멈춘다 */
  ack(id: number, n: number): void;
  close(id: number): void;
  onData(fn: (id: number, text: string) => void): void;
  onExit(fn: (id: number, code: number) => void): void;
  /** 다른 프로젝트를 열어 새 셸이 열릴 폴더가 바뀌었다 */
  onFolder(fn: (folder: string) => void): void;
}

/** AI 도구 하나와, 그 설정에 이 에디터의 MCP 서버가 있는지 */
export interface AiTool {
  id: string;
  name: string;
  /** old: 다른 경로의 서버가 적혀 있다(앱을 옮겼거나 소스에서 더했다), missing: 그 도구가 이 컴퓨터에 없다 */
  state: 'added' | 'old' | 'none' | 'missing';
  config: string;
  /** 제 명령으로 더하고 빼는 도구: 터미널에서 돌릴 명령. 없으면 set을 부른다 */
  command?: string;
  removeCommand?: string;
}

/** AI 도구의 설정에 MCP 서버 더하기 (Electron 에디터에만 있다). 하는 일은 src/main/ai-tools.ts */
export interface AiToolsApi {
  /** snippet은 목록에 없는 도구에 사람이 직접 넣을 설정 글 */
  list(): Promise<{tools: AiTool[]; snippet: string}>;
  set(id: string, on: boolean): Promise<void>;
}

/** 앱으로 내보내기 (Electron 에디터에만 있다). 하는 일은 main의 src/export */
export interface ExportApi {
  /** 만들 수 있는 대상과, 못 만들면 그 까닭 */
  targets(): Promise<{target: string; problem: string | null}[]>;
  /** 저장한 프로젝트를 살펴본다: 빠진 에셋(그래도 됨), 내보낼 수 없는 까닭 */
  check(project: string): Promise<{missing: string[]; problems: string[]; name: string; id: string; scene: string}>;
  pickDir(): Promise<string | null>;
  /** 그만두면 null */
  start(project: string, dir: string, targets: string[], step: (text: string) => void):
    Promise<{files: {target: string; path: string; size: number}[]; missing: string[]; notes: string[]} | null>;
  cancel(): void;
  /** 만든 파일을 운영체제의 파일 창에서 보인다 */
  reveal(file: string): void;
}

/** AI CLI 하나에 MCP 서버를 더하는 명령 */
export interface McpAdd {name: string; command: string}

/** preload(src/main/preload.ts)가 contextBridge로 내보내는 것. 이 밖의 Node·Electron 기능은 페이지에 없다. */
export interface PrismHost {
  version: string;
  platform: string;
  loadLayout(): Promise<unknown | null>;
  saveLayout(layout: unknown): Promise<void>;
  pickOpen(): Promise<FileSet | null>;
  pickSave(suggested: string): Promise<string | null>;
  /** 가져올 모델 파일들(glTF와 그 .bin·그림처럼 함께 쓰는 파일을 같이 고른다). 고르지 않으면 null */
  pickImport(): Promise<FileSet | null>;
  /** 디스크 경로의 모델과 그 파일이 가리키는 .bin·.mtl·그림 (AI가 부르는 file.import). 못 읽으면 까닭 */
  readModel?(path: string): Promise<FileSet | {error: string}>;
  /** 내보낼 모델 파일 자리(.glb·.gltf·.fbx·.obj·.usda·.stl·.ply·.dae·.3ds). 브라우저는 내려받을 파일 이름 */
  pickExport(suggested: string): Promise<string | null>;
  writeFiles(target: string, files: SavedFile[]): Promise<void>;
  /** 두 번 눌러 연 파일(운영체제가 넘긴 것)을 하나 꺼낸다. 없으면 null */
  takeOpened?(): Promise<FileSet | null>;
  onOpened?(fn: () => void): void;
  onMenu(fn: (action: MenuAction) => void): void;
  setTitle(title: string): void;
  /** macOS 시스템 메뉴바를 이 메뉴로 바꾼다. 고르면 onNativeMenu로 "메뉴.항목" 번호가 온다 (다른 운영체제는 아무 일도 안 함) */
  setNativeMenu?(menus: MenuSpec[]): void;
  onNativeMenu?(fn: (id: string, byKey: boolean) => void): void;
  /** 앱 끝내기와 개발자 도구: 창 위 띠의 메뉴가 부른다 (macOS는 시스템 메뉴바에 있다) */
  quit?(): void;
  toggleDevTools?(): void;
  /** MCP 서버(mcp/server.mjs)에 붙을 포트와 토큰. 토큰 파일은 main이 읽는다 */
  mcp: {port: number; token: string; add?: McpAdd[]};
  /** 그 포트에 서버가 떠 있는가(없을 때 웹소켓 연결 실패가 콘솔을 채우지 않게 main이 먼저 본다) */
  mcpReachable(): Promise<boolean>;
  /** 이번 실행의 엔진 (main이 정하고, 네이티브면 호스트가 준비될 때까지 기다린다) */
  startEngine?(): Promise<EngineChoice>;
  /** 웹 엔진의 자료를 네이티브로 옮겨야 하는가, 옮기기 */
  needsWebData?(): Promise<boolean>;
  importWebData?(files: {rel: string; bytes: Uint8Array}[]): Promise<number>;
  takeCarried?(): Promise<CarriedWork | null>;
  /** 옮겨 온 작업을 열었는지 알린다. 못 열었으면 파일이 남은 자리가 온다 */
  carriedOpened?(ok: boolean): Promise<string | null>;
  /** 네이티브 엔진이 갑자기 끝났다. main이 작업을 살린 뒤 페이지를 다시 읽는다 */
  onEngineLost?(fn: (why: string) => void): void;
  /** 이어 저장할 프로젝트 파일(target)과, 지금 보는 씬의 파일(file. .pscene일 수도 있다) */
  setDocument?(target: string | null, file: string | null): void;
  nativeHost?: NativeHostApi;
  updates?: UpdateApi;
  exporter?: ExportApi;
  terminal?: TerminalApi;
  aiTools?: AiToolsApi;
  /** 멈춤 기록에 엔진 명령의 시작(ms < 0)과 끝을 알린다. 인자는 넘기지 않는다 */
  markCommand?(name: string, ms: number): void;
  /** 잡히지 않은 오류와 엔진 중단. 멈춤 기록에는 종류만 남는다 */
  reportError?(message: string): void;
  /** 멈춤 기록 폴더를 운영체제 파일 창으로 연다 */
  openLogs?(): void;
  /** 엔진을 바꾼다. 하던 작업을 옮기고 페이지를 다시 읽는다 */
  switchEngine?(kind: EngineKind, work: WorkToCarry | null): Promise<void>;
}

export interface Platform {
  kind: 'electron' | 'browser';
  /** 엔진 파일(prism_viewer.js·.wasm)이 있는 주소, 끝에 / */
  engineBase: string;
  loadLayout(): Promise<unknown | null>;
  saveLayout(layout: unknown): Promise<void>;
  pickOpen(): Promise<FileSet | null>;
  /** 저장할 곳. 브라우저는 내려받을 파일 이름 */
  pickSave(suggested: string): Promise<string | null>;
  /** 가져올 모델 파일들. name은 가져올 주 파일(glTF·FBX 등), files는 같은 폴더에 둘 것 모두 */
  pickImport(): Promise<FileSet | null>;
  /** 디스크 경로의 모델과 딸린 파일 (Electron만). 네이티브 엔진이면 placed가 그 경로다. 못 읽으면 까닭을 던진다 */
  readModel?(path: string): Promise<FileSet>;
  /** 내보낼 모델 파일 자리(.glb·.gltf·.fbx·.obj·.usda·.stl·.ply·.dae·.3ds). 브라우저는 내려받을 파일 이름 */
  pickExport(suggested: string): Promise<string | null>;
  writeFiles(target: string, files: SavedFile[]): Promise<void>;
  /** 운영체제에서 두 번 눌러 연 파일 (Electron만) */
  opened?: {take(): Promise<FileSet | null>; onNew(fn: () => void): void};
  onMenu(fn: (action: MenuAction) => void): void;
  setTitle(title: string): void;
  /** 메뉴를 시스템 메뉴바에 두는 판(macOS Electron)에만 있다. 없으면 창 위 띠에 HTML 메뉴를 그린다 */
  nativeMenu?: {set(menus: MenuSpec[]): void; onPick(fn: (id: string, byKey: boolean) => void): void};
  /** 창 위 띠의 메뉴에 둘 앱 일 (윈도·리눅스 Electron만) */
  appMenu?: {quit(): void; toggleDevTools(): void};
  /** MCP 서버에 붙을 곳. 없으면 연결하지 않는다 */
  mcp: {port: number; token: string} | null;
  /** 서버가 떠 있는지 미리 볼 수 있으면 본다(Electron). 브라우저 판은 늘 true */
  mcpReachable(): Promise<boolean>;
  /** 이번 실행의 엔진을 띄운다. 브라우저 판은 늘 웹(WASM) */
  startEngine(): Promise<EngineChoice>;
  /** 네이티브 엔진일 때만 */
  nativeHost?: NativeHostApi;
  updates?: UpdateApi;
  /** 앱으로 내보내기 (Electron만) */
  exporter?: ExportApi;
  /** 터미널 (Electron만) */
  terminal?: TerminalApi;
  aiTools?: AiToolsApi;
  /** AI CLI에 MCP 서버를 더하는 명령, 이 컴퓨터의 실제 경로로 (Electron만) */
  mcpAdd?: McpAdd[];
  /** 멈춤 기록 (Electron만) */
  markCommand?(name: string, ms: number): void;
  reportError?(message: string): void;
  openLogs?(): void;
  /** 엔진을 바꾼다 (Electron만) */
  switchEngine?(kind: EngineKind, work: WorkToCarry | null): Promise<void>;
  takeCarried?(): Promise<CarriedWork | null>;
  carriedOpened?(ok: boolean): Promise<string | null>;
  onEngineLost?(fn: (why: string) => void): void;
  setDocument?(target: string | null, file: string | null): void;
}

export const LAYOUT_KEY = 'prism.editor.layout';

/** 가져오기 대화 상자에서 고를 수 있는 파일(모델과 함께 쓰는 .bin·그림) */
export const MODEL_EXTS = ['gltf', 'glb', 'bin', 'fbx', 'obj', 'mtl', 'usd', 'usda', 'usdc', 'usdz', 'dae', '3ds', 'stl', 'ply', 'png', 'jpg', 'jpeg', 'ktx2'];
/** 그중 가져올 주 파일(file.import에 넘길 것) */
export const MODEL_MAIN = /\.(gltf|glb|fbx|obj|usd|usda|usdc|usdz|dae|3ds|stl|ply)$/i;

export function electronPlatform(host: PrismHost): Platform {
  return {
    kind: 'electron',
    engineBase: 'engine/',  // 페이지와 같은 곳(prism://app/engine/)이라 CSP 'self'로 읽힌다
    loadLayout: () => host.loadLayout(),
    saveLayout: (l) => host.saveLayout(l),
    pickOpen: () => host.pickOpen(),
    pickSave: (s) => host.pickSave(s),
    pickImport: () => host.pickImport(),
    readModel: host.readModel && (async (p) => {
      const r = await host.readModel!(p);
      if ('error' in r) throw new Error(r.error);
      return r;
    }),
    pickExport: (s) => host.pickExport(s),
    writeFiles: (t, f) => host.writeFiles(t, f),
    opened: host.takeOpened && host.onOpened ? {take: () => host.takeOpened!(), onNew: (fn) => host.onOpened!(fn)} : undefined,
    onMenu: (fn) => host.onMenu(fn),
    setTitle: (t) => host.setTitle(t),
    nativeMenu: host.platform === 'darwin' && host.setNativeMenu && host.onNativeMenu
      ? {set: (m) => host.setNativeMenu!(m), onPick: (fn) => host.onNativeMenu!(fn)} : undefined,
    appMenu: host.platform !== 'darwin' && host.quit && host.toggleDevTools
      ? {quit: () => host.quit!(), toggleDevTools: () => host.toggleDevTools!()} : undefined,
    mcp: host.mcp,
    mcpReachable: () => host.mcpReachable(),
    async startEngine() {
      if (!host.startEngine) return {kind: 'wasm'};
      try {
        if (await host.needsWebData?.()) await host.importWebData!(await readWebData());
      } catch (e) {
        console.warn('웹 엔진의 설정을 옮기지 못함', e);  // 다음에 켤 때 다시 해 본다
      }
      return host.startEngine();
    },
    nativeHost: host.nativeHost,
    updates: host.updates,
    exporter: host.exporter,
    terminal: host.terminal,
    aiTools: host.aiTools,
    mcpAdd: host.mcp?.add,
    markCommand: host.markCommand,
    reportError: host.reportError,
    openLogs: host.openLogs,
    switchEngine: host.switchEngine ? (k, w) => host.switchEngine!(k, w) : undefined,
    takeCarried: host.takeCarried && (() => host.takeCarried!()),
    carriedOpened: host.carriedOpened && ((ok) => host.carriedOpened!(ok)),
    onEngineLost: host.onEngineLost && ((fn) => host.onEngineLost!(fn)),
    setDocument: host.setDocument && ((t, f) => host.setDocument!(t, f)),
  };
}

/** 브라우저 판. storage와 doc을 넣을 수 있어 테스트에서 가짜를 쓴다. */
export function browserPlatform(opts: {storage?: Storage; doc?: Document; engineBase?: string; mcp?: {port: number; token: string} | null} = {}): Platform {
  const storage = opts.storage ?? globalThis.localStorage;
  const doc = opts.doc ?? globalThis.document;
  return {
    kind: 'browser',
    engineBase: opts.engineBase ?? './engine/',
    async loadLayout() {
      const raw = storage.getItem(LAYOUT_KEY);
      if (!raw) return null;
      try {return JSON.parse(raw);} catch {return null;}
    },
    async saveLayout(layout) {storage.setItem(LAYOUT_KEY, JSON.stringify(layout));},
    pickOpen() {
      // 씬 파일과 그 에셋 폴더 파일을 함께 고를 수 있게 여러 개를 받는다
      return new Promise((resolve) => {
        const input = doc.createElement('input');
        input.type = 'file';
        input.multiple = true;
        input.accept = '.prism,.pscene,.pmesh,.json';
        input.onchange = async () => {
          const list = [...(input.files ?? [])];
          const project = list.find((f) => isProject(f.name));
          if (project) return resolve({path: project.name, name: project.name, files: [{rel: project.name, bytes: new Uint8Array(await project.arrayBuffer())}]});
          const scene = list.find((f) => f.name.endsWith('.pscene'));
          if (!scene) return resolve(null);
          const base = scene.name.replace(/\.pscene$/, '');
          const files = await Promise.all(list.map(async (f) => ({
            rel: f === scene ? f.name : `${base}.assets/${f.name}`,
            bytes: new Uint8Array(await f.arrayBuffer()),
          })));
          resolve({path: scene.name, name: scene.name, files});
        };
        input.click();
      });
    },
    async pickSave(suggested) {return suggested || 'scene.prism';},
    async pickExport(suggested) {return suggested || 'model.glb';},
    pickImport() {
      return new Promise((resolve) => {
        const input = doc.createElement('input');
        input.type = 'file';
        input.multiple = true;
        input.accept = MODEL_EXTS.map((e) => `.${e}`).join(',');
        input.onchange = async () => {
          const list = [...(input.files ?? [])];
          const main = list.find((f) => MODEL_MAIN.test(f.name));
          if (!main) return resolve(null);
          const files = await Promise.all(list.map(async (f) => ({rel: f.name, bytes: new Uint8Array(await f.arrayBuffer())})));
          resolve({path: main.name, name: main.name, files});
        };
        input.click();
      });
    },
    async writeFiles(_target, files) {
      for (const f of files) {
        const a = doc.createElement('a');
        a.href = URL.createObjectURL(new Blob([(f.bytes ?? new Uint8Array()) as BlobPart]));
        a.download = f.rel.split('/').pop()!;
        a.click();
        setTimeout(() => URL.revokeObjectURL(a.href), 1000);
      }
    },
    startEngine: async () => ({kind: 'wasm'}),
    onMenu() {},  // 브라우저 판은 운영체제 메뉴가 없다(HTML 메뉴 줄만)
    setTitle(t) {doc.title = t;},
    mcp: opts.mcp ?? null,
    mcpReachable: async () => true,
  };
}

export function detectPlatform(): Platform {
  const host = (globalThis as {prismHost?: PrismHost}).prismHost;
  if (host) return electronPlatform(host);
  const q = new URLSearchParams(globalThis.location?.search ?? '');
  const token = q.get('mcpToken');
  return browserPlatform({engineBase: q.get('engine') ?? undefined,
    mcp: token ? {token, port: Number(q.get('mcpPort') ?? 7357)} : null});
}
