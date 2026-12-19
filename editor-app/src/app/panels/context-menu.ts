// 오른쪽 클릭 메뉴: 엔진의 context.commands(고른 노드 또는 빈 곳에서 쓸 수 있는 명령)를 띄운다.
// 3D 뷰의 오른쪽 클릭 메뉴(ImGui, EditorUi)와 같은 목록이다. 인자가 필요한 명령은 그 스키마로 만든 칸을 연다.
import {buildForm} from '../../../../editor/forms.js';
import type {ObjectSchema} from '../../../../kernel/schema.js';
import type {Engine} from '../engine.js';
import {h} from './common.js';

interface ContextCommand {name: string; title: string; keys?: string[]; needs_args?: boolean}

let current: HTMLElement | null = null;

export function closeContextMenu(): void {
  current?.remove();
  current = null;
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
  setTimeout(() => document.addEventListener('click', closeContextMenu, {once: true}), 0);
  return menu;
}
