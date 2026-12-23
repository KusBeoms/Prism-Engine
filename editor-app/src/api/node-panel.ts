// 노드 컴포넌트 하나를 다루는 창의 틀(입자·물·불이 쓴다): 있는 것 목록, 만들기, 미리 설정, 고른 것의 값 칸, 단추.
// 값은 scene.set(컴포넌트 칸)으로 바꾼다. 여럿을 고르면 모두 함께 바뀌고, 서로 다른 값은 —로 보인다.
import {h, type PanelContext} from './dom.js';
import {caller, controlRows, section, type ControlBox, type ControlRow, type CustomPanel} from './controls.js';

export interface NodeItem {id: number; name: string; detail: string}
export interface NodeState<I> {
  info: I;
  /** 값 칸이 바꿀 노드: 고른 것 가운데 이 컴포넌트가 있는 것 */
  ids: number[];
  values: Record<string, unknown>;
  mixed: Set<string>;
  render: Record<string, unknown>;
  wind: Record<string, unknown>;
}
interface Inspected {ids: number[]; name?: unknown; components: {name: string; fields: {key: string; value?: unknown; mixed?: boolean}[]}[]}

/** 한 번에 보일 줄 수. 넘으면 몇 개 더 있는지만 알린다 */
const LIST_MAX = 100;

export interface NodePanelDef<I> {
  component: string;
  /** scene.create의 shape */
  shape: string;
  /** 사람이 부르는 이름: "입자 방출기" */
  noun: string;
  /** 목록을 읽는 명령 */
  info: string;
  items: (info: I) => NodeItem[];
  summary: (info: I) => string;
  /** 미리 설정 명령: 목록과 바꾸기 */
  presets?: {list: string; apply: string};
  /** 고른 것이 있을 때 보일 칸 묶음 */
  sections: [title: string, open: boolean, rows: ControlRow<NodeState<I>>[]][];
  /** 단추 줄: [이름, 할 일, 고른 것이 있어야 하는가] */
  actions?: (api: NodePanelApi<I>) => [string, () => void, boolean][];
  /** 고른 것이 있을 때 칸 아래에 붙는 것 (다시 읽을 때마다 update) */
  extra?: (api: NodePanelApi<I>) => {el: HTMLElement; update: (s: NodeState<I>) => void};
  /** 고른 것과 상관없이 늘 보일 묶음 */
  always?: (api: NodePanelApi<I>) => HTMLElement[];
  /** 참이면 씬이 바뀌지 않아도 값이 움직인다: 창이 보이는 동안 다시 읽는다 */
  live?: (info: I) => boolean;
}
export interface NodePanelApi<I> {
  call: ReturnType<typeof caller>;
  rows: (...list: ControlRow<NodeState<I>>[]) => HTMLElement;
  state: () => NodeState<I> | null;
  refresh: () => void;
}

export function nodePanel<I>(ctx: PanelContext, def: NodePanelDef<I>): CustomPanel {
  const call = caller(ctx);
  const boxes: ControlBox<NodeState<I>>[] = [];
  let state: NodeState<I> | null = null;
  const rows = (...list: ControlRow<NodeState<I>>[]) => {
    const b = controlRows(ctx, list);
    boxes.push(b);
    return b.el;
  };

  const read = () => {
    const info = call<I>(def.info);
    const render = call<{settings: Record<string, unknown>}>('render.info');
    const wind = call<Record<string, unknown>>('wind.get');
    let picked = call<Inspected>('inspector.get');
    if (!info || !render || !wind || !picked) return null;
    let comp = picked.components.find((c) => c.name === def.component);
    if (!comp && picked.ids.length > 1) {
      // 섞어 골랐으면 이 컴포넌트가 있는 것만
      const have = new Set(def.items(info).map((i) => i.id));
      const ids = picked.ids.filter((id) => have.has(id));
      if (ids.length) {
        picked = call<Inspected>('inspector.get', {ids}) ?? picked;
        comp = picked.components.find((c) => c.name === def.component);
      }
    }
    const next: NodeState<I> = {info, ids: comp ? picked.ids : [], render: render.settings, wind,
      values: Object.fromEntries((comp?.fields ?? []).map((f) => [f.key, f.value])),
      mixed: new Set((comp?.fields ?? []).filter((f) => f.mixed).map((f) => f.key))};
    return {next, name: picked.ids.length > 1 ? `${def.noun} ${picked.ids.length}개` : String(picked.name ?? '')};
  };

  const summary = h('span', {class: 'pr-env-sky'});
  const list = h('div', {class: 'pr-fx-list'});
  const make = h('button', {}, `${def.noun} 만들기`);
  make.addEventListener('click', () => call('scene.create', {shape: def.shape, name: def.noun}));
  const target = h('div', {class: 'pr-fx-target'});
  const presets = h('div', {class: 'pr-env-presets'});
  presets.setAttribute('role', 'group');
  presets.setAttribute('aria-label', '미리 설정');
  if (def.presets)
    for (const p of call<{presets: {name: string; title: string}[]}>(def.presets.list)?.presets ?? []) {
      const b = h('button', {}, p.title);
      b.dataset.preset = p.name;
      b.addEventListener('click', () => {if (state?.ids.length) call(def.presets!.apply, {ids: state.ids, name: p.name});});
      presets.append(b);
    }
  const api: NodePanelApi<I> = {call, rows, state: () => state, refresh: () => refresh()};
  const actions = h('div', {class: 'pr-fx-actions'});
  const needTarget: HTMLButtonElement[] = [];
  for (const [name, run, need] of def.actions?.(api) ?? []) {
    const b = h('button', {}, name);
    b.addEventListener('click', () => {run(); refresh();});
    if (need) needTarget.push(b);
    actions.append(b);
  }
  const extra = def.extra?.(api);
  const editor = h('div', {}, target, ...(def.presets ? [presets] : []),
    ...def.sections.map(([title, open, r]) => section(title, open, rows(...r))), ...(extra ? [extra.el] : []));
  const hint = h('div', {class: 'pr-empty'}, `고른 ${def.noun}의 값 칸이 여기 나온다. 위 목록이나 3D 뷰, 아웃라이너에서 고른다`);
  const el = h('div', {class: 'pr-env pr-effect'},
    h('div', {class: 'pr-env-head'}, summary), list,
    h('div', {class: 'pr-fx-actions'}, make), ...(actions.childElementCount ? [actions] : []),
    hint, editor, ...(def.always?.(api) ?? []));
  el.dataset.component = def.component;

  const drawList = (s: NodeState<I>) => {
    const items = def.items(s.info), chosen = new Set(s.ids);
    list.hidden = !items.length;
    const want = items.slice(0, LIST_MAX);
    // 줄 수가 같으면 단추를 그대로 두고 글만 바꾼다(누르는 중인 단추를 지키려고)
    if (list.querySelectorAll('button').length !== want.length) {
      list.replaceChildren(...want.map(() => {
        const b = h('button', {}, h('span'), h('span'));
        b.addEventListener('click', (e) => call('selection.set', {ids: [Number(b.dataset.id)], mode: e.metaKey || e.ctrlKey ? 'toggle' : 'replace'}));
        return b;
      }));
    }
    list.querySelector('.pr-empty')?.remove();
    if (items.length > want.length) list.append(h('div', {class: 'pr-empty'}, `${items.length - want.length}개 더 있음 (아웃라이너에서 찾는다)`));
    list.querySelectorAll('button').forEach((b, i) => {
      const it = want[i];
      b.dataset.id = String(it.id);
      b.children[0].textContent = it.name;
      b.children[1].textContent = it.detail;
      b.setAttribute('aria-pressed', String(chosen.has(it.id)));
    });
  };

  function refresh() {
    const r = read();
    if (!r) return;
    state = r.next;
    summary.textContent = def.summary(state.info);
    drawList(state);
    const some = state.ids.length > 0;
    editor.hidden = !some;
    hint.hidden = some;
    target.textContent = r.name;
    for (const b of needTarget) b.disabled = !some;
    for (const b of presets.querySelectorAll('button')) b.setAttribute('aria-pressed', String(!state.mixed.has('preset') && b.dataset.preset === state.values.preset));
    for (const b of boxes) b.update(state);
    extra?.update(state);
  }
  const timer = def.live ? setInterval(() => {if (state && el.offsetParent && def.live!(state.info)) refresh();}, 500) : undefined;
  refresh();
  return {el, refresh, dispose: () => {clearInterval(timer); boxes.forEach((b) => b.dispose());}};
}

export type NodeRow<I> = ControlRow<NodeState<I>>;
/** 고른 노드의 컴포넌트 칸 */
export const field = <I>(component: string) => (key: string, more: Partial<NodeRow<I>> = {}): NodeRow<I> => ({
  command: 'scene.set', component, key, read: (s) => s.values[key], mixed: (s) => s.mixed.has(key), extra: (s) => ({ids: s.ids}), ...more});
/** 그리기 설정(render.settings)의 칸 */
export const look = <I>(key: string, more: Partial<NodeRow<I>> = {}): NodeRow<I> => ({command: 'render.settings', key, read: (s) => s.render[key], ...more});
/** 바람(wind.set)의 칸 */
export const wind = <I>(key: string, more: Partial<NodeRow<I>> = {}): NodeRow<I> => ({command: 'wind.set', key, read: (s) => s.wind[key], ...more});
