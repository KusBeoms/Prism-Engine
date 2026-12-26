// 3D 뷰 도구 줄 (HTML). 예전에는 엔진이 3D 뷰 안에 ImGui로 그렸다. 바깥 에디터에서는 엔진이 그 줄을 숨기고
// (Viewport::html_chrome) 같은 일을 여기서 명령으로 한다: 설정은 settings.set, 뷰 도구는 view.* 명령.
// 상태는 view.state와 settings.get으로 읽는다. 단축키(G·R·S, T, M 등)로 바뀐 것은 뷰에서 손을 뗄 때 다시 읽는다.
import {buildForm, h, icon, subscribe, type ObjectSchema, type PanelContext} from '@prism/editor';

interface ViewState {gizmo: string; tool: string; ortho: boolean; isolated: boolean; elements: string; city: string; cell?: string; world?: number[]; pointer?: string}
type Settings = Record<string, unknown>;

const PICK = [['all', '모두 고르기'], ['mesh', '메시만'], ['light', '광원만'], ['camera', '카메라만'], ['collider', '충돌체만'], ['sound', '소리만'], ['empty', '빈 노드만']];
const MODES = [['lit', '빛'], ['unlit', '빛 없이'], ['wireframe', '선'], ['normals', '법선'], ['lod', 'LOD']];
const CITY = [['off', '도시 도구 끔'], ['road', '도로 긋기'], ['road_edit', '도로 고치기'], ['paint', '구역 칠하기'], ['parcels', '필지 나누기'], ['building', '건물 고르기'], ['snap', '도로에 붙이기'], ['terrain', '지형 붓']];

function ibtn(name: string, title: string): HTMLButtonElement {
  const b = h('button', {class: 'pr-ibtn', title});
  b.setAttribute('aria-label', title);
  b.append(icon(name));
  return b;
}

function select(options: string[][], title: string): HTMLSelectElement {
  const s = h('select', {title});
  for (const [v, t] of options) s.append(h('option', {value: v, textContent: t}));
  return s;
}

/** 단추 옆에 뜨는 작은 판. 밖을 누르거나 Esc면 닫힌다 */
export function popover(anchor: HTMLElement, ...children: (Node | string)[]): HTMLElement {
  document.querySelectorAll('.pr-pop').forEach((p) => p.remove());
  const pop = h('div', {class: 'pr-pop'}, ...children);
  const r = anchor.getBoundingClientRect();
  pop.style.top = `${r.bottom + 6}px`;
  pop.style.left = `${Math.max(8, Math.min(r.left, window.innerWidth - 260))}px`;
  document.body.append(pop);
  const close = (e: Event) => {
    if (e instanceof KeyboardEvent ? e.key === 'Escape' : !pop.contains(e.target as Node) && e.target !== anchor && !anchor.contains(e.target as Node)) {
      pop.remove();
      document.removeEventListener('pointerdown', close, true);
      document.removeEventListener('keydown', close, true);
    }
  };
  document.addEventListener('pointerdown', close, true);
  document.addEventListener('keydown', close, true);
  return pop;
}

export interface ViewToolbar {
  el: HTMLElement;
  refresh(): void;
  dispose(): void;
}

export function viewToolbar(ctx: PanelContext, canvas: HTMLCanvasElement, onCamera?: (s: ViewState) => void): ViewToolbar {
  const call = (name: string, args: Record<string, unknown> = {}) => {
    const r = ctx.engine()?.tryCall(name, args);
    if (r && !r.ok) console.warn(`${name}: ${r.error}`);
    refresh();
    return r?.ok ? r.result : null;
  };
  const set = (key: string, value: unknown) => call('settings.set', {[key]: value});

  // 기즈모
  const move = ibtn('move', '이동 (G로 키보드 옮기기)');
  const rot = ibtn('rotate', '회전 (R)');
  const scl = ibtn('scale', '크기 (S)');
  move.onclick = () => call('view.gizmo', {mode: 'move'});
  rot.onclick = () => call('view.gizmo', {mode: 'rotate'});
  scl.onclick = () => call('view.gizmo', {mode: 'scale'});
  const space = ibtn('world', '기즈모 방향: 월드 축');
  const pivot = ibtn('pivot', '여럿을 돌리고 키울 때: 모두의 가운데');
  let st: Settings = {};
  space.onclick = () => set('gizmo_space', st.gizmo_space === 'local' ? 'world' : 'local');
  pivot.onclick = () => set('gizmo_pivot', st.gizmo_pivot === 'individual' ? 'median' : 'individual');

  // 붙이기 (누르면 켜고 끄기, 옆 ▾는 간격과 붙일 곳)
  const snap = ibtn('magnet', '격자에 붙이기 (끄는 동안 Ctrl은 반대로)');
  snap.onclick = () => set('snap', !st.snap);
  const snapMore = ibtn('chevron', '붙이기 간격과 붙일 곳');
  snapMore.classList.add('pr-narrow');
  snapMore.onclick = () => {
    const num = (key: string, def: number, title: string) => {
      const input = h('input', {class: 'pr-input pr-num', type: 'number', value: String(st[key] ?? def), step: 'any', min: '0'});
      input.onchange = () => {const v = Number(input.value); if (v > 0) set(key, v);};
      input.onkeydown = (e) => e.stopPropagation();
      return h('label', {class: 'pr-pop-row'}, title, input);
    };
    const check = (key: string, title: string) => {
      const box = h('input', {type: 'checkbox', checked: !!st[key]});
      box.onchange = () => set(key, box.checked);
      return h('label', {class: 'pr-check'}, box, title);
    };
    popover(snapMore, h('div', {class: 'pr-pop-title'}, '붙이기'),
      num('snap_move', 1, '이동 간격 (m)'), num('snap_rotate', 15, '회전 간격 (도)'), num('snap_scale', 0.1, '크기 간격'),
      check('snap_surface', '표면 기울기대로 세우기'), check('snap_points', '꼭짓점·모서리에 붙이기'), check('snap_city', '도로에 붙이기'));
  };

  // 고르기
  const group = h('button', {title: '클릭하면 맨 위 그룹을 고를지, 안쪽 물체를 고를지', textContent: '물체'});
  group.onclick = () => set('select_mode', st.select_mode === 'group' ? 'object' : 'group');
  const pick = select(PICK, '고를 수 있는 것');
  pick.onchange = () => set('pick_filter', pick.value);

  // 보기
  const mode = select(MODES, '보기 방식');
  mode.onchange = () => set('view_mode', mode.value);
  const cells = ibtn('grid', '월드 셀 경계와 번호');
  cells.onclick = () => set('show_cells', !st.show_cells);
  const dims = ibtn('dims', '고른 것의 가로·깊이·높이');
  dims.onclick = () => set('show_dimensions', st.show_dimensions === false);
  const colliders = ibtn('collider', '물리 충돌체 선과 크기 손잡이');
  colliders.onclick = () => set('show_colliders', !st.show_colliders);
  const top = ibtn('top', '위에서 본 평면도 (T)');
  top.onclick = () => call('view.top');
  const iso = ibtn('eye', '고른 것만 보기 (Shift+H)');
  iso.onclick = () => call('view.isolate');

  // 도구
  const measure = ibtn('ruler', '두 점 사이 거리 재기 (M)');
  measure.onclick = () => {canvas.focus(); call('view.measure');};
  const elems = ibtn('vertex', '고른 메시의 점·선·면 고치기 (Tab)');
  elems.onclick = () => call('view.elements');
  const city = select(CITY, '도시 편집 도구');
  city.onchange = () => {canvas.focus(); call('view.city', {tool: city.value});};
  const more = ibtn('more', '더 보기: 고른 것 보기, 좌표로 가기, 화면 저장, 트랙패드');
  more.onclick = () => {
    const item = (label: string, fn: () => void) => {
      const b = h('button', {class: 'pr-menu-item', textContent: label});
      b.onclick = () => {document.querySelectorAll('.pr-pop').forEach((p) => p.remove()); fn();};
      return b;
    };
    // 스크롤 장치: 자동이면 엔진이 사건 값으로 가린 것을 괄호에 보인다
    const s = ctx.engine()?.tryCall('view.state');
    const seen = s?.ok ? (s.result as ViewState).pointer : undefined;
    const device = select([['auto', seen === 'trackpad' ? '자동 (트랙패드)' : seen === 'mouse' ? '자동 (마우스)' : '자동'],
      ['trackpad', '트랙패드'], ['mouse', '마우스 휠']], '3D 뷰 스크롤 장치');
    device.value = String(st.view_pointer ?? 'auto');
    device.onchange = () => set('view_pointer', device.value);
    const speed = h('input', {class: 'pr-input pr-num', type: 'number', value: String(st.trackpad_speed ?? 1), step: '0.1', min: '0.1', max: '5'});
    speed.onchange = () => {const v = Number(speed.value); if (v >= 0.1 && v <= 5) set('trackpad_speed', v);};
    speed.onkeydown = (e) => e.stopPropagation();
    popover(more,
      item('고른 것 보기 (F)', () => call('view.frame')),
      item('좌표·셀로 가기…', () => commandPopover('view.goto', '가기')),
      item('화면 저장…', () => commandPopover('view.screenshot', '저장')),
      h('label', {class: 'pr-pop-row'}, '스크롤 장치', device), h('label', {class: 'pr-pop-row'}, '트랙패드 빠르기', speed));
  };
  // 인자가 있는 명령: 그 스키마로 칸을 만든다 (MCP 도구 입력과 같은 스키마)
  const commandPopover = (name: string, runLabel: string) => {
    const c = ctx.engine()?.list().find((x) => x.name === name);
    if (!c) return;
    const schema = Object.fromEntries(Object.entries(c.schema).filter(([k]) => !k.startsWith('x-'))) as unknown as ObjectSchema;
    const form = buildForm({...schema, properties: schema.properties ?? {}});
    form.el.addEventListener('keydown', (e) => e.stopPropagation());
    const run = h('button', {class: 'primary', textContent: runLabel});
    const pop = popover(more, h('div', {class: 'pr-pop-title'}, String((c.schema as {title?: string}).title ?? name)), form.el, run);
    run.onclick = () => {call(name, form.value() as Record<string, unknown>); pop.remove();};
  };

  const el = h('div', {class: 'pr-vt', role: 'toolbar'},
    h('div', {class: 'pr-seg'}, move, rot, scl),
    h('div', {class: 'pr-seg'}, space, pivot),
    h('div', {class: 'pr-seg'}, snap, snapMore),
    h('span', {class: 'pr-vsep'}),
    h('div', {class: 'pr-seg'}, group), pick,
    h('span', {class: 'pr-vt-spacer'}),
    h('div', {class: 'pr-seg'}, measure, elems), city,
    h('span', {class: 'pr-vsep'}),
    mode, h('div', {class: 'pr-seg'}, cells, dims, colliders, top, iso), more);
  el.setAttribute('aria-label', '3D 뷰 도구');

  const press = (b: HTMLElement, on: boolean) => b.setAttribute('aria-pressed', String(on));
  let retries = 0;
  function refresh() {
    const engine = ctx.engine();
    if (!engine) return;
    const s = engine.tryCall('settings.get');
    if (s.ok) st = (s.result as {settings?: Settings}).settings ?? (s.result as Settings);
    const v = engine.tryCall('view.state');
    const vs = v.ok ? v.result as ViewState : null;
    // 3D 뷰 명령은 엔진이 첫 그림을 준비한 뒤에 생긴다. 그 전이면 조금 뒤에 다시 읽는다
    if (!vs && retries++ < 40) setTimeout(refresh, 250);
    if (vs) {
      press(move, vs.gizmo === 'move'); press(rot, vs.gizmo === 'rotate'); press(scl, vs.gizmo === 'scale');
      press(top, vs.ortho); press(iso, vs.isolated); press(measure, vs.tool === 'measure'); press(elems, vs.elements !== 'off');
      city.value = vs.city || 'off';
      onCamera?.(vs);
    }
    const local = st.gizmo_space === 'local';
    space.replaceChildren(icon(local ? 'local' : 'world'));
    space.title = local ? '기즈모 방향: 고른 것의 축' : '기즈모 방향: 월드 축';
    press(space, local);
    const each = st.gizmo_pivot === 'individual';
    pivot.replaceChildren(icon(each ? 'each' : 'pivot'));
    pivot.title = each ? '여럿을 돌리고 키울 때: 각자 피벗' : '여럿을 돌리고 키울 때: 모두의 가운데';
    press(pivot, each);
    press(snap, !!st.snap);
    group.textContent = st.select_mode === 'group' ? '그룹' : '물체';
    pick.value = String(st.pick_filter ?? 'all');
    mode.value = String(st.view_mode ?? 'lit');
    press(cells, !!st.show_cells); press(dims, st.show_dimensions !== false); press(colliders, !!st.show_colliders);
  }
  const later = () => requestAnimationFrame(refresh);
  canvas.addEventListener('pointerup', later);
  canvas.addEventListener('keyup', later);
  const off = subscribe(ctx, ['engine', 'document', 'selection'], refresh);
  // 도시 창이나 AI가 view.city로 도구를 바꾼 것은 토픽이 오지 않는다. 목록을 펼친 동안에는 건드리지 않는다
  const timer = setInterval(() => {
    if (!el.offsetParent || document.activeElement === city) return;
    const r = ctx.engine()?.tryCall('view.city');
    if (r?.ok) city.value = (r.result as {tool?: string}).tool || 'off';
  }, 500);
  refresh();
  return {el, refresh, dispose: () => {off(); clearInterval(timer); canvas.removeEventListener('pointerup', later); canvas.removeEventListener('keyup', later);}};
}
