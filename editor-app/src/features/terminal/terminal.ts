// 터미널 창. 화면은 xterm.js(MIT, https://github.com/xtermjs/xterm.js), 셸은 main이 띄운다(src/main/terminal.ts).
// 작업 공간을 바꾸면 창을 새로 만들므로, 셸과 그 화면은 창 밖(Shells)에 하나만 두고 창은 붙였다 뗀다.
import {FitAddon} from '@xterm/addon-fit';
import {Terminal} from '@xterm/xterm';
import '@xterm/xterm/css/xterm.css';
import {h, icon, token, type EditorApp, type PanelView, type TerminalApi} from '@prism/editor';
import {addCli, clis, removeCli} from './clis.js';
import './terminal.css';

const isMac = /Mac/.test(navigator.platform);

interface Tab {
  id: number;
  title: string;
  cwd: string;
  term: Terminal;
  fit: FitAddon;
  screen: HTMLElement;
  /** 글을 넣었거나 AI CLI를 띄웠다. 아니면 프로젝트가 바뀔 때 새 폴더에서 다시 연다 */
  used: boolean;
  /** 셸이 첫 글(프롬프트)을 내면 넣을 명령 */
  run?: string;
  ended?: boolean;
  /** 지난 글을 다시 그리는 중. 그 안의 물음에 화면이 하는 대답을 셸에 보내지 않는다 */
  replaying?: boolean;
}

export class Shells {
  readonly tabs: Tab[] = [];
  active: Tab | null = null;
  folder = '';
  /** 탭·폴더가 바뀔 때 지금 떠 있는 창이 다시 그린다 */
  changed: () => void = () => {};
  private body: HTMLElement | null = null;
  private ready: Promise<void>;
  private opening = false;

  constructor(private api: TerminalApi, private notify: EditorApp['notify']) {
    api.onData((id, text) => {
      const t = this.tabs.find((x) => x.id === id);
      if (!t) return;
      t.term.write(text, () => api.ack(id, text.length));
      if (t.run) {
        api.write(id, `${t.run}\r`);
        t.run = undefined;
      }
    });
    api.onExit((id, code) => {
      const t = this.tabs.find((x) => x.id === id);
      if (!t) return;
      if (code === 0) return this.remove(t);
      t.ended = true;
      t.term.write(`\r\n\x1b[90m[셸이 끝남, 코드 ${code}]\x1b[0m\r\n`);
    });
    api.onFolder((folder) => {
      this.folder = folder;
      const idle = this.tabs.length === 1 && !this.tabs[0].used ? this.tabs[0] : null;
      if (idle) {
        this.close(idle);
        if (this.visible()) void this.open();
      }
      this.changed();
    });
    this.ready = api.list().then(({folder, sessions}) => {
      this.folder = folder;
      for (const s of sessions) {
        const t = this.add(s.id, s.cwd, s.title);
        t.used = t.replaying = true;
        t.term.write(s.backlog, () => {t.replaying = false;});
      }
      this.show(this.active);
    });
  }

  attach(body: HTMLElement) {
    this.body = body;
    body.append(...this.tabs.map((t) => t.screen));
    this.show(this.active);
  }

  detach(body: HTMLElement) {
    if (this.body === body) this.body = null;
  }

  visible = () => !!this.body?.isConnected && this.body.clientWidth > 0 && this.body.clientHeight > 0;

  /** 창이 보이거나 크기가 바뀌었다. 셸이 없으면 하나 띄운다 */
  async resized(first: boolean) {
    await this.ready;
    if (!this.visible()) return;
    if (first && !this.tabs.length) await this.open();
    else this.fitActive();
  }

  async open(title = '셸', run?: string) {
    if (this.opening) return;  // 두 번 누름
    this.opening = true;
    try {
      await this.ready;
      const {id, cwd} = await this.api.open(80, 24, title);
      const t = this.add(id, cwd, title);
      t.run = run;
      t.used = !!run;
      this.show(t);
      t.term.focus();
    } catch (e) {
      this.notify('error', `터미널을 열지 못함: ${(e as Error).message}`);
    } finally {
      this.opening = false;
    }
  }

  show(tab: Tab | null) {
    this.active = tab;
    for (const t of this.tabs) t.screen.hidden = t !== tab;
    // 화면은 자리에 붙은 뒤에 만들어야 글자 크기를 잰다
    if (tab && this.visible() && !tab.term.element) tab.term.open(tab.screen);
    this.fitActive();
    this.changed();
  }

  close(t: Tab) {
    this.api.close(t.id);
    this.remove(t);
  }

  private remove(t: Tab) {
    const i = this.tabs.indexOf(t);
    if (i < 0) return;
    this.tabs.splice(i, 1);
    t.term.dispose();
    t.screen.remove();
    this.show(this.active === t ? this.tabs[Math.min(i, this.tabs.length - 1)] ?? null : this.active);
  }

  private fitActive() {
    const t = this.active;
    if (!t || !this.visible()) return;
    if (!t.term.element) t.term.open(t.screen);
    t.fit.fit();
  }

  private add(id: number, cwd: string, title: string): Tab {
    const term = new Terminal({
      fontFamily: token('--pr-font-code'), fontSize: 12, cursorBlink: true, scrollback: 5000, macOptionIsMeta: true,
      theme: {background: token('--pr-bg-0'), foreground: token('--pr-fg'), cursor: token('--pr-accent'), selectionBackground: token('--pr-accent-line')},
    });
    const fit = new FitAddon();
    term.loadAddon(fit);
    const t: Tab = {id, cwd, title, term, fit, screen: h('div', {class: 'pr-term-screen', hidden: true}), used: false};
    // 에디터 단축키(지우기, Ctrl+Z 등)가 셸에 치는 글을 가로채지 않게
    t.screen.addEventListener('keydown', (e) => e.stopPropagation());
    term.attachCustomKeyEventHandler((e) => this.key(t, e));
    term.onData((text) => {
      if (t.ended || t.replaying) return;
      // 화면이 스스로 하는 대답(커서 자리 등)은 사람이 친 것이 아니다
      if (!text.startsWith('\x1b')) t.used = true;
      this.api.write(id, text);
    });
    term.onResize(({cols, rows}) => this.api.resize(id, cols, rows));
    this.tabs.push(t);
    this.body?.append(t.screen);
    if (!this.active) this.active = t;
    return t;
  }

  /** false면 터미널이 받지 않고 브라우저가 처리한다 */
  private key(t: Tab, e: KeyboardEvent): boolean {
    // AI CLI에서 줄 바꿈
    if (e.key === 'Enter' && e.shiftKey && !e.ctrlKey && !e.altKey && !e.metaKey && !e.isComposing) {
      if (e.type === 'keydown' && !t.ended) this.api.write(t.id, '\x1b\r');
      e.preventDefault();
      return false;
    }
    if (isMac || !e.ctrlKey || e.altKey) return true;
    // 윈도우·리눅스: 고른 글이 있으면 Ctrl+C는 복사(없으면 멈추기), Ctrl+V는 붙여넣기
    if (e.code === 'KeyC' && t.term.hasSelection()) {
      if (e.type === 'keydown') setTimeout(() => t.term.clearSelection());
      return false;
    }
    return e.code !== 'KeyV';
  }
}

let shells: Shells | null = null;

export function shellsOf(app: EditorApp): Shells | null {
  if (!app.terminal) return null;
  return shells ??= new Shells(app.terminal, (level, message) => app.notify(level, message));
}

/** AI CLI 고르기: 누르면 새 탭에서 띄운다. 아래 칸으로 다른 명령을 더한다. 깔려 있지 않으면 셸이 그렇게 알린다 */
function cliMenu(at: HTMLElement, s: Shells): void {
  const menu = h('div', {class: 'pr-menu-list pr-context-menu pr-term-menu', role: 'menu'});
  const outside = (e: Event) => {
    if (e instanceof KeyboardEvent ? e.key === 'Escape' : !menu.contains(e.target as Node)) close();
  };
  const close = () => {
    document.removeEventListener('pointerdown', outside, true);
    document.removeEventListener('keydown', outside, true);
    menu.remove();
  };
  const start = (name: string, run: string) => {
    close();
    void s.open(name, run);
  };
  const name = h('input', {placeholder: '이름 (비워도 됨)'}), run = h('input', {placeholder: '명령 (예: goose session)'});
  name.setAttribute('aria-label', 'AI CLI 이름');
  run.setAttribute('aria-label', 'AI CLI 명령');
  const add = () => {
    const c = addCli(name.value, run.value);
    if (c) start(c.name, c.run);
    else run.focus();
  };
  const form = h('div', {class: 'pr-term-add'}, name, run, h('button', {textContent: '더하고 띄우기', onclick: add}));
  form.addEventListener('keydown', (e) => {
    if (e.key === 'Enter' && !e.isComposing) add();
    e.stopPropagation();
  });
  const draw = () => menu.replaceChildren(...clis().map((c) => {
    const row = h('div', {class: 'pr-term-menu-row'},
      h('button', {class: 'pr-menu-item', role: 'menuitem', onclick: () => start(c.name, c.run)}, h('span', {}, c.name), h('kbd', {}, c.run)));
    if (c.own) {
      const x = h('button', {class: 'pr-ibtn', title: '목록에서 지우기', onclick: () => {removeCli(c.name); draw();}}, icon('close', 12));
      x.setAttribute('aria-label', `${c.name} 목록에서 지우기`);
      row.append(x);
    }
    return row;
  }), form);
  draw();
  document.body.append(menu);
  const b = at.getBoundingClientRect(), m = menu.getBoundingClientRect();
  menu.style.left = `${Math.max(8, Math.min(b.left, innerWidth - m.width - 8))}px`;
  menu.style.top = `${b.bottom + 2}px`;
  document.addEventListener('pointerdown', outside, true);
  document.addEventListener('keydown', outside, true);
}

export function terminalPanel(app: EditorApp): PanelView {
  const s = shellsOf(app);
  if (!s) return {element: h('div', {class: 'pr-empty'}, '터미널은 설치해서 쓰는 에디터에만 있습니다.')};
  const tabs = h('div', {class: 'pr-term-tabs'});
  const body = h('div', {class: 'pr-term-body'});
  const folder = h('div', {class: 'pr-term-folder'});
  const plus = h('button', {class: 'pr-ibtn', title: '새 셸', onclick: () => void s.open()}, icon('plus'));
  plus.setAttribute('aria-label', '새 셸');
  const ai: HTMLButtonElement = h('button', {title: '새 탭에서 AI CLI 띄우기', onclick: () => cliMenu(ai, s)}, 'AI 띄우기', icon('chevron', 12));
  const connect = h('button', {textContent: 'AI 연결', title: 'AI 도구가 이 에디터를 다룰 수 있게 MCP 추가', onclick: () => app.showPanel('ai-connect')});
  const root = h('div', {class: 'pr-panel pr-term'},
    h('div', {class: 'pr-panel-toolbar'}, tabs, plus, ai, connect),
    body, folder);
  const draw = () => {
    tabs.replaceChildren(...s.tabs.map((t) => {
      const x = h('button', {class: 'pr-ibtn', title: '닫기 (돌던 프로그램도 끝남)', onclick: () => s.close(t)}, icon('close', 12));
      x.setAttribute('aria-label', `${t.title} 닫기`);
      const el = h('div', {class: 'pr-term-tab'}, h('button', {textContent: t.title, title: t.cwd, onclick: () => {s.show(t); t.term.focus();}}), x);
      el.dataset.on = String(t === s.active);
      return el;
    }));
    const now = s.active?.cwd ?? s.folder;
    folder.textContent = now === s.folder ? now : `${now} (새 탭은 ${s.folder})`;
    folder.title = folder.textContent;
  };
  s.changed = draw;
  s.attach(body);
  let first = true;
  const watch = new ResizeObserver(() => {
    if (!s.visible()) return;
    void s.resized(first);
    first = false;
  });
  watch.observe(body);
  return {
    element: root,
    dispose() {
      watch.disconnect();
      s.detach(body);
      if (s.changed === draw) s.changed = () => {};
    },
  };
}
