// 위 띠(메뉴 줄, 메인 툴바, 작업 공간 탭)와 아래 상태 줄. 버튼은 모두 명령이나 파일 일을 부른다.
import {h} from './panels/common.js';
import type {MenuAction} from './platform.js';

export interface MenuItem {
  label: string;
  action?: () => void;
  keys?: string;
  sep?: boolean;
  enabled?: () => boolean;
}

export function menuBar(menus: {title: string; items: MenuItem[]}[]): HTMLElement {
  const bar = h('nav', {class: 'pr-menubar', role: 'menubar'});
  const closeAll = () => bar.querySelectorAll('.pr-menu.open').forEach((m) => m.classList.remove('open'));
  for (const menu of menus) {
    const list = h('div', {class: 'pr-menu-list', role: 'menu'});
    const title = h('button', {class: 'pr-menu-title', textContent: menu.title});
    const wrap = h('div', {class: 'pr-menu'}, title, list);
    title.addEventListener('click', (e) => {
      e.stopPropagation();
      const open = wrap.classList.contains('open');
      closeAll();
      if (!open) {
        list.replaceChildren(...menu.items.map((it) => {
          if (it.sep) return h('div', {class: 'pr-menu-sep'});
          const b = h('button', {class: 'pr-menu-item', role: 'menuitem', disabled: it.enabled ? !it.enabled() : false},
            h('span', {}, it.label), h('kbd', {}, it.keys ?? ''));
          b.addEventListener('click', () => {closeAll(); it.action?.();});
          return b;
        }));
        wrap.classList.add('open');
      }
    });
    title.addEventListener('mouseenter', () => {
      if (bar.querySelector('.pr-menu.open') && !wrap.classList.contains('open')) title.click();
    });
    bar.append(wrap);
  }
  document.addEventListener('click', closeAll);
  return bar;
}

export interface Toolbar {
  el: HTMLElement;
  setPlay(state: {playing: boolean; paused: boolean}): void;
  setMcp(state: {status: string; readOnly: boolean}): void;
}

const MCP_TEXT: Record<string, string> = {off: 'MCP 꺼짐', connecting: 'MCP 기다림', closed: 'MCP 기다림', open: 'MCP 연결됨'};

export function toolbar(call: (name: string) => void, toggleReadOnly: () => void, onPalette: () => void): Toolbar {
  const play = h('button', {title: '플레이 (Ctrl+P)', textContent: '▶'});
  const pause = h('button', {title: '멈춤', textContent: '❚❚'});
  const step = h('button', {title: '한 프레임', textContent: '▶❚'});
  play.addEventListener('click', () => call(play.getAttribute('aria-pressed') === 'true' ? 'play.stop' : 'play.start'));
  pause.addEventListener('click', () => call('play.pause'));
  step.addEventListener('click', () => call('play.step'));
  const mcp = h('span', {class: 'pr-badge', title: 'AI(MCP) 연결 상태. mcp/server.mjs --token-file ~/.prism/mcp-token 이 켜져 있으면 붙는다', textContent: MCP_TEXT.off});
  const ro = h('button', {title: 'AI가 읽기만 하게(바꾸는 도구를 막음)', textContent: '읽기만'});
  ro.addEventListener('click', toggleReadOnly);
  const search = h('button', {title: '명령 찾기 (Ctrl+K)', textContent: '명령 찾기'});
  search.addEventListener('click', onPalette);
  const el = h('div', {class: 'pr-toolbar'},
    h('div', {class: 'pr-toolbar-left'}, mcp, ro),
    h('div', {class: 'pr-toolbar-center'}, play, pause, step),
    h('div', {class: 'pr-toolbar-right'}, search));
  return {
    el,
    setPlay({playing, paused}) {
      play.setAttribute('aria-pressed', String(playing));
      pause.setAttribute('aria-pressed', String(paused));
    },
    setMcp({status, readOnly}) {
      mcp.textContent = MCP_TEXT[status] ?? status;
      mcp.dataset.status = status;
      ro.setAttribute('aria-pressed', String(readOnly));
    },
  };
}

/** 작업 공간 탭(편집·도시·조명·애니메이션·성능). 탭마다 배치를 따로 남긴다. */
export function workspaceTabs(list: {id: string; title: string}[], current: () => string, onPick: (id: string) => void): HTMLElement {
  const bar = h('div', {class: 'pr-workspaces', role: 'tablist'});
  const mark = () => bar.querySelectorAll('button').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.ws === current())));
  for (const w of list) {
    const b = h('button', {textContent: w.title, role: 'tab'});
    b.dataset.ws = w.id;
    b.addEventListener('click', () => {onPick(w.id); mark();});
    bar.append(b);
  }
  return Object.assign(bar, {mark});
}

export interface StatusBar {
  el: HTMLElement;
  set(info: {scene: string; dirty: boolean; nodes?: number; log?: {level: string; message: string}}): void;
}

export function statusBar(): StatusBar {
  const log = h('span', {class: 'pr-status-log'});
  const scene = h('span', {});
  const el = h('footer', {class: 'pr-status'}, log, scene);
  return {
    el,
    set(info) {
      scene.textContent = `${info.dirty ? '저장 안 함 · ' : ''}${info.scene}`;
      if (info.log) {
        log.textContent = info.log.message;
        log.className = `pr-status-log ${info.log.level}`;
      }
    },
  };
}

/** 키 이벤트 → 엔진 키맵의 키 글(예: "Ctrl+Shift+D"). 맥의 Cmd는 Ctrl로 본다(엔진 규칙과 같음). */
export function keyString(e: KeyboardEvent): string {
  const parts: string[] = [];
  if (e.ctrlKey || e.metaKey) parts.push('Ctrl');
  if (e.shiftKey) parts.push('Shift');
  if (e.altKey) parts.push('Alt');
  const key = /^Key[A-Z]$/.test(e.code) ? e.code.slice(3) : /^Digit\d$/.test(e.code) ? e.code.slice(5) : e.key;
  parts.push(key.length === 1 ? key.toUpperCase() : key);
  return parts.join('+');
}

/** 단축키 → 메뉴 동작. 3D 뷰(캔버스)에 포커스가 있으면 엔진이 직접 받으므로 여기서는 건너뛴다. */
export function shortcutFor(e: KeyboardEvent): MenuAction | null {
  const mod = e.ctrlKey || e.metaKey;
  if (!mod || e.altKey) return null;
  const k = e.key.toLowerCase();
  if (k === 'z') return e.shiftKey ? 'edit.redo' : 'edit.undo';
  if (k === 'y' && !e.shiftKey) return 'edit.redo';
  if (k === 's') return e.shiftKey ? 'file.saveAs' : 'file.save';
  if (k === 'o' && !e.shiftKey) return 'file.open';
  if (k === 'n' && !e.shiftKey) return 'file.new';
  if (k === 'k' && !e.shiftKey) return 'ui.palette';
  return null;
}
