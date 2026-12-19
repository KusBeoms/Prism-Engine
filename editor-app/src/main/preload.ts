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
  writeFiles: (target: string, files: {rel: string; bytes: Uint8Array}[]) => ipcRenderer.invoke('file:write', target, files),
  onMenu: (fn: (action: string) => void) => ipcRenderer.on('menu', (_e, action: string) => fn(action)),
  setTitle: (title: string) => ipcRenderer.send('window:title', title),
  mcp: {port: Number(mcpPort) || 7357, token: mcpToken.join(':')},
  mcpReachable: () => ipcRenderer.invoke('mcp:reachable'),
});
