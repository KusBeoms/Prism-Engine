// 2D 화면 뒷일 (작업대 창이 닫혀 있어도 돈다):
// - .ts가 바뀌면(사람이든 AI든) 같은 이름 .js로 바꿔 ui.file.compiled로 넣는다 (앱 웹뷰는 JS만 읽는다)
// - 화면 파일이 바뀌면 연 씬 파일과 같이 디스크에 쓴다 (씬 옆 <씬>.assets/ui)
// - ui.preview.capture 요청을 받아 숨긴 미리보기에서 그려 ui.preview.put으로 돌려준다 (AI가 화면을 본다)
import {tsToJs, type Engine, TOUCH} from '@prism/editor';
import {composeDocument, type ScreenFiles} from './compose.js';
import {PreviewFrame, renderPng} from './frame.js';
import {runtimeWith} from './runtime.js';

export interface UiScreen {name: string; entry: string; visible: boolean; files: ScreenFiles}

/** 화면 표와 파일 글 (ui.get) */
export function readScreens(engine: Engine): UiScreen[] {
  const r = engine.tryCall('ui.get');
  if (!r.ok) return [];
  return ((r.result as {screens?: UiScreen[]}).screens ?? []).map((s) => ({...s, files: s.files ?? {}}));
}

/** FNV-1a: 바뀌었는지 보는 데만 */
export function hashText(s: string): number {
  let h = 0x811c9dc5;
  for (let i = 0; i < s.length; ++i) {
    h ^= s.charCodeAt(i);
    h = Math.imul(h, 0x01000193) >>> 0;
  }
  return h;
}

/** 바뀐 .ts를 .js로 넣는다. 넣은 수. 바꾸지 못한 것은 problems에 */
export function compileChanged(engine: Engine, screens: UiScreen[], problems: string[] = []): number {
  let n = 0;
  for (const s of screens)
    for (const [path, text] of Object.entries(s.files)) {
      if (!path.endsWith('.ts') || path.endsWith('.d.ts')) continue;
      const js = path.slice(0, -3) + '.js';
      let out: string;
      try {
        out = tsToJs(text, path);
      } catch (e) {
        problems.push(`${s.name}/${(e as Error).message}`);
        continue;
      }
      if (s.files[js] === out) continue;
      const r = engine.tryCall('ui.file.compiled', {name: s.name, path: js, text: out});
      if (r.ok) ++n;
      else problems.push(`${s.name}/${js}: ${r.error}`);
    }
  return n;
}

export class UiService {
  private lastHash = 0;
  private busy = false;
  private timer: ReturnType<typeof setInterval> | null = null;
  problems: string[] = [];

  constructor(private engine: Engine, private sync: () => Promise<unknown>,
    private notify: (level: 'info' | 'warn' | 'error', msg: string) => void) {}

  /** 기록이 바뀔 때 부른다 */
  onHistory(): void {
    const screens = readScreens(this.engine);
    const h = hashText(JSON.stringify(screens));
    if (h === this.lastHash) return;
    this.problems = [];
    compileChanged(this.engine, screens, this.problems);
    this.lastHash = hashText(JSON.stringify(readScreens(this.engine)));
    void this.sync();
  }

  start(): void {
    this.timer = setInterval(() => void this.servePreviews(), 700);
  }

  stop(): void {
    if (this.timer) clearInterval(this.timer);
  }

  /** 미리보기 그림 요청을 그린다 */
  async servePreviews(): Promise<void> {
    if (this.busy) return;
    const r = this.engine.tryCall('ui.preview.pending');
    const reqs = r.ok ? (r.result as {requests: {id: number; name: string; width: number; height: number}[]}).requests : [];
    if (!reqs.length) return;
    this.busy = true;
    try {
      for (const q of reqs) {
        const screen = readScreens(this.engine).find((s) => s.name === q.name);
        if (!screen) continue;
        // 배경: 작업대가 받아 둔 게임 화면이 있으면 그것(소프트웨어 렌더에서 새로 받으면 몇 초 걸린다), 없으면 새로 받고 늦으면 회색 위에
        const bg = lastGame ?? await grabGame(this.engine, Math.min(q.width, 640), Math.round(q.height * Math.min(1, 640 / q.width)), 4000);
        const png = await capture(this.engine, screen, q.width, q.height, bg);
        const put = this.engine.tryCall('ui.preview.put', {id: q.id, data: png});
        if (!put.ok) this.notify('warn', put.error);
      }
    } catch (e) {
      this.notify('warn', `미리보기 그림: ${(e as Error).message}`);
    } finally {
      this.busy = false;
    }
  }
}

/** 게임 화면(3D 뷰 카메라)을 정한 크기로 뜬다: view.screenshot은 다음 프레임에 화면 밖에서 그려 엔진 FS에 PNG로 쓴다 */
let gameShots = 0;
/** 마지막으로 받은 게임 화면(3D 뷰 카메라). 미리보기 그림 요청이 다시 받지 않고 쓴다 */
let lastGame: HTMLImageElement | null = null;

export async function grabGame(engine: Engine, width: number, height: number, timeoutMs = 15000): Promise<HTMLImageElement | null> {
  // 엔진이 쓰는 자리: 웹 엔진은 가상 FS의 /tmp, 네이티브 엔진은 이번 실행의 임시 폴더(fsRoot) 안
  const path = `${engine.kind === 'native' ? engine.fsRoot : '/tmp'}/prism-ui-backdrop-${++gameShots % 4}.png`;
  // 3D 뷰 명령은 뷰가 처음 그려진 뒤에 생긴다: 잠깐 기다렸다 다시 부른다
  for (let i = 0; ; ++i) {
    const r = engine.tryCall('view.screenshot', {width, height, path});
    if (r.ok) break;
    if (i >= 40 || !/알 수 없는 명령|unknown command/i.test(r.error)) return null;
    await new Promise((res) => setTimeout(res, 250));
  }
  for (const end = Date.now() + timeoutMs; Date.now() < end;) {
    await new Promise((r) => setTimeout(r, 100));
    const g = engine.tryCall('view.screenshot.get', {path});
    const v = g.ok ? (g.result as {ready?: boolean; data?: string}) : null;
    if (v?.ready && v.data) {
      const img = new Image();
      img.src = `data:image/png;base64,${v.data}`;
      try {
        await img.decode();
      } catch {
        return null;
      }
      lastGame = img;
      return img;
    }
  }
  return null;
}

/** 화면 하나를 숨긴 iframe에 띄워 PNG(base64)로 */
export async function capture(engine: Engine, screen: UiScreen, width: number, height: number, backdrop: HTMLImageElement | HTMLCanvasElement | null): Promise<string> {
  const frame = new PreviewFrame();
  Object.assign(frame.iframe.style, {position: 'fixed', left: '-20000px', top: '0', width: `${width}px`, height: `${height}px`, border: '0'});
  document.body.append(frame.iframe);
  try {
    const st = engine.tryCall('ui.state.get');
    if (st.ok) frame.setState((st.result as {values?: Record<string, unknown>}).values ?? {});
    await frame.load(composeDocument(screen.files, screen.entry, runtimeWith(TOUCH), !engine.scriptsBlocked).html);
    await new Promise((r) => setTimeout(r, 120));  // 상태 값을 받은 뒤 한 번 그리게
    return await renderPng(await frame.snapshot(), width, height, backdrop);
  } finally {
    frame.dispose();
  }
}
