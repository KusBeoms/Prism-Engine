// 파일 메뉴의 일: 새로, 열기, 저장, 다른 이름으로 저장. 엔진 명령(file.*)과 Platform 파일 접점을 잇는다.
// 엔진은 운영체제 파일 대신 엔진 FS 안 거울(/work/N/)에 쓴다. 그래서 누가 file.save를 불러도(메뉴, 명령 찾기, MCP)
// 거울이 바뀌면 syncSaved가 사람이 고른 운영체제 파일에 다시 쓴다. AI(MCP)가 준 디스크 경로는 file.import만 받아
// 앱이 그 파일을 읽어 엔진에 넘기고, 파일을 열거나 쓰는 나머지 file.* 는 막는다.

/** 경로를 받는 file.* 중 AI가 부르면 막는 것. 이 앱에서는 경로가 엔진 FS 안이라 AI가 준 디스크 경로는 뜻이 없다. */
const PATH_COMMANDS = new Set(['file.open', 'file.save', 'file.save.as', 'file.save.copy', 'file.export']);
import {baseName, collectSaved, isProject, openFileSet, save, saveAs, saveCopy, savedStamp, type Engine, type OpenDoc, type SavedFile} from './engine.js';
import type {CarriedWork, FileSet, Platform, WorkToCarry} from './platform.js';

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

  /** 지금 씬의 파일. 아직 파일이 없는 새 씬이고 연 프로젝트가 하나면 그 프로젝트(엔진의 file.save와 같은 규칙) */
  current(): OpenDoc | undefined {
    const own = this.docs.get(this.active());
    if (own) return own;
    const open = new Set([...this.docs.values()].filter((d) => isProject(d.name)));
    return open.size === 1 ? [...open][0] : undefined;
  }

  /** 엔진이 아는 씬→파일을 받아 적는다: 프로젝트 하나에 씬이 여럿이다 */
  private link(doc: OpenDoc): void {
    const r = this.engine.tryCall('file.status');
    const scenes = r.ok ? (r.result as {scenes?: {name: string; path: string}[]}).scenes ?? [] : [];
    const names = scenes.filter((s) => s.path === doc.enginePath).map((s) => s.name);
    for (const [name, d] of this.docs) if (scenes.length && !scenes.some((s) => s.name === name && s.path === d.enginePath)) this.docs.delete(name);
    for (const name of names.length ? names : [this.active()]) this.docs.set(name, doc);
    this.tell();
  }

  /** main에 지금 연 파일을 알린다: 엔진이 죽어도 이어 저장할 프로젝트와, 터미널이 열릴 폴더를 정할 파일 */
  tell(): void {
    this.platform.setDocument?.(this.target(), (this.current() ?? [...this.docs.values()].at(-1))?.target ?? null);
  }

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
    return set ? this.openSet(set) : false;
  }

  /** 고른(또는 운영체제에서 두 번 누른) 파일을 연다. 이미 연 파일이면 그 씬으로 간다 */
  openSet(set: FileSet): boolean {
    for (const [name, d] of this.docs)
      if (d.target === set.path && this.platform.kind === 'electron' && this.engine.tryCall('scene.open', {name}).ok) return true;
    const doc = openFileSet(this.engine, set);
    this.link(doc);
    this.written.set(doc.enginePath, savedStamp(this.engine, doc.enginePath));
    return true;
  }

  /** 열린 씬이 모두 한 프로젝트 파일의 것이면 그 파일 (엔진이 바뀌어도 이어서 저장할 곳) */
  target(): string | null {
    const all = new Set(this.docs.values());
    const only = all.size === 1 ? [...all][0] : undefined;
    return only && isProject(only.name) ? only.target : null;
  }

  /** 엔진을 바꾸기 전: 하던 작업을 사본으로 저장해 넘길 꼴로. 빈 씬뿐이면 null */
  carry(): WorkToCarry | null {
    const {scenes} = this.engine.call<{scenes: {path: string; dirty: boolean}[]}>('file.status');
    if (!scenes.some((s) => s.path || s.dirty)) return null;
    const {bytes, from} = saveCopy(this.engine);
    return {bytes, from, target: this.target(), dirty: scenes.some((s) => s.dirty)};
  }

  /** 다른 엔진에서 옮겨 온 작업을 연다. 저장 안 한 것이면 그대로 저장 안 된 상태로, 저장할 파일이 있으면 이어 둔다 */
  openCarried(work: CarriedWork): void {
    const doc = openFileSet(this.engine, work, work.dirty || !work.path);
    if (work.path) this.link(doc);
    this.written.set(doc.enginePath, savedStamp(this.engine, doc.enginePath));
  }

  /** 운영체제가 넘긴 파일들을 차례로 연다 */
  async openPending(): Promise<void> {
    for (let set; (set = await this.platform.opened?.take());) this.openSet(set);
  }

  /** 모델과 딸린 파일들을 엔진 FS에 내려 놓고 엔진이 읽을 경로를 돌려준다. "/"로 시작하는 rel은 모델에 절대 경로로 적힌 그림이라 그 자리에 둔다 */
  private placeModel(set: FileSet): string {
    if (set.placed) return set.placed;
    const dir = `${this.engine.fsRoot}/import/${++this.importSeq}`;
    for (const f of set.files) {
      if (f.rel.split('/').includes('..')) throw new Error(`잘못된 파일 이름: ${f.rel}`);
      const to = f.rel.startsWith('/') ? f.rel : `${dir}/${f.rel}`;
      this.engine.fs.mkdirTree(to.slice(0, to.lastIndexOf('/')) || '/');
      this.engine.fs.writeFile(to, f.bytes);
    }
    return `${dir}/${set.name}`;
  }

  /** 모델 가져오기: 대화 상자로 고른 파일들을 file.import로 가져온다 */
  async importModel(): Promise<boolean> {
    const set = await this.platform.pickImport();
    if (!set) return false;
    this.engine.call('file.import', {path: this.placeModel(set)});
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
    this.link(doc);
    await this.write(doc, files);
    this.notify('info', `저장함: ${doc.target}`);
    return true;
  }

  /** 다른 이름으로 저장. 기본은 모두 담는 프로젝트(.prism), sceneOnly면 지금 씬만(.pscene) */
  async saveAs(sceneOnly = false): Promise<boolean> {
    const base = sceneOnly ? this.active() : this.current()?.name.replace(/\.(prism|pscene)$/i, '') ?? this.active();
    const suggested = `${(base || 'scene').replace(/[\\/:*?"<>|]/g, '_')}${sceneOnly ? '.pscene' : '.prism'}`;
    const target = await this.platform.pickSave(suggested);
    if (!target) return false;
    const {doc, files} = saveAs(this.engine, target);
    this.link(doc);
    await this.write(doc, files);
    this.notify('info', `저장함: ${target}`);
    return true;
  }

  /** 프로젝트 파일(.prism)로 저장하고 그 자리를 돌려준다. 연 것이 씬 파일이거나 없으면 자리를 묻는다 */
  async saveProject(): Promise<string | null> {
    const now = this.current();
    if (!(now && isProject(now.name) ? await this.save() : await this.saveAs())) return null;
    const doc = this.current();
    if (!doc || !isProject(doc.name)) throw new Error('프로젝트(.prism)로 저장해야 합니다');
    return doc.target;
  }

  /** 운영체제 파일에 쓴다. 지문을 먼저 남겨, 쓰는 동안 syncSaved가 같은 것을 또 쓰지 않게 한다. */
  private async write(doc: OpenDoc, files: SavedFile[]): Promise<void> {
    const before = this.written.get(doc.enginePath);
    this.written.set(doc.enginePath, savedStamp(this.engine, doc.enginePath));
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
    for (const doc of new Set(this.docs.values())) {
      if (!this.engine.fs.exists(doc.enginePath)) continue;
      if (this.written.get(doc.enginePath) === savedStamp(this.engine, doc.enginePath)) continue;
      try {
        this.link(doc);
        await this.write(doc, collectSaved(this.engine, doc.enginePath));
      } catch (e) {
        const why = `엔진에는 저장했지만 ${doc.target}에 쓰지 못함: ${(e as Error).message}`;
        this.notify('error', why);
        return why;
      }
      this.notify('info', `저장함: ${doc.target}`);
    }
    return null;
  }

  /** MCP가 부른 file.import의 디스크 경로를 엔진이 읽을 수 있는 경로로 바꾼다: 앱이 모델과 딸린 파일을 읽어 엔진 FS에 둔다.
   *  다른 명령과, 엔진이 어차피 거절할 부르기(MCP 꺼짐, path 없음)는 디스크를 읽지 않고 그대로 넘긴다 */
  async mcpArgs(command: string, args: unknown): Promise<unknown> {
    const path = (args as {path?: unknown} | null)?.path;
    if (command !== 'file.import' || typeof path !== 'string' || !path) return args;
    const mcp = this.engine.tryCall('mcp.status');
    if (mcp.ok && (mcp.result as {enabled?: boolean}).enabled === false) return args;
    return {...(args as object), path: this.placeModel(await this.platform.readModel!(path))};
  }

  /** MCP가 부르는 file.* 중 이 앱이 받지 않는 것을 막는다. 사람이 연 파일의 저장(file.save, 경로 없이)과 모델 가져오기는 통과. */
  mcpGuard(command: string, args: unknown): string | null {
    if (command === 'file.import' && !this.platform.readModel)
      return '브라우저 판은 디스크의 파일을 읽지 못한다. 사람이 파일 > 모델 가져오기로 고르거나 Electron 에디터를 쓴다';
    if (!PATH_COMMANDS.has(command)) return null;
    const path = (args as {path?: unknown} | null)?.path;
    if (command === 'file.save' && (path === undefined || [...this.docs.values()].some((d) => d.enginePath === path))) {
      return this.current() ? null : '이 씬은 아직 디스크 파일이 없음. 사람이 파일 > 다른 이름으로 저장으로 처음 저장해야 함';
    }
    return 'Electron 에디터에서는 디스크 파일을 사람이 파일 메뉴(대화 상자)로 고른다. AI는 사람이 연 씬을 file_save(경로 없이)로 저장하고, 모델은 file_import에 디스크 경로를 주어 가져올 수 있다';
  }

  title(dirty: boolean): string {
    const doc = this.current();
    const name = doc ? baseName(doc.target) : this.active();
    return `${dirty ? '● ' : ''}${name} — Prism Editor`;
  }
}
