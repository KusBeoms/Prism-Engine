// preload: 페이지에 정해 둔 함수만 내보낸다(contextIsolation·sandbox). Node·Electron의 나머지는 페이지에 없다.
import {contextBridge, ipcRenderer} from 'electron';

contextBridge.exposeInMainWorld('prismHost', {
  version: process.versions.electron,
  platform: process.platform,
  loadLayout: () => ipcRenderer.invoke('layout:load'),
  saveLayout: (layout: unknown) => ipcRenderer.invoke('layout:save', layout),
  pickOpen: () => ipcRenderer.invoke('file:pick-open'),
  pickSave: (suggested: string) => ipcRenderer.invoke('file:pick-save', suggested),
  writeFiles: (target: string, files: {rel: string; bytes: Uint8Array}[]) => ipcRenderer.invoke('file:write', target, files),
  onMenu: (fn: (action: string) => void) => ipcRenderer.on('menu', (_e, action: string) => fn(action)),
  setTitle: (title: string) => ipcRenderer.send('window:title', title),
});
