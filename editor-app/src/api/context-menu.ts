// 오른쪽 클릭 메뉴: 엔진의 context.commands(고른 노드 또는 빈 곳에서 쓸 수 있는 명령)를 띄운다.
// 아웃라이너와 3D 뷰가 같이 쓰고, ImGui 화면(EditorUi)의 메뉴와 같은 목록이다. 인자가 필요한 명령은 그 스키마로 만든 칸을 연다.
import {buildForm} from '../../../editor/forms.js';
import type {ObjectSchema} from '../../../kernel/schema.js';
import type {Engine} from '../app/engine.js';
import {h} from './dom.js';

interface ContextCommand {name: string; title: string; keys?: string[]; needs_args?: boolean}

let current: HTMLElement | null = null;

function outside(e: Event): void {
  if (e instanceof KeyboardEvent ? e.key === 'Escape' : !current?.contains(e.target as Node)) closeContextMenu();
}

export function closeContextMenu(): void {
  document.removeEventListener('pointerdown', outside, true);
  document.removeEventListener('keydown', outside, true);
  current?.remove();
  current = null;
}

/** 3D 뷰 오른쪽 클릭: 끌어서 둘러본 것인지, 3D 커서·취소인지는 엔진이 안다. 엔진이 메뉴 차례라고 하면(view.state의 menu) 연다 */
export function viewContextMenu(canvas: HTMLCanvasElement, engine: () => Engine | null, signal?: AbortSignal): void {
  const count = () => {
    const r = engine()?.tryCall('view.state');
    return r?.ok ? (r.result as {menu?: number}).menu ?? 0 : null;
  };
  let before: number | null = null;
  canvas.addEventListener('contextmenu', (e) => e.preventDefault(), {signal});
  canvas.addEventListener('pointerdown', (e) => {if (e.button === 2) before = count();}, {signal});
  canvas.addEventListener('pointerup', (e) => {
    if (e.button !== 2 || before === null) return;
    const seen = before, until = performance.now() + 500;
    before = null;
    // 엔진은 자리·누름·뗌을 프레임마다 하나씩 받는다. 느린 컴퓨터에서도 열리게 시간과 프레임 수를 모두 채울 때까지 본다
    let frames = 0;
    const wait = () => {
      if (before !== null) return;  // 그사이 다시 눌렀다
      const now = count(), eng = engine();
      if (now !== null && now !== seen && eng) openContextMenu(eng, e.clientX, e.clientY);
      else if (++frames < 10 || performance.now() < until) requestAnimationFrame(wait);
    };
    requestAnimationFrame(wait);
  }, {signal});
}

/** x, y(화면 좌표)에 메뉴를 연다. 고른 것은 부르기 전에 맞춰 둔다 */
export function openContextMenu(engine: Engine, x: number, y: number, onDone?: (error?: string) => void): HTMLElement | null {
  closeContextMenu();
  const r = engine.tryCall('context.commands', {});
  if (!r.ok) return null;
  const cmds = ((r.result as {commands?: ContextCommand[]}).commands ?? []);
  const menu = h('div', {class: 'pr-menu-list pr-context-menu', role: 'menu'});
  Object.assign(menu.style, {display: 'block', position: 'fixed', left: `${x}px`, top: `${y}px`});
  for (const c of cmds) {
    const item = h('button', {class: 'pr-menu-item', role: 'menuitem'}, h('span', {}, c.title + (c.needs_args ? '…' : '')));
    if (c.keys?.length) item.append(h('kbd', {}, c.keys[0]));
    item.dataset.command = c.name;
    item.addEventListener('click', (e) => {
      e.stopPropagation();
      if (!c.needs_args) {
        const out = engine.tryCall(c.name, {});
        closeContextMenu();
        return onDone?.(out.ok ? undefined : out.error);
      }
      const info = engine.list().find((x) => x.name === c.name);
      if (!info) return;
      const schema = Object.fromEntries(Object.entries(info.schema).filter(([k]) => !k.startsWith('x-'))) as unknown as ObjectSchema;
      const form = buildForm({...schema, properties: schema.properties ?? {}});
      const go = h('button', {textContent: '실행'});
      go.addEventListener('click', () => {
        const out = engine.tryCall(c.name, form.value());
        closeContextMenu();
        onDone?.(out.ok ? undefined : out.error);
      });
      menu.replaceChildren(h('div', {class: 'pr-palette-form'}, h('div', {class: 'pr-component-header'}, c.title), form.el, go));
    });
    menu.append(item);
  }
  if (!cmds.length) menu.append(h('div', {class: 'pr-empty'}, '쓸 수 있는 명령이 없음'));
  menu.addEventListener('click', (e) => e.stopPropagation());
  document.body.append(menu);
  // 창 밖으로 나가지 않게: 길면 창 높이에 맞춰 스크롤하고, 오른쪽·아래 끝에 닿으면 안쪽으로 당긴다
  const vw = globalThis.innerWidth || 1280, vh = globalThis.innerHeight || 800;
  menu.style.maxHeight = `${Math.max(160, vh - 16)}px`;
  menu.style.overflowY = 'auto';
  const box = menu.getBoundingClientRect();
  menu.style.left = `${Math.max(8, Math.min(x, vw - box.width - 8))}px`;
  menu.style.top = `${Math.max(8, Math.min(y, vh - box.height - 8))}px`;
  current = menu;
  document.addEventListener('pointerdown', outside, true);
  document.addEventListener('keydown', outside, true);
  return menu;
}
