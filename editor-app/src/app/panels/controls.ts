// 값 칸 묶음: 명령 스키마(MCP 도구 입력과 같은 것)나 컴포넌트 스키마로 막대·숫자·켜기·고르기 칸을 만들고, 바꾸면 그 명령을 부른다.
// 창 코드는 "어느 명령의 어느 칸을, 지금 값은 어디서" 만 적는다. 이름·범위·고를 것은 모두 엔진 스키마에서 온다.
// 막대를 끄는 동안의 바꿈은 edit.group으로 묶어 되돌리기 한 번에 돌아간다.
import {h, type PanelContext} from './common.js';
import {clamp, fieldKind, fromHex, toHex, type FieldSchema} from './inspector.js';

export interface ControlRow<S> {
  command: string;
  key: string;
  /** 지금 값 */
  read: (s: S) => unknown;
  /** 이름. 없으면 스키마 제목에서 괄호 설명을 뺀 것 */
  label?: string;
  /** 거짓이면 줄을 감춘다 */
  show?: (s: S) => boolean;
  /** 글을 돌려주면 잠그고 그 까닭을 보인다 */
  locked?: (s: S) => string | null;
  /** 막대 범위 (숫자 칸은 스키마 범위 전체를 받는다) */
  min?: number;
  max?: number;
  /** 같이 보낼 인자 */
  extra?: Record<string, unknown> | ((s: S) => Record<string, unknown>);
  /** 노드 컴포넌트의 칸: 스키마를 컴포넌트에서 읽고 scene.set 모양({component, key, value})으로 보낸다 */
  component?: string;
  /** 고른 노드마다 값이 다르면 참: 값 대신 —를 보인다 */
  mixed?: (s: S) => boolean;
  /** 기록에 남지 않는 명령: 막대를 기록 묶음으로 싸지 않는다 */
  ungrouped?: boolean;
  /** 막대를 놓을 때만 보낸다: 한 번 바꾸면 도시를 다시 짓는 것처럼 무거운 값 */
  settle?: boolean;
  /** 엔진 값이 아니라 단추가 쓸 인자를 고르는 칸(예: 폭발 크기): 명령을 부르지 않고 이것만 부른다 */
  local?: (v: unknown) => void;
}

export interface ControlBox<S> {
  el: HTMLElement;
  update(s: S): void;
  dispose(): void;
}

/** 칸 이름: "구름 덮임 (0 맑음, 1 흐림)" → "구름 덮임". 붙여 쓴 단위 "기온(°C)"는 남긴다 */
export const shortTitle = (title: string) => title.replace(/\s+\(.*\)$/, '');

/** 고를 것의 이름: 제목 괄호 안의 쉼표 목록이 개수가 같으면 그 이름, 아니면 값 그대로 */
export function enumLabels(s: FieldSchema): string[] {
  const values = (s.enum ?? []).map(String);
  const names = s.title?.match(/\s\((.*)\)$/)?.[1].split(',').map((x) => x.trim()) ?? [];
  return names.length === values.length ? names : values;
}

/** 막대 한 칸: 범위의 1/200쯤을 1·2·5 단위로. 정수 칸은 1 */
export function sliderStep(min: number, max: number, integer = false): number {
  if (integer) return 1;
  const raw = (max - min) / 200;
  const p = 10 ** Math.floor(Math.log10(raw));
  const m = raw / p;
  return Number(((m >= 5 ? 5 : m >= 2 ? 2 : 1) * p).toPrecision(1));
}

const shown = (v: unknown) => typeof v === 'number' ? String(Math.round(v * 1e3) / 1e3) : '';

/** 끄는 동안 여러 번 부르고 놓을 때 한 기록으로 묶는 막대 */
export function groupedRange(ctx: PanelContext, label: string, props: {min: number; max: number; step: number}, commit: (v: number) => void, grouped = true) {
  const el = h('input', {type: 'range', min: String(props.min), max: String(props.max), step: String(props.step)});
  el.setAttribute('aria-label', label);
  // 끄는 동안(dragging)에는 새로 읽은 값이 막대를 되돌리지 않는다. 묶음(open)은 기록에 남는 명령에만 연다
  let dragging = false, open = false;
  const end = () => {
    dragging = false;
    if (!open) return;
    open = false;
    ctx.engine()?.tryCall('edit.group.end', {});
  };
  el.addEventListener('input', () => {
    if (!dragging && grouped) open = !!ctx.engine()?.tryCall('edit.group.begin', {label}).ok;
    dragging = true;
    commit(Number(el.value));
  });
  el.addEventListener('change', end);
  return {el, set(v: number) {if (!dragging) el.value = String(v);}, end};
}

export function controlRows<S>(ctx: PanelContext, rows: ControlRow<S>[]): ControlBox<S> {
  const el = h('div', {class: 'pr-controls'});
  const schemas = new Map((ctx.engine()?.list() ?? []).map((c) => [c.name, c.schema as {properties?: Record<string, FieldSchema>}]));
  const components = new Map<string, {properties?: Record<string, FieldSchema>}>();
  if (rows.some((r) => r.component)) {
    const r = ctx.engine()?.tryCall('component.list', {});
    for (const c of r?.ok ? (r.result as {components: {name: string; schema: {properties?: Record<string, FieldSchema>}}[]}).components : []) components.set(c.name, c.schema);
  }
  let state: S | null = null;
  const updates: ((s: S) => void)[] = [];
  const ends: (() => void)[] = [];
  for (const row of rows) {
    const s = (row.component ? components.get(row.component) : schemas.get(row.command))?.properties?.[row.key];
    if (!s) {console.warn(`값 칸: ${row.component ?? row.command}에 ${row.key}가 없음`); continue;}
    const name = row.label ?? shortTitle(s.title ?? row.key);
    const send = (v: unknown) => {
      if (row.local) {row.local(v); return;}
      const extra = typeof row.extra === 'function' ? (state === null ? {} : row.extra(state)) : row.extra;
      const r = ctx.engine()?.tryCall(row.command, {...extra, ...(row.component ? {component: row.component, key: row.key, value: v} : {[row.key]: v})});
      if (r && !r.ok) console.warn(`${row.command}: ${r.error}`);
    };
    const cell = h('div', {class: 'pr-cell'});
    let current: unknown;
    // v가 undefined면 노드마다 값이 다른 것
    let set: (v: unknown) => void;
    const inputs: (HTMLInputElement | HTMLSelectElement)[] = [];
    const kind = fieldKind(s, undefined);
    if (kind === 'bool') {
      const box = h('input', {type: 'checkbox'});
      box.addEventListener('change', () => send(box.checked));
      inputs.push(box);
      set = (v) => {box.checked = v === true; box.indeterminate = v === undefined;};
    } else if (kind === 'enum') {
      const sel = h('select', {className: 'pr-input'});
      const names = enumLabels(s);
      s.enum!.forEach((o, i) => sel.append(h('option', {value: JSON.stringify(o), textContent: names[i]})));
      sel.addEventListener('change', () => send(JSON.parse(sel.value)));
      inputs.push(sel);
      set = (v) => {if (v === undefined) sel.selectedIndex = -1; else sel.value = JSON.stringify(v);};
    } else if (kind === 'number') {
      const integer = s.type === 'integer';
      const min = row.min ?? s.minimum, max = row.max ?? s.maximum;
      const num = h('input', {type: 'number', className: 'pr-input', step: 'any'});
      num.addEventListener('change', () => {if (num.value !== '' && Number.isFinite(Number(num.value))) send(clamp(Number(num.value), s));});
      num.addEventListener('keydown', (e) => {if (e.key === 'Enter') num.blur(); e.stopPropagation();});
      let range: ReturnType<typeof groupedRange> | null = null;
      if (min !== undefined && max !== undefined) {
        range = groupedRange(ctx, name, {min, max, step: sliderStep(min, max, integer)}, (v) => {num.value = shown(v); if (!row.settle) send(clamp(v, s));}, !row.local && !row.settle && !row.ungrouped);
        const bar = range.el;
        if (row.settle) bar.addEventListener('change', () => send(clamp(Number(bar.value), s)));
        ends.push(range.end);
        inputs.push(range.el);
        cell.classList.add('pr-slider');
      }
      inputs.push(num);
      set = (v) => {
        if (v !== undefined) range?.set(Number(v));
        num.placeholder = v === undefined ? '—' : '';
        if (document.activeElement !== num) num.value = shown(v);
      };
    } else if (kind === 'vector' && row.component) {
      const n = s.maxItems ?? 3;
      const nums = Array.from({length: n}, (_, i) => {
        const input = h('input', {type: 'number', className: 'pr-input', step: 'any'});
        input.setAttribute('aria-label', `${name} ${'XYZW'[i]}`);
        input.addEventListener('change', () => {
          if (input.value === '' || !Number.isFinite(Number(input.value))) return;
          const next = Array.isArray(current) ? [...current as number[]] : new Array<number>(n).fill(0);
          next[i] = clamp(Number(input.value), s.items);
          send(next);
        });
        input.addEventListener('keydown', (e) => {if (e.key === 'Enter') input.blur(); e.stopPropagation();});
        cell.append(h('span', {class: 'pr-axis'}, 'XYZW'[i]), input);
        return input;
      });
      cell.classList.add('pr-vector');
      inputs.push(...nums);
      set = (v) => nums.forEach((input, i) => {
        if (document.activeElement !== input) input.value = shown((v as number[] | undefined)?.[i]);
        input.placeholder = v === undefined ? '—' : '';
      });
    } else if (kind === 'color' || (s.type === 'array' && s.items?.type === 'number')) {
      const pick = h('input', {type: 'color', className: 'pr-color'});
      pick.addEventListener('change', () => send(fromHex(pick.value, current)));
      inputs.push(pick);
      set = (v) => {pick.value = toHex(v);};
    } else {
      const text = h('input', {className: 'pr-input'});
      text.addEventListener('change', () => send(text.value));
      text.addEventListener('keydown', (e) => {if (e.key === 'Enter') text.blur(); e.stopPropagation();});
      inputs.push(text);
      set = (v) => {if (document.activeElement !== text) text.value = String(v ?? '');};
    }
    for (const i of inputs) if (!i.getAttribute('aria-label')) i.setAttribute('aria-label', name);
    if (!cell.childElementCount) cell.append(...inputs);
    const label = h('span', {class: 'pr-label'}, name);
    const line = h('div', {class: 'pr-field-row'}, label, cell);
    line.dataset.command = row.command;
    line.dataset.key = row.key;
    if (row.component) line.dataset.component = row.component;
    el.append(line);
    updates.push((now) => {
      line.hidden = row.show ? !row.show(now) : false;
      const why = row.locked?.(now) ?? null;
      line.classList.toggle('locked', !!why);
      line.title = why ?? s.description ?? s.title ?? '';
      for (const i of inputs) i.disabled = !!why;
      current = row.mixed?.(now) ? undefined : row.read(now);
      set(current);
    });
  }
  return {el, update: (s) => {state = s; updates.forEach((u) => u(s));}, dispose: () => ends.forEach((e) => e())};
}

export interface CustomPanel {
  el: HTMLElement;
  refresh(): void;
  dispose(): void;
}

/** 엔진 명령 부르기: 안 되면 콘솔에 까닭을 남기고 null */
export function caller(ctx: PanelContext) {
  return <T>(name: string, args: unknown = {}): T | null => {
    const r = ctx.engine()?.tryCall(name, args);
    if (r && !r.ok) console.warn(`${name}: ${r.error}`);
    return r?.ok ? (r.result as T) : null;
  };
}

/** 접었다 펴는 묶음 */
export function section(title: string, open: boolean, ...children: (Node | string)[]): HTMLDetailsElement {
  const el = h('details', {class: 'pr-fold', open}, h('summary', {class: 'pr-component-header'}, title), ...children);
  el.dataset.section = title;
  return el;
}
