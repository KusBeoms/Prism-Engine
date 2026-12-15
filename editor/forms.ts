// 명령 스키마에서 입력 칸을 만든다. 에디터의 인스펙터와 플러그인 패널이 함께 쓴다.
// MCP 도구의 inputSchema도 같은 스키마라서, 사람이 보는 칸과 에이전트가 넣는 값이 항상 같다.

import type {JsonSchema, ObjectSchema} from '../kernel/schema.js';
import {withDefaults} from '../kernel/schema.js';

export interface FormHandle {
  el: HTMLElement;
  /** 지금 입력값(스키마 형식) */
  value(): Record<string, unknown>;
  /** 값을 바깥에서 바꾼다(되돌리기 뒤 칸을 맞출 때) */
  set(values: Record<string, unknown>): void;
}

const h = <K extends keyof HTMLElementTagNameMap>(tag: K, attrs: Record<string, string> = {}, text?: string) => {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
  if (text !== undefined) e.textContent = text;
  return e;
};

/** 스키마의 각 속성마다 라벨 + 입력 칸을 만든다. onInput은 칸이 바뀔 때마다 불린다. */
export function buildForm(schema: ObjectSchema, initial: Record<string, unknown> = {}, onInput?: (v: Record<string, unknown>) => void): FormHandle {
  const root = h('div', {class: 'prism-form'});
  const getters = new Map<string, () => unknown>();
  const setters = new Map<string, (v: unknown) => void>();
  const start = withDefaults(schema, initial);
  for (const [key, prop] of Object.entries(schema.properties)) {
    const row = h('label', {class: 'prism-row', title: prop.description ?? ''});
    row.append(h('span', {class: 'prism-label'}, prop.title ?? key));
    const field = makeField(prop, start[key], () => onInput?.(read()));
    row.append(field.el);
    getters.set(key, field.get);
    setters.set(key, field.set);
    root.append(row);
  }
  const read = () => {
    const out: Record<string, unknown> = {};
    for (const [k, g] of getters) { const v = g(); if (v !== undefined) out[k] = v; }
    return out;
  };
  return {el: root, value: read, set: vals => { for (const [k, v] of Object.entries(vals)) setters.get(k)?.(v); }};
}

function makeField(s: JsonSchema, init: unknown, changed: () => void): {el: HTMLElement; get: () => unknown; set: (v: unknown) => void} {
  if ((s.type === 'string' || s.type === 'number' || s.type === 'integer') && s.enum) {
    const sel = h('select');
    for (const opt of s.enum as (string | number)[]) sel.append(h('option', {value: String(opt)}, String(opt)));
    if (init !== undefined) sel.value = String(init);
    sel.addEventListener('change', changed);
    const num = s.type !== 'string';
    return {el: sel, get: () => (num ? Number(sel.value) : sel.value), set: v => { sel.value = String(v); }};
  }
  switch (s.type) {
    case 'boolean': {
      const input = h('input', {type: 'checkbox'});
      input.checked = init === true;
      input.addEventListener('change', changed);
      return {el: input, get: () => input.checked, set: v => { input.checked = v === true; }};
    }
    case 'number':
    case 'integer': {
      const ranged = s.minimum !== undefined && s.maximum !== undefined;
      const input = h('input', {type: ranged ? 'range' : 'number', step: s.type === 'integer' ? '1' : 'any'});
      if (s.minimum !== undefined) input.min = String(s.minimum);
      if (s.maximum !== undefined) input.max = String(s.maximum);
      if (ranged && s.type === 'number') input.step = String((s.maximum! - s.minimum!) / 200);
      if (typeof init === 'number') input.value = String(init);
      input.addEventListener('input', changed);
      return {el: input, get: () => (input.value === '' ? undefined : Number(input.value)), set: v => { input.value = String(v); }};
    }
    case 'string': {
      const input = h('input', {type: 'text'});
      if (typeof init === 'string') input.value = init;
      input.addEventListener('change', changed);
      return {el: input, get: () => (input.value === '' ? undefined : input.value), set: v => { input.value = String(v ?? ''); }};
    }
    default: {
      // 배열·객체는 JSON 글로 받는다.
      const ta = h('textarea', {rows: '3', spellcheck: 'false'});
      if (init !== undefined) ta.value = JSON.stringify(init);
      ta.addEventListener('change', changed);
      return {el: ta, get: () => { try { return ta.value.trim() ? JSON.parse(ta.value) : undefined; } catch { return undefined; } },
        set: v => { ta.value = v === undefined ? '' : JSON.stringify(v); }};
    }
  }
}

/** 작은 DOM 도우미. 패널 코드가 짧아지게 한다. */
export {h};
