// preload: 페이지에 정해 둔 함수만 내보낸다(contextIsolation·sandbox). Node·Electron의 나머지는 페이지에 없다.
import {contextBridge, ipcRenderer} from 'electron';

// main이 창을 만들 때 넘긴 MCP 포트·토큰(--prism-mcp=<포트>:<토큰>)
const mcpArg = process.argv.find((a) => a.startsWith('--prism-mcp='))?.slice('--prism-mcp='.length) ?? '';
const [mcpPort, ...mcpToken] = mcpArg.split(':');
const mcpAdd = process.argv.find((a) => a.startsWith('--prism-mcp-add='))?.slice('--prism-mcp-add='.length);

// 멈춤 기록: main의 물음에 답하고(화면이 막히면 답이 늦는다), 500 ms 넘게 막은 일을 알린다
ipcRenderer.on('freeze:ask', () => ipcRenderer.send('freeze:answer'));
new PerformanceObserver((list) => {
  for (const e of list.getEntries()) if (e.duration >= 500) ipcRenderer.send('freeze:long', e.duration);
}).observe({entryTypes: ['longtask']});
contextBridge.exposeInMainWorld('prismHost', {
  version: process.versions.electron,
  platform: process.platform,
  loadLayout: () => ipcRenderer.invoke('layout:load'),
  saveLayout: (layout: unknown) => ipcRenderer.invoke('layout:save', layout),
  pickOpen: () => ipcRenderer.invoke('file:pick-open'),
  pickSave: (suggested: string) => ipcRenderer.invoke('file:pick-save', suggested),
  pickImport: () => ipcRenderer.invoke('file:pick-import'),
  readModel: (path: string) => ipcRenderer.invoke('file:read-model', path),
  pickExport: (suggested: string) => ipcRenderer.invoke('file:pick-export', suggested),
  writeFiles: (target: string, files: {rel: string; bytes?: Uint8Array; from?: string}[]) => ipcRenderer.invoke('file:write', target, files),
  takeOpened: () => ipcRenderer.invoke('file:take-opened'),
  onOpened: (fn: () => void) => ipcRenderer.on('file:opened', () => fn()),
  onMenu: (fn: (action: string) => void) => ipcRenderer.on('menu', (_e, action: string) => fn(action)),
  setNativeMenu: (menus: unknown) => ipcRenderer.send('menu:set', menus),
  onNativeMenu: (fn: (id: string, byKey: boolean) => void) => ipcRenderer.on('menu:pick', (_e, id: string, byKey: boolean) => fn(id, byKey)),
  setTitle: (title: string) => ipcRenderer.send('window:title', title),
  quit: () => ipcRenderer.send('app:quit'),
  toggleDevTools: () => ipcRenderer.send('window:devtools'),
  mcp: {port: Number(mcpPort) || 7357, token: mcpToken.join(':'), add: mcpAdd ? JSON.parse(decodeURIComponent(mcpAdd)) : []},
  mcpReachable: () => ipcRenderer.invoke('mcp:reachable'),
  // 멈춤 기록: 엔진 명령의 시작(ms < 0)과 끝. 이름만 넘긴다
  markCommand: (name: string, ms: number) => ipcRenderer.send('freeze:mark', name, ms),
  // 오류 글은 main이 정해진 낱말로 바꿔 종류만 적는다
  reportError: (message: string) => ipcRenderer.send('freeze:error', String(message).slice(0, 500)),
  openLogs: () => ipcRenderer.send('freeze:open'),
  // 엔진: main이 정하고 띄운다. 네이티브면 아래 nativeHost로 막고 묻고 그림을 받는다
  startEngine: () => ipcRenderer.invoke('engine:start'),
  switchEngine: (kind: 'wasm' | 'native', work: unknown) => ipcRenderer.invoke('engine:switch', kind, work),
  needsWebData: () => ipcRenderer.invoke('engine:needs-web-data'),
  importWebData: (files: unknown) => ipcRenderer.invoke('engine:import-web-data', files),
  takeCarried: () => ipcRenderer.invoke('engine:take-carried'),
  carriedOpened: (ok: boolean) => ipcRenderer.invoke('engine:carried-opened', ok),
  onEngineLost: (fn: (why: string) => void) => ipcRenderer.on('engine:lost', (_e, why: string) => fn(why)),
  setDocument: (target: string | null, file: string | null) => ipcRenderer.send('engine:document', target, file),
  // 자동 업데이트: 설치한 앱에서만 main이 --prism-updates를 넘긴다
  updates: process.argv.includes('--prism-updates') ? {
    get: () => ipcRenderer.invoke('update:get'),
    check: () => ipcRenderer.send('update:check'),
    apply: () => ipcRenderer.send('update:apply'),
    setAuto: (auto: boolean) => ipcRenderer.send('update:auto', auto),
    openPage: () => ipcRenderer.send('update:page'),
    onChange: (fn: (s: unknown) => void) => {
      const on = (_e: unknown, s: unknown) => fn(s);
      ipcRenderer.on('update:state', on);
      return () => {ipcRenderer.off('update:state', on);};
    },
  } : undefined,
  terminal: {
    open: (cols: number, rows: number, title?: string) => ipcRenderer.invoke('terminal:open', cols, rows, title),
    list: () => ipcRenderer.invoke('terminal:list'),
    write: (id: number, text: string) => ipcRenderer.send('terminal:write', id, text),
    resize: (id: number, cols: number, rows: number) => ipcRenderer.send('terminal:resize', id, cols, rows),
    ack: (id: number, n: number) => ipcRenderer.send('terminal:ack', id, n),
    close: (id: number) => ipcRenderer.send('terminal:close', id),
    onData: (fn: (id: number, text: string) => void) => ipcRenderer.on('terminal:data', (_e, id: number, text: string) => fn(id, text)),
    onExit: (fn: (id: number, code: number) => void) => ipcRenderer.on('terminal:exit', (_e, id: number, code: number) => fn(id, code)),
    onFolder: (fn: (folder: string) => void) => ipcRenderer.on('terminal:folder', (_e, folder: string) => fn(folder)),
  },
  aiTools: {
    list: () => ipcRenderer.invoke('ai:list'),
    set: (id: string, on: boolean) => ipcRenderer.invoke('ai:set', id, on),
  },
  exporter: {
    targets: () => ipcRenderer.invoke('export:targets'),
    check: (project: string) => ipcRenderer.invoke('export:check', project),
    pickDir: () => ipcRenderer.invoke('export:pick-dir'),
    start: async (project: string, dir: string, targets: string[], step: (text: string) => void) => {
      const on = (_e: unknown, text: string) => step(text);
      ipcRenderer.on('export:step', on);
      try {return await ipcRenderer.invoke('export:start', project, dir, targets);} finally {ipcRenderer.off('export:step', on);}
    },
    cancel: () => ipcRenderer.send('export:cancel'),
    reveal: (file: string) => ipcRenderer.send('export:reveal', file),
  },
  nativeHost: {
    sync: (op: string, ...args: unknown[]) => ipcRenderer.sendSync('host:sync', op, ...args),
    frame: (w: number, h: number, ratio: number, dt: number, input: unknown[]) => ipcRenderer.invoke('host:frame', w, h, ratio, dt, input),
  },
});
