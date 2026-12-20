// 파일 메뉴의 일: 새로, 열기, 저장, 다른 이름으로 저장. 엔진 명령(file.*)과 Platform 파일 접점을 잇는다.
// 엔진은 운영체제 파일 대신 엔진 FS 안 거울(/work/N/)에 쓴다. 그래서 누가 file.save를 불러도(메뉴, 명령 찾기, MCP)
// 거울이 바뀌면 syncSaved가 사람이 고른 운영체제 파일에 다시 쓴다. 디스크 경로를 받는 file.* 명령은 MCP에서 막는다.

/** 경로를 받는 file.* 명령. 이 앱에서는 경로가 엔진 FS 안이라 AI가 준 디스크 경로는 뜻이 없다. */
const PATH_COMMANDS = new Set(['file.open', 'file.save', 'file.save.as', 'file.import', 'file.export']);
import {baseName, collectSaved, fingerprint, openFileSet, save, saveAs, type Engine, type OpenDoc} from './engine.js';
import type {Platform} from './platform.js';

export class Documents {
  /** 씬 이름 → 연 파일 */
  private docs = new Map<string, OpenDoc>();
  /** 거울 경로 → 마지막으로 운영체제 파일과 맞춘 내용의 지문 */
  private written = new Map<string, number>();
  private importSeq = 0;

  constructor(private engine: Engine, private platform: Platform, private notify: (level: 'info' | 'warn' | 'error', msg: string) => void) {}

  private active(): string {
    return (this.engine.call<{nodes?: unknown; scene: string}>('scene.tree', {depth: 1})).scene;
  }

  current(): OpenDoc | undefined {return this.docs.get(this.active());}

  /** 새 빈 씬: 이름은 "새 씬", 이미 있으면 "새 씬 2", "새 씬 3"… */
  newScene(): string {
    for (let i = 1; ; ++i) {
      const name = i === 1 ? '새 씬' : `새 씬 ${i}`;
      const r = this.engine.tryCall('scene.new', {name});
      if (r.ok) return name;
      if (i > 999) throw new Error(r.error);
    }
  }

  async open(): Promise<boolean> {
    const set = await this.platform.pickOpen();
    if (!set) return false;
    const doc = openFileSet(this.engine, set);
    this.docs.set(this.active(), doc);
    this.written.set(doc.enginePath, fingerprint(collectSaved(this.engine, doc.enginePath)));
    return true;
  }

  /** 모델 가져오기: 고른 파일들을 엔진 FS에 내려 file.import로 가져온다 (MCP에는 없는 길이라 사람만 쓴다) */
  async importModel(): Promise<boolean> {
    const set = await this.platform.pickImport();
    if (!set) return false;
    const dir = `${this.engine.fsRoot}/import/${++this.importSeq}`;
    this.engine.fs.mkdirTree(dir);
    for (const f of set.files) {
      if (f.rel.includes('/') || f.rel.includes('\\') || f.rel === '..') throw new Error(`잘못된 파일 이름: ${f.rel}`);
      this.engine.fs.writeFile(`${dir}/${f.rel}`, f.bytes);
    }
    this.engine.call('file.import', {path: `${dir}/${set.name}`});
    this.notify('info', `가져옴: ${set.name}`);
    return true;
  }

  /** 모델 내보내기: 고른 노드(없으면 씬 전체)를 엔진 FS에 내보낸 뒤 대화 상자로 고른 파일에 쓴다 */
  async exportModel(): Promise<boolean> {
    const target = await this.platform.pickExport(`${this.active() || 'model'}.glb`);
    if (!target) return false;
    const name = baseName(target);
    const dir = `${this.engine.fsRoot}/export/${++this.importSeq}`;
    this.engine.fs.mkdirTree(dir);
    this.engine.call('file.export', {path: `${dir}/${name}`});
    await this.platform.writeFiles(target, [{rel: name, bytes: this.engine.fs.readFile(`${dir}/${name}`)}]);
    this.notify('info', `내보냄: ${target}`);
    return true;
  }

  async save(): Promise<boolean> {
    const doc = this.current();
    if (!doc) return this.saveAs();
    const files = save(this.engine, doc);
    await this.write(doc, files);
    this.notify('info', `저장함: ${doc.target}`);
    return true;
  }

  async saveAs(): Promise<boolean> {
    const suggested = this.current()?.name ?? `${this.active() || 'scene'}.pscene`;
    const target = await this.platform.pickSave(suggested);
    if (!target) return false;
    const {doc, files} = saveAs(this.engine, target);
    this.docs.set(this.active(), doc);
    await this.write(doc, files);
    this.notify('info', `저장함: ${target}`);
    return true;
  }

  /** 운영체제 파일에 쓴다. 지문을 먼저 남겨, 쓰는 동안 syncSaved가 같은 것을 또 쓰지 않게 한다. */
  private async write(doc: OpenDoc, files: {rel: string; bytes: Uint8Array}[]): Promise<void> {
    const before = this.written.get(doc.enginePath);
    this.written.set(doc.enginePath, fingerprint(files));
    try {
      await this.platform.writeFiles(doc.target, files);
    } catch (e) {
      if (before === undefined) this.written.delete(doc.enginePath);
      else this.written.set(doc.enginePath, before);
      throw e;
    }
  }

  /** 엔진이 거울에 새로 저장한 연 파일을 운영체제 파일에 쓴다. 쓴 것이 없거나 다 썼으면 null, 못 쓰면 그 까닭. */
  async syncSaved(): Promise<string | null> {
    for (const doc of this.docs.values()) {
      if (!this.engine.fs.exists(doc.enginePath)) continue;
      const files = collectSaved(this.engine, doc.enginePath);
      const fp = fingerprint(files);
      if (this.written.get(doc.enginePath) === fp) continue;
      try {
        await this.write(doc, files);
      } catch (e) {
        const why = `엔진에는 저장했지만 ${doc.target}에 쓰지 못함: ${(e as Error).message}`;
        this.notify('error', why);
        return why;
      }
      this.notify('info', `저장함: ${doc.target}`);
    }
    return null;
  }

  /** MCP가 부르는 file.* 중 엔진 FS 밖 경로를 쓰는 것을 막는다. 사람이 연 파일의 저장(file.save, 경로 없이)은 통과. */
  mcpGuard(command: string, args: unknown): string | null {
    if (!PATH_COMMANDS.has(command)) return null;
    const path = (args as {path?: unknown} | null)?.path;
    if (command === 'file.save' && (path === undefined || [...this.docs.values()].some((d) => d.enginePath === path))) {
      return this.current() ? null : '이 씬은 아직 디스크 파일이 없음. 사람이 파일 > 다른 이름으로 저장으로 처음 저장해야 함';
    }
    return 'Electron 에디터에서는 디스크 파일을 사람이 파일 메뉴(대화 상자)로 고른다. AI는 사람이 연 씬을 file_save(경로 없이)로 저장할 수 있다';
  }

  title(dirty: boolean): string {
    const doc = this.current();
    const name = doc ? baseName(doc.target) : this.active();
    return `${dirty ? '● ' : ''}${name} — Prism Editor`;
  }
}
