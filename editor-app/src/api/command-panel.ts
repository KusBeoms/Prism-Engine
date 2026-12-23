// 명령 창: 엔진 명령 묶음(이름 앞부분)만 적으면 저절로 만들어지는 창.
// - 위: 상태 명령(읽기만)을 변경 토픽이 올 때마다 다시 불러 값을 보인다
// - 아래: 그 묶음의 명령. 누르면 그 명령 스키마로 만든 칸(MCP 도구 입력과 같은 스키마)과 실행 단추가 열린다
// 그래서 사람이 창에서 하는 일과 AI가 MCP로 하는 일이 같은 명령, 같은 되돌리기 기록이다.
import {buildForm} from '../../../editor/forms.js';
import type {ObjectSchema} from '../../../kernel/schema.js';
import type {EditorTopics} from '../app/topics.js';
import {section, type CustomPanel} from './controls.js';
import {h, panelFrame, subscribe, type PanelContext} from './dom.js';
import type {PanelSpec, PanelView} from './feature.js';
import {icon} from './icons.js';

export interface CommandPanelDef extends Omit<PanelSpec, 'create'> {
  /** 이 창에 넣을 명령 이름 앞부분(예: "light.") */
  prefixes: string[];
  /** 자동으로 불러 보일 읽기 명령(입력 없이 부를 수 있는 것) */
  status: string[];
  /** 상태를 다시 읽을 토픽 */
  refresh?: (keyof EditorTopics)[];
  /** 상태와 명령 사이에 넣을 이 창만의 칸(예: MCP 승인 목록). 상태를 다시 읽을 때 함께 다시 그린다 */
  extra?: (ctx: PanelContext, refresh: () => void) => HTMLElement | null;
  /** 사람이 바로 쓰는 칸(막대·단추). 있으면 이것이 앞에 오고, 상태 값과 명령 목록은 아래에 접어 둔다 */
  panel?: (ctx: PanelContext) => CustomPanel;
}

/** 상태 값 하나를 짧게: 숫자·글은 그대로, 배열은 길이, 객체는 칸 수 */
export function summarize(v: unknown): string {
  if (v === null || v === undefined) return '—';
  if (typeof v === 'number') return Number.isInteger(v) ? String(v) : v.toFixed(3);
  if (typeof v === 'string' || typeof v === 'boolean') return String(v);
  if (Array.isArray(v)) return v.length <= 4 && v.every((x) => typeof x === 'number') ? `[${v.map((x) => summarize(x)).join(', ')}]` : `${v.length}개`;
  return `{${Object.keys(v as object).length}칸}`;
}

type Schemaish = {title?: string; description?: string; properties?: Record<string, Schemaish>; items?: Schemaish};

/** 키 이름을 읽기 좋게: 스키마 제목이 있으면 그것, 없으면 밑줄을 띄어쓰기로 */
export function labelFor(key: string, schema?: Schemaish): string {
  return schema?.properties?.[key]?.title ?? key.replace(/_/g, ' ');
}

/** 결과 값을 이름·값 표로. 객체와 객체 배열은 접힌 줄로 두고 누르면 펼친다 */
export function kvTable(value: unknown, schema?: Schemaish): HTMLElement {
  const dl = h('dl', {class: 'pr-kv'});
  const entries: [string, unknown][] = Array.isArray(value)
    ? value.map((v, i) => [String(i + 1), v])
    : value && typeof value === 'object' ? Object.entries(value as Record<string, unknown>) : [['값', value]];
  if (!entries.length) dl.append(h('dd', {class: 'pr-kv-more off'}, '비어 있음'));
  for (const [k, v] of entries) {
    const sub = Array.isArray(value) ? schema?.items : schema?.properties?.[k];
    const label = Array.isArray(value) ? k : labelFor(k, schema);
    const nested = v !== null && typeof v === 'object' && !(Array.isArray(v) && v.length <= 4 && v.every((x) => typeof x === 'number'));
    if (!nested) {
      const dd = h('dd', {}, typeof v === 'boolean' ? (v ? '켜짐' : '꺼짐') : summarize(v));
      if (typeof v === 'boolean') dd.className = v ? 'on' : 'off';
      dl.append(h('dt', {title: sub?.description ?? k}, label), dd);
      continue;
    }
    const n = Array.isArray(v) ? v.length : Object.keys(v as object).length;
    const btn = h('button', {class: 'pr-disclosure'}, icon('chevron', 12), h('span', {}, label));
    btn.setAttribute('aria-expanded', 'false');
    const count = h('dd', {class: 'off'}, Array.isArray(v) ? `${n}개` : `값 ${n}개`);
    const dt = h('dt', {title: sub?.description ?? k}, btn);
    let open: HTMLElement | null = null;
    btn.addEventListener('click', () => {
      if (open) {open.remove(); open = null; btn.setAttribute('aria-expanded', 'false'); return;}
      open = kvTable(v, sub);
      count.after(open);
      btn.setAttribute('aria-expanded', 'true');
    });
    dl.append(dt, count);
  }
  return dl;
}

/** 명령 창 선언 → 창 */
export function commandPanel(def: CommandPanelDef): PanelSpec {
  const {id, title, order, menu, places, prefixes} = def;
  return {id, title, order, menu, places, prefixes, create: (app) => commandView(def, app)};
}

function commandView(def: CommandPanelDef, ctx: PanelContext): PanelView {
  const {root, body} = panelFrame();
  const statusBox = h('div', {class: 'pr-feature-status'});
  const actions = h('div', {class: 'pr-feature-actions'});
  const values = def.panel ? section('자세한 값', false, statusBox) : null;
  const custom = h('div');
  let panel: CustomPanel | null = null;
  if (values) {
    body.append(custom, values, section('모든 명령', false, actions));
    values.addEventListener('toggle', () => renderStatus());
  } else body.append(statusBox, actions);
  const renderStatus = () => {
    const engine = ctx.engine();
    if (!engine) return;
    panel?.refresh();
    if (values && !values.open) return;
    const meta = new Map(engine.list().map((c) => [c.name, c]));
    statusBox.replaceChildren(...def.status.map((name) => {
      const schema = meta.get(name)?.schema as (Schemaish & {'x-result'?: Schemaish}) | undefined;
      const title = schema?.title ?? name;
      const block = h('section', {class: 'pr-feature-block'}, h('div', {class: 'pr-section-title', title: name}, title));
      block.dataset.command = name;
      const r = engine.tryCall(name, {});
      if (!r.ok) block.append(h('div', {class: 'pr-empty'}, r.error));
      else block.append(kvTable(r.result, schema?.['x-result']));
      return block;
    }));
    const extra = def.extra?.(ctx, renderStatus);
    if (extra) statusBox.append(extra);
  };
  const renderActions = () => {
    const engine = ctx.engine();
    if (!engine) return;
    if (def.panel) {
      panel?.dispose();
      panel = def.panel(ctx);
      custom.replaceChildren(panel.el);
    }
    const cmds = engine.list().filter((c) => def.prefixes.some((p) => c.name.startsWith(p)))
      .sort((a, b) => a.name.localeCompare(b.name));
    actions.replaceChildren(h('div', {class: 'pr-section-title'}, '할 수 있는 일'), ...cmds.map((c) => {
      const title = String((c.schema as {title?: string}).title ?? c.name);
      const head = h('button', {class: 'pr-feature-cmd', title: `${c.description}\n(${c.name})`}, icon('chevron', 12), h('span', {}, title));
      const wrap = h('div', {class: 'pr-feature-item'}, head);
      wrap.dataset.command = c.name;
      head.addEventListener('click', () => {
        const open = wrap.querySelector('.pr-feature-form');
        if (open) {open.remove(); wrap.classList.remove('open'); return;}
        wrap.classList.add('open');
        const schema = Object.fromEntries(Object.entries(c.schema).filter(([k]) => !k.startsWith('x-'))) as unknown as ObjectSchema;
        const form = buildForm({...schema, properties: schema.properties ?? {}});
        const run = h('button', {class: 'primary', textContent: c.schema['x-readonly'] ? '보기' : '실행'});
        const out = h('div', {class: 'pr-feature-out', hidden: true});
        run.addEventListener('click', () => {
          const r = ctx.engine()?.tryCall(c.name, form.value());
          if (!r) return;
          out.hidden = false;
          out.classList.toggle('error', !r.ok);
          const xr = (c.schema as {'x-result'?: Schemaish})['x-result'];
          if (r.ok) out.replaceChildren(r.result === null || r.result === undefined ? h('div', {class: 'pr-empty'}, '끝났습니다') : kvTable(r.result, xr));
          else out.replaceChildren(r.error);
          renderStatus();
        });
        wrap.append(h('div', {class: 'pr-feature-form'}, h('div', {class: 'pr-help'}, c.description), form.el, run, out));
      });
      return wrap;
    }));
  };
  const offs = [subscribe(ctx, def.refresh ?? ['nodes', 'history', 'selection'], renderStatus), subscribe(ctx, ['engine'], () => {renderStatus(); renderActions();})];
  renderStatus();
  renderActions();
  return {element: root, dispose: () => {offs.forEach((o) => o()); panel?.dispose();}};
}
