// 게임 스크립트 뒷일 (스크립트 창이 닫혀 있어도 돈다): 고친 .ts를 JS로 바꿔 script.file.compiled로 넣고, 연 씬 파일과 같이 디스크에 쓴다.
// 바꾸기는 기록이 바뀔 때와, 게임을 시작하거나 파일을 저장하기 바로 전에 한다.
import {tsToJs, type Engine} from '@prism/editor';

export interface ScriptFile {path: string; size: number; script: boolean; compiled: boolean; values: Record<string, unknown>}

/** 스크립트 목록 (script 플러그인이 없으면 빈 목록) */
export function listScripts(engine: Engine): {files: ScriptFile[]; blocked: boolean} {
  const r = engine.tryCall('script.list');
  return r.ok ? r.result as {files: ScriptFile[]; blocked: boolean} : {files: [], blocked: false};
}

/** 바꾸지 못한 .ts와 까닭. 스크립트 창이 오류 목록에 보인다 */
export const compileErrors = new Map<string, string>();

export class ScriptService {
  /** 바꾸지 못한 글: 같은 글로 다시 알리지 않는다 */
  private bad = new Map<string, string>();
  private lastHash = '';

  constructor(private engine: Engine, private sync: () => Promise<unknown>,
    private notify: (level: 'info' | 'warn' | 'error', msg: string) => void) {}

  /** JS가 없는 .ts를 모두 바꿔 넣는다. 넣은 수 */
  compile(): number {
    let n = 0;
    compileErrors.clear();
    for (const f of listScripts(this.engine).files) {
      if (f.compiled || f.path.endsWith('.d.ts')) continue;
      const g = this.engine.tryCall('script.file.get', {path: f.path});
      if (!g.ok) continue;
      const text = (g.result as {text: string}).text;
      try {
        const r = this.engine.tryCall('script.file.compiled', {path: `${f.path.slice(0, -3)}.js`, text: tsToJs(text, f.path)});
        if (!r.ok) throw new Error(`${f.path}: ${r.error}`);
        this.bad.delete(f.path);
        ++n;
      } catch (e) {
        const why = (e as Error).message;
        compileErrors.set(f.path, why);
        if (this.bad.get(f.path) !== text) this.notify('error', why);
        this.bad.set(f.path, text);
      }
    }
    return n;
  }

  /** 기록이 바뀔 때 부른다 */
  onHistory(): void {
    this.compile();
    const r = this.engine.tryCall('script.get');
    const hash = r.ok ? JSON.stringify(r.result) : '';
    if (hash === this.lastHash) return;
    const first = this.lastHash === '';
    this.lastHash = hash;
    if (!first) void this.sync();
  }

  start(): void {
    this.engine.before.add((command) => {
      if (command === 'play.start' || command === 'file.save' || command === 'file.save.as') this.compile();
    });
  }
}
