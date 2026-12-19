// 명령 찾기(Ctrl+K): 엔진의 palette.search로 명령을 찾고 Enter로 부른다. 입력이 필요한 명령은
// 그 명령의 입력 스키마로 만든 칸(editor/forms.ts, MCP 도구 입력과 같은 스키마)을 보여 준다.
import {buildForm} from '../../../editor/forms.js';
import type {ObjectSchema} from '../../../kernel/schema.js';
import type {Engine} from './engine.js';
import {h} from './panels/common.js';

export interface PaletteEntry {name: string; title: string; description: string; keys: string[]; readonly: boolean; needs_args: boolean}

export function openPalette(engine: Engine, notify: (level: 'info' | 'warn' | 'error', msg: string) => void): void {
  document.querySelector('.pr-palette')?.remove();
  const input = h('input', {className: 'pr-input pr-palette-input', placeholder: '명령 찾기…'});
  const list = h('div', {class: 'pr-palette-list', role: 'listbox'});
  const box = h('div', {class: 'pr-palette', role: 'dialog'}, input, list);
  const close = () => {box.remove(); document.removeEventListener('pointerdown', outside, true);};
  const outside = (e: Event) => {if (!box.contains(e.target as Node)) close();};
  let entries: PaletteEntry[] = [];
  let active = 0;

  const run = (entry: PaletteEntry, args: unknown = {}) => {
    const r = engine.tryCall(entry.name, args);
    if (!r.ok) {notify('error', `${entry.title}: ${r.error}`); return false;}
    notify('info', entry.readonly ? `${entry.title}: ${JSON.stringify(r.result).slice(0, 300)}` : `${entry.title} 했음`);
    return true;
  };
  const showForm = (entry: PaletteEntry) => {
    const info = engine.list().find((c) => c.name === entry.name);
    if (!info) return;
    const schema = Object.fromEntries(Object.entries(info.schema).filter(([k]) => !k.startsWith('x-'))) as unknown as ObjectSchema;
    const form = buildForm({...schema, properties: schema.properties ?? {}});
    const go = h('button', {textContent: '실행'});
    go.addEventListener('click', () => {if (run(entry, form.value())) close();});
    list.replaceChildren(h('div', {class: 'pr-palette-form'}, h('div', {class: 'pr-component-header'}, entry.title), form.el, go));
    (form.el.querySelector('input, select, textarea') as HTMLElement | null)?.focus();
  };
  const choose = (entry: PaletteEntry) => {
    if (entry.needs_args) showForm(entry);
    else if (run(entry)) close();
  };
  const render = () => {
    list.replaceChildren(...entries.map((e, i) => {
      const row = h('div', {class: 'pr-row pr-palette-row', role: 'option'},
        h('span', {class: 'pr-name'}, e.title), h('span', {class: 'pr-badge'}, e.name), h('kbd', {}, e.keys.join(' ')));
      row.setAttribute('aria-selected', String(i === active));
      row.title = e.description;
      row.addEventListener('click', () => choose(e));
      return row;
    }));
    if (!entries.length) list.append(h('div', {class: 'pr-empty'}, '맞는 명령이 없습니다'));
  };
  const search = () => {
    const r = engine.tryCall('palette.search', {query: input.value, limit: 30});
    entries = r.ok ? (r.result as {commands: PaletteEntry[]}).commands : [];
    active = 0;
    render();
  };
  input.addEventListener('input', search);
  input.addEventListener('keydown', (e) => {
    e.stopPropagation();
    if (e.key === 'Escape') close();
    else if (e.key === 'ArrowDown') {active = Math.min(entries.length - 1, active + 1); render();}
    else if (e.key === 'ArrowUp') {active = Math.max(0, active - 1); render();}
    else if (e.key === 'Enter' && entries[active]) choose(entries[active]);
    else return;
    e.preventDefault();
  });
  box.addEventListener('keydown', (e) => {if (e.key === 'Escape') close(); e.stopPropagation();});
  document.body.append(box);
  document.addEventListener('pointerdown', outside, true);
  input.focus();
  search();
}
