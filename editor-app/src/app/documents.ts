// 파일 메뉴의 일: 새로, 열기, 저장, 다른 이름으로 저장. 엔진 명령(file.*)과 Platform 파일 접점을 잇는다.
import {baseName, openFileSet, save, saveAs, type Engine, type OpenDoc} from './engine.js';
import type {Platform} from './platform.js';

export class Documents {
  /** 씬 이름 → 연 파일 */
  private docs = new Map<string, OpenDoc>();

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
    return true;
  }

  async save(): Promise<boolean> {
    const doc = this.current();
    if (!doc) return this.saveAs();
    const files = save(this.engine, doc);
    await this.platform.writeFiles(doc.target, files);
    this.notify('info', `저장함: ${doc.target}`);
    return true;
  }

  async saveAs(): Promise<boolean> {
    const suggested = this.current()?.name ?? `${this.active() || 'scene'}.pscene`;
    const target = await this.platform.pickSave(suggested);
    if (!target) return false;
    const {doc, files} = saveAs(this.engine, target);
    await this.platform.writeFiles(target, files);
    this.docs.set(this.active(), doc);
    this.notify('info', `저장함: ${target}`);
    return true;
  }

  title(dirty: boolean): string {
    const doc = this.current();
    const name = doc ? baseName(doc.target) : this.active();
    return `${dirty ? '● ' : ''}${name} — Prism Editor`;
  }
}
