// 입자·물·불 패널: 고른 방출기·물 판·불 영역을 따라가는 값 칸과 "터뜨리기·다시 시작" 단추.
// 값은 scene.set(컴포넌트 칸), 미리 설정은 particles.preset·water.preset, 단추는 particles.burst·restart, fx.explode·clear, fire.ignite·extinguish.
// 모두 MCP와 같은 명령이고, 되돌리기 기록도 같다. 여럿을 고르면 모두 함께 바뀌고, 서로 다른 값은 —로 보인다.
import {h, type PanelContext} from './common.js';
import {caller, controlRows, section, type ControlBox, type ControlRow, type CustomPanel} from './controls.js';

interface Item {id: number; name: string; detail: string}
interface State<I> {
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

interface EffectDef<I> {
  component: string;
  /** scene.create의 shape */
  shape: string;
  /** 사람이 부르는 이름: "입자 방출기" */
  noun: string;
  /** 목록을 읽는 명령 */
  info: string;
  items: (info: I) => Item[];
  summary: (info: I) => string;
  /** 미리 설정 명령: 목록과 바꾸기 */
  presets?: {list: string; apply: string};
  /** 고른 것이 있을 때 보일 칸 묶음 */
  sections: [title: string, open: boolean, rows: ControlRow<State<I>>[]][];
  /** 단추 줄: [이름, 할 일, 고른 것이 있어야 하는가] */
  actions?: (api: Api<I>) => [string, () => void, boolean][];
  /** 고른 것이 있을 때 칸 아래에 붙는 것 (다시 읽을 때마다 update) */
  extra?: (api: Api<I>) => {el: HTMLElement; update: (s: State<I>) => void};
  /** 고른 것과 상관없이 늘 보일 묶음 */
  always?: (api: Api<I>) => HTMLElement[];
  /** 참이면 씬이 바뀌지 않아도 값이 움직인다: 창이 보이는 동안 다시 읽는다 */
  live?: (info: I) => boolean;
}
interface Api<I> {
  call: ReturnType<typeof caller>;
  rows: (...list: ControlRow<State<I>>[]) => HTMLElement;
  state: () => State<I> | null;
  refresh: () => void;
}

function effectPanel<I>(ctx: PanelContext, def: EffectDef<I>): CustomPanel {
  const call = caller(ctx);
  const boxes: ControlBox<State<I>>[] = [];
  let state: State<I> | null = null;
  const rows = (...list: ControlRow<State<I>>[]) => {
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
    const next: State<I> = {info, ids: comp ? picked.ids : [], render: render.settings, wind,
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
  const api: Api<I> = {call, rows, state: () => state, refresh: () => refresh()};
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

  const drawList = (s: State<I>) => {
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

type Row<I> = ControlRow<State<I>>;
/** 고른 노드의 컴포넌트 칸 */
const field = <I>(component: string) => (key: string, more: Partial<Row<I>> = {}): Row<I> => ({
  command: 'scene.set', component, key, read: (s) => s.values[key], mixed: (s) => s.mixed.has(key), extra: (s) => ({ids: s.ids}), ...more});
const look = <I>(key: string, more: Partial<Row<I>> = {}): Row<I> => ({command: 'render.settings', key, read: (s) => s.render[key], ...more});
const wind = <I>(key: string, more: Partial<Row<I>> = {}): Row<I> => ({command: 'wind.set', key, read: (s) => s.wind[key], ...more});

// ---------- 입자 ----------
interface ParticleInfo {emitters: {id: number; name: string; estimate: number; emitting: boolean}[]; count: number; particles_estimate: number; gpu_bytes: number}

export function particlePanel(ctx: PanelContext): CustomPanel {
  const f = field<ParticleInfo>('particle_emitter');
  let count = 100;
  return effectPanel<ParticleInfo>(ctx, {
    component: 'particle_emitter', shape: 'particle_emitter', noun: '입자 방출기', info: 'particles.info',
    items: (i) => i.emitters.map((e) => ({id: e.id, name: e.name, detail: e.emitting ? `입자 ${e.estimate}개쯤` : '멈춤'})),
    summary: (i) => i.count ? `방출기 ${i.count}개 · 산 입자 ${i.particles_estimate}개쯤 · GPU ${(i.gpu_bytes / 1048576).toFixed(1)} MB` : '씬에 입자 방출기가 없음',
    presets: {list: 'particles.presets', apply: 'particles.preset'},
    actions: ({call, state}) => [
      ['터뜨리기', () => call('particles.burst', {ids: state()!.ids, count}), true],
      ['다시 시작', () => call('particles.restart', {ids: state()!.ids}), true],
      ['모두 다시 시작', () => call('particles.restart'), false],
    ],
    sections: [
      ['내기', true, [
        f('enabled', {label: '내기'}),
        {command: 'particles.burst', key: 'count', label: '터뜨릴 수', max: 5000, read: () => count, local: (v) => {count = Number(v);}},
        f('rate', {max: 2000}), f('lifetime', {max: 30}), f('lifetime_jitter'), f('max_particles', {max: 20000})]],
      ['나오는 자리와 움직임', true, [
        f('shape'), f('shape_size', {show: (s) => s.values.shape !== 'point'}), f('direction'), f('spread'),
        f('speed', {max: 50}), f('speed_jitter'), f('gravity', {min: -2, max: 2}), f('drag', {max: 10}), f('wind'), f('spin', {max: 720}),
        f('collide'), f('bounce', {locked: (s) => s.values.collide === false ? '땅에 부딪히기를 켜야 쓴다' : null})]],
      ['모양', true, [
        f('size_start', {max: 10}), f('size_end', {max: 10}), f('size_jitter'), f('color_start'), f('opacity_start'), f('color_end'), f('opacity_end'),
        f('emissive', {max: 50}), f('blend'), f('lit')]],
    ],
  });
}

// ---------- 물 ----------
interface WaterInfo {bodies: {id: number; name: string; kind: string; wave_height: number; curved: boolean; size?: number[]}[]; count: number; wind: {speed: number}; drawn?: {underwater?: boolean}}

/** 곡선 강의 물길: 점 자리 칸과 끼우기·빼기. 3D 뷰에서 점을 끌어도 된다 */
function riverPath({call, state}: Api<WaterInfo>) {
  const text = h('div', {class: 'pr-river-note'});
  const turn = h('button', {}, '곡선 강으로 바꾸기');
  turn.addEventListener('click', () => {const id = state()?.ids[0]; if (id) call('water.river', {id});});
  const points = h('div', {class: 'pr-river-points'});
  let line: {id: number; points: number[][]; length: number} | null = null;
  const at = (i: number, op: string, p?: number[]) => {
    if (line) call('curve.point', {id: line.id, index: i, op, ...(p ? {at: p} : {})});
  };
  const row = (i: number) => {
    const inputs = ['x', 'y', 'z'].map((axis, k) => {
      const input = h('input', {type: 'number', step: '0.5', class: 'pr-input'});
      input.setAttribute('aria-label', `점 ${i + 1} ${axis}`);
      input.addEventListener('change', () => {
        const p = line && [...line.points[i]];
        if (!p || !Number.isFinite(input.valueAsNumber)) return;
        p[k] = input.valueAsNumber;
        at(i, 'move', p);
      });
      return input;
    });
    const add = h('button', {title: '이 점 뒤에 점 끼우기'}, '+');
    add.addEventListener('click', () => {
      if (!line) return;
      const a = line.points[i], b = line.points[i + 1], prev = line.points[i - 1];
      // 다음 점과의 가운데. 마지막 점이면 오던 쪽으로 이어 간다
      at(i + 1, 'insert', a.map((v, k) => b ? (v + b[k]) / 2 : 2 * v - prev[k]));
    });
    const del = h('button', {title: '이 점 빼기'}, '−');
    del.addEventListener('click', () => at(i, 'remove'));
    return h('div', {class: 'pr-river-point'}, h('span', {}, String(i + 1)), ...inputs, add, del);
  };
  const el = section('물길', true, h('div', {}, text, turn, points));
  return {el, update: (s: State<WaterInfo>) => {
    const body = s.ids.length === 1 ? s.info.bodies.find((b) => b.id === s.ids[0]) : undefined;
    el.hidden = s.ids.length !== 1 || s.values.kind === 'ocean' || !body;
    turn.hidden = !!body?.curved;
    points.hidden = !body?.curved;
    line = body?.curved ? call<{id: number; points: number[][]; length: number}>('curve.info', {id: body.id}) ?? null : null;
    text.textContent = line ? `길이 ${line.length.toFixed(1)} m · 점 1에서 점 ${line.points.length}(으)로 흐른다. 3D 뷰에서 점을 끌어도 된다 (Shift: 위아래)`
      : '네모난 판이다. 곡선 강으로 바꾸면 점을 끌어 물길을 휠 수 있다';
    if (!line) return;
    if (points.childElementCount !== line.points.length) points.replaceChildren(...line.points.map((_, i) => row(i)));
    line.points.forEach((p, i) => points.children[i].querySelectorAll('input').forEach((input, k) => {
      if (document.activeElement !== input) input.value = String(Math.round(p[k] * 1000) / 1000);
    }));
    points.querySelectorAll<HTMLButtonElement>('button:last-child').forEach((b) => {b.disabled = line!.points.length <= 2;});
  }};
}

export function waterPanel(ctx: PanelContext): CustomPanel {
  const f = field<WaterInfo>('water');
  return effectPanel<WaterInfo>(ctx, {
    component: 'water', shape: 'water', noun: '물', info: 'water.info',
    items: (i) => i.bodies.map((b) => ({id: b.id, name: b.name, detail: b.curved && b.size ? `곡선 강 ${b.size[1].toFixed(0)} m` : `파도 ${b.wave_height.toFixed(2)} m`})),
    summary: (i) => i.count ? `물 ${i.count}곳 · 바람 ${i.wind.speed.toFixed(1)} m/s${i.drawn?.underwater ? ' · 카메라가 물 밑' : ''}` : '씬에 물이 없음',
    presets: {list: 'water.presets', apply: 'water.preset'},
    sections: [
      ['수면', true, [f('enabled'), f('kind'), f('color'), f('clarity'), f('roughness')]],
      ['파도와 흐름', true, [f('waves'), f('choppiness'), f('foam'), f('flow_speed'),
        f('width', {max: 60, show: (s) => s.info.bodies.some((b) => b.curved && s.ids.includes(b.id))})]],
    ],
    extra: riverPath,
    always: ({rows}) => [section('모든 물', true, rows(
      wind('speed', {label: '바람 세기(m/s)', max: 40}), wind('direction', {label: '바람이 불어 가는 쪽(도)', min: 0}),
      look('water'), look('water_caustics'), look('underwater')))],
  });
}

// ---------- 불·폭발·자국 ----------
interface FxInfo {
  explosions: unknown[];
  decals: {count: number};
  fires: {id: number; name: string; position: number[]; cells: number; burning: number; burnt: number}[];
}

export function firePanel(ctx: PanelContext): CustomPanel {
  const f = field<FxInfo>('fire');
  const blast: Record<string, unknown> = {size: 4, scorch: true, ignite: true};
  const mark: Record<string, unknown> = {kind: 'scorch', size: 2, lifetime: 120};
  const arg = (command: string, bag: Record<string, unknown>, key: string, more: Partial<Row<FxInfo>> = {}): Row<FxInfo> =>
    ({command, key, read: () => bag[key], local: (v) => {bag[key] = v;}, ...more});
  return effectPanel<FxInfo>(ctx, {
    component: 'fire', shape: 'fire', noun: '불 영역', info: 'fx.info',
    items: (i) => i.fires.map((a) => ({id: a.id, name: a.name, detail: `타는 칸 ${a.burning} · 탄 칸 ${a.burnt} / ${a.cells}`})),
    summary: (i) => `불 영역 ${i.fires.length}곳 · 폭발 ${i.explosions.length} · 자국 ${i.decals.count}`,
    actions: ({call, state}) => [
      ['불 붙이기', () => call('fire.ignite', {ids: state()!.ids}), true],
      ['불 끄기', () => call('fire.extinguish', {ids: state()!.ids}), true],
      ['터뜨리기', () => {
        const s = state()!;
        for (const a of s.info.fires) if (s.ids.includes(a.id)) call('fx.explode', {...blast, position: a.position});
      }, true],
      ['다시 시작', () => call('fx.clear', {ids: state()!.ids}), true],
    ],
    sections: [['번지기', true, [f('enabled', {label: '번지기'}), f('cell_size'), f('burn_time', {max: 120}), f('spread'), f('wind_factor')]]],
    always: ({call, rows, refresh}) => {
      const at = (name: string, run: (position: number[]) => void) => {
        const b = h('button', {}, name);
        b.addEventListener('click', () => {
          const c = call<{position: number[]}>('cursor.get');
          if (c) run(c.position);
          refresh();
        });
        return b;
      };
      const clear = h('button', {}, '폭발·자국·불 모두 지우기');
      clear.addEventListener('click', () => {call('fx.clear'); refresh();});
      return [
        section('폭발', true,
          rows(arg('fx.explode', blast, 'size', {max: 20}), arg('fx.explode', blast, 'scorch'), arg('fx.explode', blast, 'ignite'), look('camera_shake'), look('heat_haze')),
          h('div', {class: 'pr-fx-actions'}, at('3D 커서에서 터뜨리기', (position) => call('fx.explode', {...blast, position})))),
        section('자국', false,
          rows(arg('fx.decal', mark, 'kind'), arg('fx.decal', mark, 'size', {max: 10}), arg('fx.decal', mark, 'lifetime', {max: 600})),
          h('div', {class: 'pr-fx-actions'}, at('3D 커서에 자국 찍기', (position) => call('fx.decal', {...mark, position})))),
        h('div', {class: 'pr-fx-actions'}, clear)];
    },
    // 타는 칸과 폭발은 씬을 고치지 않아 토픽이 오지 않는다
    live: (i) => i.explosions.length > 0 || i.fires.some((a) => a.burning > 0),
  });
}
