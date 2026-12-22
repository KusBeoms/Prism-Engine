// 값 칸 묶음: 명령 스키마(MCP 도구 입력과 같은 것)로 막대·숫자·켜기·고르기 칸을 만들고, 바꾸면 그 명령을 부른다.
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
  extra?: Record<string, unknown>;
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
export function groupedRange(ctx: PanelContext, label: string, props: {min: number; max: number; step: number}, commit: (v: number) => void) {
  const el = h('input', {type: 'range', min: String(props.min), max: String(props.max), step: String(props.step)});
  el.setAttribute('aria-label', label);
  let dragging = false;
  const end = () => {
    if (!dragging) return;
    dragging = false;
    ctx.engine()?.tryCall('edit.group.end', {});
  };
  el.addEventListener('input', () => {
    if (!dragging) dragging = !!ctx.engine()?.tryCall('edit.group.begin', {label}).ok;
    commit(Number(el.value));
  });
  el.addEventListener('change', end);
  return {el, set(v: number) {if (!dragging) el.value = String(v);}, end};
}

export function controlRows<S>(ctx: PanelContext, rows: ControlRow<S>[]): ControlBox<S> {
  const el = h('div', {class: 'pr-controls'});
  const schemas = new Map((ctx.engine()?.list() ?? []).map((c) => [c.name, c.schema as {properties?: Record<string, FieldSchema>}]));
  const updates: ((s: S) => void)[] = [];
  const ends: (() => void)[] = [];
  for (const row of rows) {
    const s = schemas.get(row.command)?.properties?.[row.key];
    if (!s) {console.warn(`값 칸: ${row.command}에 ${row.key}가 없음`); continue;}
    const name = row.label ?? shortTitle(s.title ?? row.key);
    const send = (v: unknown) => {
      const r = ctx.engine()?.tryCall(row.command, {...row.extra, [row.key]: v});
      if (r && !r.ok) console.warn(`${row.command}: ${r.error}`);
    };
    const cell = h('div', {class: 'pr-cell'});
    let current: unknown;
    let set: (v: unknown) => void;
    const inputs: (HTMLInputElement | HTMLSelectElement)[] = [];
    const kind = fieldKind(s, undefined);
    if (kind === 'bool') {
      const box = h('input', {type: 'checkbox'});
      box.addEventListener('change', () => send(box.checked));
      inputs.push(box);
      set = (v) => {box.checked = v === true;};
    } else if (kind === 'enum') {
      const sel = h('select', {className: 'pr-input'});
      const names = enumLabels(s);
      s.enum!.forEach((o, i) => sel.append(h('option', {value: JSON.stringify(o), textContent: names[i]})));
      sel.addEventListener('change', () => send(JSON.parse(sel.value)));
      inputs.push(sel);
      set = (v) => {sel.value = JSON.stringify(v);};
    } else if (kind === 'number') {
      const integer = s.type === 'integer';
      const min = row.min ?? s.minimum, max = row.max ?? s.maximum;
      const num = h('input', {type: 'number', className: 'pr-input', step: 'any'});
      num.addEventListener('change', () => {if (num.value !== '' && Number.isFinite(Number(num.value))) send(clamp(Number(num.value), s));});
      num.addEventListener('keydown', (e) => {if (e.key === 'Enter') num.blur(); e.stopPropagation();});
      let range: ReturnType<typeof groupedRange> | null = null;
      if (min !== undefined && max !== undefined) {
        range = groupedRange(ctx, name, {min, max, step: sliderStep(min, max, integer)}, (v) => {num.value = shown(v); send(clamp(v, s));});
        ends.push(range.end);
        inputs.push(range.el);
        cell.classList.add('pr-slider');
      }
      inputs.push(num);
      set = (v) => {
        range?.set(Number(v));
        if (document.activeElement !== num) num.value = shown(v);
      };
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
    cell.append(...inputs);
    const label = h('span', {class: 'pr-label'}, name);
    const line = h('div', {class: 'pr-field-row'}, label, cell);
    line.dataset.command = row.command;
    line.dataset.key = row.key;
    el.append(line);
    updates.push((state) => {
      line.hidden = row.show ? !row.show(state) : false;
      const why = row.locked?.(state) ?? null;
      line.classList.toggle('locked', !!why);
      line.title = why ?? s.description ?? s.title ?? '';
      for (const i of inputs) i.disabled = !!why;
      current = row.read(state);
      set(current);
    });
  }
  return {el, update: (s) => updates.forEach((u) => u(s)), dispose: () => ends.forEach((e) => e())};
}

/** 접었다 펴는 묶음 */
export function section(title: string, open: boolean, ...children: (Node | string)[]): HTMLDetailsElement {
  const el = h('details', {class: 'pr-fold', open}, h('summary', {class: 'pr-component-header'}, title), ...children);
  el.dataset.section = title;
  return el;
}
