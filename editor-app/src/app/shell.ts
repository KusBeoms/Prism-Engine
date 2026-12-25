// 위 띠 한 줄(로고·메뉴·작업 공간 | 플레이 | AI·명령 찾기)과 아래 상태 줄. 버튼은 모두 명령이나 파일 일을 부른다.
import {icon} from '../api/icons.js';
import {h} from '../api/dom.js';
import type {Engine} from './engine.js';
import type {MenuAction, MenuSpec, Platform} from './platform.js';

export interface MenuItem {
  label: string;
  action?: () => void;
  keys?: string;
  sep?: boolean;
  enabled?: () => boolean;
}

export interface Menu {
  title: string;
  items: MenuItem[];
}

/**
 * macOS: 메뉴를 시스템 메뉴바에 둔다. 돌려주는 함수를 부르면 항목의 켜짐·꺼짐을 다시 맞춘다(바뀌었을 때만 보낸다).
 * 글 입력 칸에서 누른 단축키는 씬이 아니라 글에 쓴다(Cmd+A = 글 모두 고르기).
 */
export function nativeMenuBar(menus: Menu[], native: NonNullable<Platform['nativeMenu']>): () => void {
  native.onPick((id, byKey) => {
    const [m, i] = id.split('.').map(Number);
    const it = menus[m]?.items[i];
    if (!it) return;
    const el = document.activeElement;
    if (byKey && (el instanceof HTMLInputElement || el instanceof HTMLTextAreaElement)) {
      if (it.keys === 'Ctrl+A') el.select();
      return;
    }
    if (!it.enabled || it.enabled()) it.action?.();
  });
  let sent = '';
  const sync = () => {
    const spec: MenuSpec[] = menus.map((m) => ({title: m.title,
      items: m.items.map((it) => ({label: it.label, keys: it.keys, sep: it.sep, enabled: it.enabled ? it.enabled() : true}))}));
    const text = JSON.stringify(spec);
    if (text === sent) return;
    sent = text;
    native.set(spec);
  };
  sync();
  return sync;
}

export function menuBar(menus: Menu[]): HTMLElement {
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
  /** 위 띠 가운데(플레이 묶음) */
  center: HTMLElement;
  /** 위 띠 오른쪽(AI 연결, 읽기만, 명령 찾기) */
  right: HTMLElement;
  setPlay(state: {playing: boolean; paused: boolean}): void;
  setMcp(state: {status: string; readOnly: boolean}): void;
}

const MCP_TEXT: Record<string, string> = {off: 'AI 꺼짐', connecting: 'AI 기다림', closed: 'AI 기다림', open: 'AI 연결됨'};

function iconButton(name: string, title: string, cls = 'pr-ibtn'): HTMLButtonElement {
  const b = h('button', {class: cls, title});
  b.setAttribute('aria-label', title);
  b.append(icon(name));
  return b;
}

export function toolbar(call: (name: string, args?: Record<string, unknown>) => void, toggleReadOnly: () => void, onPalette: () => void): Toolbar {
  const play = iconButton('play', '플레이 (Ctrl+P)');
  const pause = iconButton('pause', '멈춤');
  const step = iconButton('step', '한 프레임');
  const playMode = h('select', {class: 'pr-select', title: '플레이 방식. 게임은 노드에 붙은 스크립트를 돌린다(없으면 걷기)'},
    h('option', {value: 'game', textContent: '게임'}), h('option', {value: 'walk', textContent: '걷기'}), h('option', {value: 'fly', textContent: '날기'}), h('option', {value: 'none', textContent: '몸체만'}));
  play.addEventListener('click', () => play.getAttribute('aria-pressed') === 'true' ? call('play.stop') : call('play.start', {mode: playMode.value}));
  pause.addEventListener('click', () => call('play.pause'));
  step.addEventListener('click', () => call('play.step'));
  const center = h('div', {class: 'pr-titlebar-center'}, h('div', {class: 'pr-seg pr-play'}, play, pause, step), playMode);
  const dot = h('span', {class: 'pr-dot'});
  const mcpText = h('span', {}, MCP_TEXT.off);
  const mcp = h('span', {class: 'pr-pill', title: 'AI(MCP) 연결 상태. mcp/server.mjs --token-file ~/.prism/mcp-token 이 켜져 있으면 붙는다'}, dot, mcpText);
  const ro = iconButton('lock', 'AI가 읽기만 하게 (바꾸는 도구를 막음)');
  ro.addEventListener('click', toggleReadOnly);
  const search = h('button', {class: 'pr-searchbtn', title: '명령 찾기 (Ctrl+K)'}, icon('search'), h('span', {}, '명령 찾기'), h('kbd', {}, 'Ctrl K'));
  search.addEventListener('click', onPalette);
  const right = h('div', {class: 'pr-titlebar-right'}, mcp, ro, search);
  return {
    center, right,
    setPlay({playing, paused}) {
      play.setAttribute('aria-pressed', String(playing));
      play.replaceChildren(icon(playing ? 'stop' : 'play'));
      play.title = playing ? '플레이 끝 (Esc)' : '플레이 (Ctrl+P)';
      pause.setAttribute('aria-pressed', String(paused));
      pause.disabled = !playing;
      playMode.disabled = playing;
      step.disabled = !playing || !paused;
    },
    setMcp({status, readOnly}) {
      mcpText.textContent = MCP_TEXT[status] ?? status;
      mcp.dataset.status = status;
      ro.setAttribute('aria-pressed', String(readOnly));
      ro.title = readOnly ? 'AI 읽기만 켜짐 (누르면 끔)' : 'AI가 읽기만 하게 (바꾸는 도구를 막음)';
    },
  };
}

/** 작업 공간 탭(편집·도시·조명·애니메이션·성능). 탭마다 배치를 따로 남긴다. 강조는 배치가 바뀐 뒤 mark()로 맞춘다 */
export function workspaceTabs(list: {id: string; title: string}[], current: () => string, onPick: (id: string) => void): HTMLElement & {mark(): void} {
  const bar = h('div', {class: 'pr-seg pr-workspaces', role: 'tablist'});
  const mark = () => bar.querySelectorAll('button').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.ws === current())));
  for (const w of list) {
    const b = h('button', {textContent: w.title, role: 'tab'});
    b.dataset.ws = w.id;
    b.addEventListener('click', () => onPick(w.id));
    bar.append(b);
  }
  return Object.assign(bar, {mark});
}

/** 위 띠 한 줄: 왼쪽 로고·메뉴·작업 공간, 가운데 플레이, 오른쪽 AI·찾기. menu가 null이면 메뉴는 시스템 메뉴바에 있다 */
export function titleBar(menu: HTMLElement | null, workspaces: HTMLElement, bar: Toolbar): HTMLElement {
  const brand = h('div', {class: 'pr-brand', title: 'Prism Engine'}, h('span', {class: 'pr-brand-mark'}), h('span', {}, 'Prism'));
  return h('header', {class: 'pr-titlebar'},
    h('div', {class: 'pr-titlebar-left'}, brand, ...(menu ? [menu, h('span', {class: 'pr-vsep'})] : []), workspaces),
    bar.center,
    bar.right);
}

export interface StatusBar {
  el: HTMLElement;
  set(info: {scene: string; dirty: boolean; nodes?: number; log?: {level: string; message: string}}): void;
  /** 지금 엔진·GPU 방식·광선 */
  setEngine(info: {text: string; title: string}): void;
}

export function statusBar(): StatusBar {
  const log = h('span', {class: 'pr-status-log'});
  const scene = h('span', {});
  const cam = h('span', {class: 'pr-status-cam', title: '3D 뷰 카메라가 보는 자리'});
  window.addEventListener('prism:camera', (e) => {
    const s = (e as CustomEvent<{cell?: string; world?: number[]; ortho?: boolean}>).detail;
    if (!s?.world) return;
    cam.textContent = `${s.ortho ? '평면도 · ' : ''}셀 ${s.cell ?? '?'} · ${s.world.map((v) => v.toFixed(1)).join(', ')}`;
  });
  const engine = h('span', {class: 'pr-status-engine'});
  const el = h('footer', {class: 'pr-status'}, log, cam, engine, scene);
  return {
    el,
    setEngine(info) {
      if (engine.textContent !== info.text) engine.textContent = info.text;
      if (engine.title !== info.title) engine.title = info.title;
    },
    set(info) {
      scene.textContent = `${info.dirty ? '저장 안 함 · ' : ''}${info.scene}`;
      if (info.log) {
        log.textContent = info.log.message;
        log.className = `pr-status-log ${info.log.level}`;
      }
    },
  };
}

const BACKENDS: Record<string, string> = {metal: 'Metal', vulkan: 'Vulkan', webgpu: 'WebGPU'};

/** 상태 줄에 보일 지금 엔진: 엔진 종류, GPU 방식, 광선을 하드웨어로 좇는지 소프트웨어로 좇는지 */
export function engineLabel(engine: Engine): {text: string; title: string} {
  const s = engine.tryCall('viewer.stats'), i = engine.tryCall('render.info');
  const stats = (s.ok ? s.result : {}) as {backend?: string; adapter?: string; hardware_rays?: boolean};
  const rt = ((i.ok ? i.result : {}) as {rt?: {active?: boolean; path_trace?: boolean; hardware?: boolean}}).rt ?? {};
  // 광선을 쓰는 그리기면 지금 실제로 쓰는 것, 아니면 장치가 할 수 있는 것
  const hardware = rt.active || rt.path_trace ? !!rt.hardware : !!stats.hardware_rays;
  const kind = engine.kind === 'native' ? '네이티브' : '웹';
  const text = `${kind} · ${BACKENDS[stats.backend ?? ''] ?? stats.backend ?? '?'} · ${hardware ? '하드웨어' : '소프트웨어'} 광선`;
  return {text, title: [`엔진: ${kind === '웹' ? '웹 (WASM)' : kind}`, stats.adapter && `그래픽 장치: ${stats.adapter}`,
    `레이트레이싱·경로 추적: ${hardware ? '하드웨어 가속' : '소프트웨어로 계산'}`, '창 메뉴에서 엔진을 바꿀 수 있음'].filter(Boolean).join('\n')};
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
