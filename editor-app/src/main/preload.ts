// preload: 페이지에 정해 둔 함수만 내보낸다(contextIsolation·sandbox). Node·Electron의 나머지는 페이지에 없다.
import {contextBridge, ipcRenderer} from 'electron';

// main이 창을 만들 때 넘긴 MCP 포트·토큰(--prism-mcp=<포트>:<토큰>)
const mcpArg = process.argv.find((a) => a.startsWith('--prism-mcp='))?.slice('--prism-mcp='.length) ?? '';
const [mcpPort, ...mcpToken] = mcpArg.split(':');

contextBridge.exposeInMainWorld('prismHost', {
  version: process.versions.electron,
  platform: process.platform,
  loadLayout: () => ipcRenderer.invoke('layout:load'),
  saveLayout: (layout: unknown) => ipcRenderer.invoke('layout:save', layout),
  pickOpen: () => ipcRenderer.invoke('file:pick-open'),
  pickSave: (suggested: string) => ipcRenderer.invoke('file:pick-save', suggested),
  pickImport: () => ipcRenderer.invoke('file:pick-import'),
  pickExport: (suggested: string) => ipcRenderer.invoke('file:pick-export', suggested),
  writeFiles: (target: string, files: {rel: string; bytes?: Uint8Array; from?: string}[]) => ipcRenderer.invoke('file:write', target, files),
  takeOpened: () => ipcRenderer.invoke('file:take-opened'),
  onOpened: (fn: () => void) => ipcRenderer.on('file:opened', () => fn()),
  onMenu: (fn: (action: string) => void) => ipcRenderer.on('menu', (_e, action: string) => fn(action)),
  setNativeMenu: (menus: unknown) => ipcRenderer.send('menu:set', menus),
  onNativeMenu: (fn: (id: string, byKey: boolean) => void) => ipcRenderer.on('menu:pick', (_e, id: string, byKey: boolean) => fn(id, byKey)),
  setTitle: (title: string) => ipcRenderer.send('window:title', title),
  mcp: {port: Number(mcpPort) || 7357, token: mcpToken.join(':')},
  mcpReachable: () => ipcRenderer.invoke('mcp:reachable'),
  // 엔진 고르기(4단계): main이 정한 엔진. 네이티브면 호스트에 막고 묻는 길과 그림 받기
  engineChoice: () => ipcRenderer.sendSync('engine:choice'),
  switchEngine: (kind: 'wasm' | 'native') => ipcRenderer.send('engine:switch', kind),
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
