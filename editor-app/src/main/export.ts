// 앱으로 내보내기의 main 쪽: 폴더 고르기, 내보내기, 그만두기, 결과 보여 주기. 만드는 일은 src/export가 한다.
// 페이지는 이번에 사람이 연·저장한 .prism만 내보낼 수 있고, 쓰는 곳은 사람이 대화 상자로 고른 폴더뿐이다.
import {dialog, ipcMain, shell, type BrowserWindow} from 'electron';
import * as path from 'node:path';
import {exportGame, targetProblem, TARGETS, type Kit, type Target} from '../export/game.js';
import {readProject} from '../export/project.js';

export function registerExport(win: BrowserWindow, kit: Kit, chosen: ReadonlySet<string>): void {
  const dirs = new Set<string>(), made = new Set<string>();
  let running: AbortController | null = null;
  const project = (p: unknown) => {
    const file = path.resolve(String(p));
    if (!chosen.has(file) || !/\.prism$/i.test(file)) throw new Error('이번에 열거나 저장한 프로젝트(.prism)만 내보낼 수 있음');
    return file;
  };
  ipcMain.handle('export:targets', () => Promise.all(TARGETS.map(async (target) => ({target, problem: await targetProblem(target, kit)}))));
  ipcMain.handle('export:check', async (_e, p: unknown) => {
    const {missing, problems, settings} = await readProject(project(p));
    return {missing, problems, name: settings.name, id: settings.id, scene: settings.scene};
  });
  ipcMain.handle('export:pick-dir', async () => {
    const r = await dialog.showOpenDialog(win, {title: '내보낼 폴더', buttonLabel: '여기에 내보내기', properties: ['openDirectory', 'createDirectory']});
    if (r.canceled || !r.filePaths[0]) return null;
    const dir = path.resolve(r.filePaths[0]);
    dirs.add(dir);
    return dir;
  });
  ipcMain.handle('export:start', async (_e, p: unknown, d: unknown, wanted: unknown) => {
    if (running) throw new Error('이미 내보내는 중');
    const file = project(p), out = path.resolve(String(d));
    if (!dirs.has(out)) throw new Error('대화 상자로 고른 폴더에만 쓸 수 있음');
    const targets = TARGETS.filter((t) => Array.isArray(wanted) && (wanted as Target[]).includes(t));
    running = new AbortController();
    try {
      const r = await exportGame({project: file, out, targets, kit, signal: running.signal, identity: process.env.PRISM_CODESIGN_IDENTITY,
        step: (text) => {if (!win.isDestroyed()) win.webContents.send('export:step', text);}});
      r.files.forEach((f) => made.add(f.path));
      return r;
    } catch (e) {
      if (running.signal.aborted) return null;
      throw e;
    } finally {
      running = null;
    }
  });
  ipcMain.on('export:cancel', () => running?.abort());
  ipcMain.on('export:reveal', (_e, p: unknown) => {if (made.has(String(p))) shell.showItemInFolder(String(p));});
}
