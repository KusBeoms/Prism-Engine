// 인스펙터: 고른 노드의 컴포넌트를 블록으로 보이고, 칸은 엔진이 준 컴포넌트 스키마로 만든다(inspector.get).
// 값 바꾸기는 scene.set, 이름은 scene.rename, 컴포넌트 붙이기·떼기는 component.add·remove. 숫자 라벨을 끌면
// 값이 바뀌고, 끄는 동안의 바꿈은 edit.group으로 묶어 되돌리기 한 번에 돌아간다.
import {clamp, fieldKind, fromHex, h, panelFrame, subscribe, toHex, type FieldSchema, type PanelContext, type PanelView} from '@prism/editor';

interface FieldInfo {key: string; title: string; schema?: FieldSchema; value?: unknown; mixed?: boolean; issues?: string[]}
interface ComponentInfo {name: string; title: string; fields: FieldInfo[]}
interface InspectorInfo {ids: number[]; count: number; name?: string | {mixed: true}; components: ComponentInfo[]; partial?: string[]}

/** 칸에 보일 숫자: 소수 넷째 자리까지(0.4999999828 → 0.5). 고칠 때는 친 값을 그대로 쓴다 */
const shown = (v: unknown) => typeof v === 'number' ? String(Math.round(v * 1e4) / 1e4) : String(v ?? '');

export function inspectorPanel(ctx: PanelContext): PanelView {
  const {root, body} = panelFrame();
  let signature = '';
  let updaters = new Map<string, (f: FieldInfo) => void>();
  let ids: number[] = [];
  const call = (name: string, args: unknown) => {
    const r = ctx.engine()?.tryCall(name, args);
    if (r && !r.ok) console.warn(`${name}: ${r.error}`);
    return !!r?.ok;
  };
  const setField = (component: string, key: string, value: unknown) => call('scene.set', {ids, component, key, value});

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

  const fieldRow = (comp: string, f: FieldInfo, put?: (v: unknown) => void): HTMLElement => {
    const set = (component: string, key: string, value: unknown) => put ? put(value) : setField(component, key, value);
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
    } else if (kind === 'script') {
      const sel = h('select', {className: 'pr-input'});
      const open = h('button', {class: 'pr-btn', textContent: '열기', title: '스크립트 창에서 연다'});
      sel.addEventListener('change', () => set(comp, f.key, sel.value));
      open.addEventListener('click', () => window.dispatchEvent(new CustomEvent('prism:open-script', {detail: {path: sel.value}})));
      cell.append(sel, open);
      update = (fi) => {
        const now = fi.mixed ? '' : String(fi.value ?? '');
        const names = scripts().filter((x) => x.script).map((x) => x.path);
        if (now && !names.includes(now)) names.push(now);
        sel.replaceChildren(h('option', {value: '', textContent: fi.mixed ? '—' : '없음'}), ...names.map((n) => h('option', {value: n, textContent: n})));
        sel.value = now;
        open.disabled = !now;
      };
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

  const scripts = () => {
    const r = ctx.engine()?.tryCall('script.list');
    return r?.ok ? (r.result as {files: {path: string; script: boolean; values: Record<string, unknown>}[]}).files : [];
  };
  /** 스크립트의 공개 값: 파일의 export const values가 칸이 되고, 노드에는 바꾼 값만 남는다 */
  const valueRows = (comp: string, f: FieldInfo, file: string): HTMLElement[] => {
    if (f.mixed) return [h('div', {class: 'pr-empty'}, '공개 값이 노드마다 다릅니다. 하나만 고르세요')];
    let own = (f.value ?? {}) as Record<string, unknown>;
    updaters.set(`${comp}/${f.key}`, (fi) => {
      own = (fi.value ?? {}) as Record<string, unknown>;
      for (const k of Object.keys(defaults)) updaters.get(`${comp}/${f.key}.${k}`)?.({key: k, title: k, value: own[k] ?? defaults[k]});
    });
    const defaults = scripts().find((x) => x.path === file)?.values ?? {};
    return Object.entries(defaults).map(([k, d]) => fieldRow(comp, {key: `${f.key}.${k}`, title: k, value: own[k] ?? d,
      schema: {description: `기본값 ${JSON.stringify(d)}`}}, (v) => {
      const next = {...own};
      if (JSON.stringify(v) === JSON.stringify(d)) delete next[k];
      else next[k] = v;
      own = next;
      setField(comp, f.key, next);
    }));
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
      for (const f of c.fields) {
        if (f.schema?.['x-hidden']) continue;
        if (f.schema?.['x-widget'] === 'script-values') block.append(...valueRows(c.name, f, fileOf(c)));
        else block.append(fieldRow(c.name, f));
      }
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

  const fileOf = (c: ComponentInfo) => String(c.fields.find((x) => x.schema?.['x-widget'] === 'script')?.value ?? '');
  /** 스크립트 칸은 파일과 그 공개 값이 바뀌면 다시 만든다 */
  const shape = (c: ComponentInfo) => {
    const v = c.fields.find((x) => x.schema?.['x-widget'] === 'script-values');
    return v ? [fileOf(c), v.mixed, scripts().find((x) => x.path === fileOf(c))?.values] : 0;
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
      const sel = engine.tryCall('selection.get');
      if (sel.ok && (sel.result as {city?: boolean}).city) {
        const c = engine.tryCall('city.info');
        const n = (c.ok ? c.result : {}) as Record<string, number>;
        const remove = h('button', {}, '도시 지우기');
        remove.addEventListener('click', () => call('city.remove', {}));
        body.replaceChildren(h('div', {class: 'pr-fx-target'}, `도시 · 도로 ${n.roads ?? 0} · 건물 ${n.buildings ?? 0} · 소품 ${n.props ?? 0}`),
          h('div', {class: 'pr-fx-actions'}, remove));
        return;
      }
      body.replaceChildren(h('div', {class: 'pr-empty'}, '고른 노드가 없습니다'));
      return;
    }
    const sig = JSON.stringify([ids, info.components.map((c) => [c.name, c.fields.map((f) => f.key), shape(c)]), info.partial]);
    if (sig !== signature) {signature = sig; build(info); return;}
    // 같은 모양이면 값만 바꾼다(입력 중인 칸의 포커스를 지킨다)
    updaters.get('/name')?.({key: 'name', title: '', value: info.name});
    for (const c of info.components) for (const f of c.fields) updaters.get(`${c.name}/${f.key}`)?.(f);
  };
  const off = subscribe(ctx, ['selection', 'nodes', 'engine', 'history'], render);
  render();
  return {element: root, dispose: off};
}
