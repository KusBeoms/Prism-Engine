// 인스펙터: 고른 노드의 컴포넌트를 블록으로 보이고, 칸은 엔진이 준 컴포넌트 스키마로 만든다(inspector.get).
// 값 바꾸기는 scene.set, 이름은 scene.rename, 컴포넌트 붙이기·떼기는 component.add·remove. 숫자 라벨을 끌면
// 값이 바뀌고, 끄는 동안의 바꿈은 edit.group으로 묶어 되돌리기 한 번에 돌아간다.
import type {PanelDef} from '../dock.js';
import {h, panelFrame, subscribe, type PanelContext} from './common.js';

export interface FieldSchema {
  type?: string | string[];
  title?: string;
  description?: string;
  enum?: unknown[];
  minimum?: number;
  maximum?: number;
  items?: FieldSchema;
  minItems?: number;
  maxItems?: number;
  'x-unit'?: string;
  'x-widget'?: string;
  'x-hidden'?: boolean;
}
interface FieldInfo {key: string; title: string; schema?: FieldSchema; value?: unknown; mixed?: boolean; issues?: string[]}
interface ComponentInfo {name: string; title: string; fields: FieldInfo[]}
interface InspectorInfo {ids: number[]; count: number; name?: string | {mixed: true}; components: ComponentInfo[]; partial?: string[]}

/** 칸 종류: 스키마에서 고른다 */
export function fieldKind(s: FieldSchema | undefined, value: unknown): string {
  const t = Array.isArray(s?.type) ? s!.type[0] : s?.type;
  if (s?.['x-widget'] === 'color') return 'color';
  if (s?.['x-widget'] === 'code') return 'code';
  if (s?.enum) return 'enum';
  if (t === 'boolean' || (!t && typeof value === 'boolean')) return 'bool';
  if (t === 'number' || t === 'integer' || (!t && typeof value === 'number')) return 'number';
  if (t === 'string' || (!t && typeof value === 'string')) return 'text';
  if (t === 'array' && (s?.items?.type === 'number' || s?.items?.type === 'integer') && (s?.maxItems ?? 0) <= 4 && (s?.maxItems ?? 0) >= 2)
    return 'vector';
  if (!t && Array.isArray(value) && value.length >= 2 && value.length <= 4 && value.every((v) => typeof v === 'number')) return 'vector';
  return 'json';
}

/** 0..1 값 [r,g,b] ↔ #rrggbb (값 그대로, 색 공간 변환 없음: ImGui 판 칸과 같은 값) */
export function toHex(v: unknown): string {
  const a = Array.isArray(v) ? v : [0, 0, 0];
  return '#' + [0, 1, 2].map((i) => Math.round(Math.min(1, Math.max(0, Number(a[i]) || 0)) * 255).toString(16).padStart(2, '0')).join('');
}
export function fromHex(hex: string, prev: unknown): number[] {
  const out = [1, 3, 5].map((i) => Math.round((parseInt(hex.slice(i, i + 2), 16) / 255) * 1000) / 1000);
  return Array.isArray(prev) && prev.length === 4 ? [...out, Number(prev[3])] : out;
}

export function clamp(v: number, s?: FieldSchema): number {
  let x = v;
  if (s?.minimum !== undefined) x = Math.max(s.minimum, x);
  if (s?.maximum !== undefined) x = Math.min(s.maximum, x);
  if ((Array.isArray(s?.type) ? s!.type[0] : s?.type) === 'integer') x = Math.round(x);
  return x;
}

/** 칸에 보일 숫자: 소수 넷째 자리까지(0.4999999828 → 0.5). 고칠 때는 친 값을 그대로 쓴다 */
const shown = (v: unknown) => typeof v === 'number' ? String(Math.round(v * 1e4) / 1e4) : String(v ?? '');

export function inspectorPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'inspector', title: '인스펙터',
    create() {
      const {root, body} = panelFrame();
      let signature = '';
      let updaters = new Map<string, (f: FieldInfo) => void>();
      let ids: number[] = [];
      const call = (name: string, args: unknown) => {
        const r = ctx.engine()?.tryCall(name, args);
        if (r && !r.ok) console.warn(`${name}: ${r.error}`);
        return !!r?.ok;
      };
      const set = (component: string, key: string, value: unknown) => call('scene.set', {ids, component, key, value});

      // 숫자 칸 + 끌기 라벨
      const numberInput = (s: FieldSchema | undefined, get: () => number, commit: (v: number) => void, label?: HTMLElement) => {
        const input = h('input', {type: 'number', className: 'pr-input', step: 'any'});
        input.addEventListener('change', () => {const v = Number(input.value); if (Number.isFinite(v)) commit(clamp(v, s));});
        input.addEventListener('keydown', (e) => {if (e.key === 'Enter') input.blur(); e.stopPropagation();});
        if (label) {
          label.classList.add('pr-drag');
          label.addEventListener('pointerdown', (e) => {
            const start = get(), x0 = e.clientX;
            const step = (Array.isArray(s?.type) ? s!.type[0] : s?.type) === 'integer' ? 1 : Math.max(0.01, Math.abs(start) * 0.01);
            label.setPointerCapture(e.pointerId);
            let grouped = false;
            const move = (ev: PointerEvent) => {
              if (!grouped) grouped = call('edit.group.begin', {label: '값 끌어 바꾸기'});
              commit(clamp(start + Math.round((ev.clientX - x0)) * step * (ev.shiftKey ? 0.1 : 1), s));
            };
            const up = () => {
              label.removeEventListener('pointermove', move);
              label.removeEventListener('pointerup', up);
              if (grouped) call('edit.group.end', {});
            };
            label.addEventListener('pointermove', move);
            label.addEventListener('pointerup', up);
          });
        }
        return input;
      };

      const fieldRow = (comp: string, f: FieldInfo): HTMLElement => {
        const s = f.schema;
        const kind = fieldKind(s, f.value);
        const label = h('span', {class: 'pr-label', title: s?.description ?? f.key}, f.title);
        const cell = h('div', {class: 'pr-cell'});
        let current = f;
        const issues = h('div', {class: 'pr-issues warn'});
        let update: (fi: FieldInfo) => void;
        if (kind === 'bool') {
          const box = h('input', {type: 'checkbox'});
          box.addEventListener('change', () => set(comp, f.key, box.checked));
          cell.append(box);
          update = (fi) => {box.checked = fi.value === true; box.indeterminate = !!fi.mixed;};
        } else if (kind === 'number') {
          const input = numberInput(s, () => Number(current.value) || 0, (v) => set(comp, f.key, v), label);
          cell.append(input);
          update = (fi) => {if (document.activeElement !== input) {input.value = fi.mixed ? '' : shown(fi.value); input.placeholder = fi.mixed ? '—' : '';}};
        } else if (kind === 'enum') {
          const sel = h('select', {className: 'pr-input'});
          for (const o of s!.enum!) sel.append(h('option', {value: JSON.stringify(o), textContent: String(o)}));
          sel.addEventListener('change', () => set(comp, f.key, JSON.parse(sel.value)));
          cell.append(sel);
          update = (fi) => {sel.value = fi.mixed ? '' : JSON.stringify(fi.value);};
        } else if (kind === 'text' || kind === 'code') {
          const input = kind === 'code' ? h('textarea', {className: 'pr-input pr-code', rows: 4}) : h('input', {className: 'pr-input'});
          input.addEventListener('change', () => set(comp, f.key, input.value));
          input.addEventListener('keydown', (e: Event) => {if ((e as KeyboardEvent).key === 'Enter' && kind === 'text') input.blur(); e.stopPropagation();});
          cell.append(input);
          update = (fi) => {if (document.activeElement !== input) {input.value = fi.mixed ? '' : shown(fi.value); input.placeholder = fi.mixed ? '—' : '';}};
        } else if (kind === 'color') {
          const pick = h('input', {type: 'color', className: 'pr-color'});
          pick.addEventListener('input', () => set(comp, f.key, fromHex(pick.value, current.value)));
          cell.append(pick);
          update = (fi) => {pick.value = toHex(fi.value);};
        } else if (kind === 'vector') {
          const n = Array.isArray(f.value) ? f.value.length : (s?.maxItems ?? 3);
          const axes = ['X', 'Y', 'Z', 'W'];
          const inputs = Array.from({length: n}, (_, i) => {
            const axis = h('span', {class: 'pr-axis'}, axes[i]);
            const input = numberInput(s?.items, () => Number((current.value as number[])?.[i]) || 0, (v) => {
              const next = Array.isArray(current.value) ? [...(current.value as number[])] : new Array(n).fill(0);
              next[i] = v;
              set(comp, f.key, next);
            }, axis);
            cell.append(axis, input);
            return input;
          });
          cell.classList.add('pr-vector');
          update = (fi) => inputs.forEach((input, i) => {
            if (document.activeElement !== input) input.value = fi.mixed ? '' : shown((fi.value as number[])?.[i]);
          });
        } else {
          const input = h('input', {className: 'pr-input pr-code'});
          input.addEventListener('change', () => {
            try {set(comp, f.key, JSON.parse(input.value));} catch {input.classList.add('bad');}
          });
          input.addEventListener('keydown', (e) => {if (e.key === 'Enter') input.blur(); e.stopPropagation();});
          cell.append(input);
          update = (fi) => {if (document.activeElement !== input) {input.classList.remove('bad'); input.value = fi.mixed ? '' : JSON.stringify(fi.value);}};
        }
        const full = (fi: FieldInfo) => {
          current = fi;
          update(fi);
          issues.textContent = (fi.issues ?? []).join(' · ');
        };
        updaters.set(`${comp}/${f.key}`, full);
        full(f);
        const row = h('div', {class: 'pr-field-row'}, label, cell);
        row.dataset.key = f.key;
        return (f.issues?.length ? h('div', {}, row, issues) : row);
      };

      const build = (info: InspectorInfo) => {
        updaters = new Map();
        body.replaceChildren();
        const mixedName = typeof info.name === 'object';
        const name = h('input', {className: 'pr-input', value: mixedName ? '' : String(info.name ?? ''), placeholder: mixedName ? '—' : ''});
        name.addEventListener('change', () => {
          if (!name.value.trim()) return;
          const many = ids.length > 1 && call('edit.group.begin', {label: '이름 바꾸기'});
          for (const id of ids) call('scene.rename', {id, name: name.value.trim()});
          if (many) call('edit.group.end', {});
        });
        name.addEventListener('keydown', (e) => {if (e.key === 'Enter') name.blur(); e.stopPropagation();});
        updaters.set('/name', (f) => {if (document.activeElement !== name) name.value = typeof f.value === 'string' ? f.value : '';});
        body.append(h('div', {class: 'pr-inspector-head'},
          h('span', {class: 'pr-label'}, info.count > 1 ? `${info.count}개` : '이름'), name));
        for (const c of info.components) {
          const remove = h('button', {className: 'pr-icon-button', title: `${c.title} 떼기`, textContent: '×'});
          remove.addEventListener('click', () => call('component.remove', {ids, component: c.name}));
          const head = h('div', {class: 'pr-component-header'}, h('span', {}, c.title), remove);
          const block = h('section', {class: 'pr-component'}, head);
          block.dataset.component = c.name;
          for (const f of c.fields) if (!f.schema?.['x-hidden']) block.append(fieldRow(c.name, f));
          body.append(block);
        }
        if (info.partial?.length)
          body.append(h('div', {class: 'pr-empty'}, `일부 노드에만 있음: ${info.partial.join(', ')}`));
        // 컴포넌트 붙이기
        const add = h('select', {className: 'pr-input pr-add'});
        add.append(h('option', {value: '', textContent: '컴포넌트 붙이기…'}));
        const list = ctx.engine()?.tryCall('component.list', {});
        const types = list?.ok ? ((list.result as {components?: {name: string; title?: string}[]}).components ?? []) : [];
        const have = new Set(info.components.map((c) => c.name));
        for (const t of types) if (!have.has(t.name)) add.append(h('option', {value: t.name, textContent: t.title ?? t.name}));
        add.addEventListener('change', () => {if (add.value) call('component.add', {ids, component: add.value});});
        body.append(h('div', {class: 'pr-inspector-foot'}, add));
      };

      const render = () => {
        const engine = ctx.engine();
        if (!engine) return;
        const r = engine.tryCall('inspector.get', {});
        if (!r.ok) {body.replaceChildren(h('div', {class: 'pr-empty'}, r.error)); signature = ''; return;}
        const info = r.result as InspectorInfo;
        ids = info.ids ?? [];
        if (!info.count) {
          signature = '';
          body.replaceChildren(h('div', {class: 'pr-empty'}, '고른 노드가 없습니다'));
          return;
        }
        const sig = JSON.stringify([ids, info.components.map((c) => [c.name, c.fields.map((f) => f.key)]), info.partial]);
        if (sig !== signature) {signature = sig; build(info); return;}
        // 같은 모양이면 값만 바꾼다(입력 중인 칸의 포커스를 지킨다)
        updaters.get('/name')?.({key: 'name', title: '', value: info.name});
        for (const c of info.components) for (const f of c.fields) updaters.get(`${c.name}/${f.key}`)?.(f);
      };
      const off = subscribe(ctx, ['selection', 'nodes', 'engine'], render);
      render();
      return {element: root, dispose: off};
    },
  };
}
