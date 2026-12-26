// 도시 패널: 도시 도구 단추, 고른 도로의 단면·차선, 고른 건물의 스타일, 새로 그릴 도로·칠하기·필지·붙이기 설정.
// 고르기는 3D 뷰(도로 고치기·건물 고르기 도구)에서 하고 view.city가 알려 준다. 값은 city.road.*·city.building.* 명령으로 바꾼다.
import {caller, controlRows, h, section, type ControlBox, type ControlRow, type CustomPanel, type PanelContext} from '@prism/editor';

interface View {tool: string; road?: string; road_point?: number; building?: string}
interface Road {road: string; profile: string; length: number; points: number; [key: string]: unknown}
interface Building {id: string; style: string; floors: number; height: number; w: number; d: number; generated: boolean}
interface S {view: View; road: Road | null; building: Building | null; settings: Record<string, unknown>}

const TOOLS = [['road', '도로 긋기'], ['road_edit', '도로 고치기'], ['building', '건물 고르기'], ['paint', '구역 칠하기'], ['parcels', '필지 나누기'], ['snap', '도로에 붙이기'], ['terrain', '지형 붓']];

export function cityPanel(ctx: PanelContext): CustomPanel {
  const call = caller(ctx);
  const boxes: ControlBox<S>[] = [];
  const rows = (...list: ControlRow<S>[]) => {
    const b = controlRows(ctx, list);
    boxes.push(b);
    return b.el;
  };
  const lane = (key: string): ControlRow<S> => ({command: 'city.road.set', key, settle: true, read: (s) => s.road?.[key], extra: (s) => ({road: s.view.road})});
  const setting = (key: string): ControlRow<S> => ({command: 'settings.set', key, read: (s) => s.settings[key]});

  const tools = h('div', {class: 'pr-env-presets'});
  tools.setAttribute('role', 'group');
  tools.setAttribute('aria-label', '도시 도구');
  let view: View = {tool: 'off'};
  for (const [tool, name] of TOOLS) {
    const b = h('button', {}, name);
    b.dataset.tool = tool;
    b.addEventListener('click', () => {call('view.city', {tool: view.tool === tool ? 'off' : tool}); refresh();});
    tools.append(b);
  }
  const roadName = h('div', {class: 'pr-fx-target'}), roadHint = h('div', {class: 'pr-empty'}, '"도로 고치기"를 켜고 3D 뷰에서 도로를 누르면 단면과 차선 칸이 나온다');
  const removeRoad = h('button', {}, '도로 지우기');
  removeRoad.addEventListener('click', () => {if (view.road) call('city.road.remove', {road: view.road}); refresh();});
  const roadBody = h('div', {}, roadName,
    rows({command: 'city.road.profile', key: 'profile', read: (s) => s.road?.profile, extra: (s) => ({road: s.view.road})},
      ...['lanes', 'lane_width', 'one_way', 'median', 'sidewalk', 'planting', 'parking_left', 'parking_right', 'shoulder'].map(lane)),
    h('div', {class: 'pr-fx-actions'}, removeRoad));
  const houseName = h('div', {class: 'pr-fx-target'}), houseHint = h('div', {class: 'pr-empty'}, '"건물 고르기"를 켜고 3D 뷰에서 건물을 누르면 스타일 칸이 나온다');
  const removeHouse = h('button', {}, '건물 지우기');
  removeHouse.addEventListener('click', () => {if (view.building) call('city.building.remove', {id: view.building}); refresh();});
  const houseBody = h('div', {}, houseName,
    rows({command: 'city.building.style', key: 'style', read: (s) => s.building?.style, extra: (s) => ({id: s.view.building})}),
    h('div', {class: 'pr-fx-actions'}, removeHouse));

  // 도시 통째로: 없으면 새로 놓고, 있으면 지운다
  const whole = h('div', {class: 'pr-fx-target'});
  const action = (name: string, command: string, args: unknown = {}) => {
    const b = h('button', {}, name);
    b.addEventListener('click', () => {call(command, args); refresh();});
    return b;
  };
  const removeCity = action('도시 지우기', 'city.remove');

  const el = h('div', {class: 'pr-env pr-city'},
    section('도시', true, whole, h('div', {class: 'pr-fx-actions'},
      action('빈 땅으로', 'city.new', {from: 'empty'}), action('예시 도시로', 'city.new', {from: 'sample'}), removeCity)),
    section('도시 도구', true, tools),
    section('고른 도로', true, roadHint, roadBody),
    section('고른 건물', true, houseHint, houseBody),
    section('도구 설정', true, rows(setting('city_road_profile'), setting('city_paint_use'), setting('city_paint_radius'), setting('city_parcel_width'),
      setting('city_snap_mode'), setting('snap_city'))));

  let shown = '';
  function refresh() {
    // 3D 뷰 명령은 첫 그림 뒤에 생긴다
    const r = ctx.engine()?.tryCall('view.city');
    view = r?.ok ? r.result as View : {tool: 'off'};
    shown = JSON.stringify(view);
    const settings = call<{settings: Record<string, unknown>}>('settings.get')?.settings ?? {};
    // 되돌리기로 사라진 도로·건물을 아직 고르고 있을 수 있어 까닭을 남기지 않고 묻는다
    const ask = <T>(name: string, args: unknown) => {const a = ctx.engine()?.tryCall(name, args); return a?.ok ? a.result as T : null;};
    const road = view.road ? ask<Road>('city.road.info', {road: view.road}) : null;
    const building = view.building ? ask<Building>('city.building.info', {id: view.building}) : null;
    const info = ask<{own: boolean; roads: number; buildings: number}>('city.info', {});
    whole.textContent = info?.own ? `도로 ${info.roads} · 건물 ${info.buildings}` : '이 씬에는 도시가 없다. 도로나 지형을 그으면 빈 땅에서 시작한다';
    removeCity.disabled = !info?.own;
    for (const b of tools.querySelectorAll('button')) b.setAttribute('aria-pressed', String(b.dataset.tool === view.tool));
    roadHint.hidden = !!road;
    roadBody.hidden = !road;
    if (road) roadName.textContent = `도로 ${road.road} · 길이 ${Math.round(road.length)} m · 점 ${road.points}개`;
    houseHint.hidden = !!building;
    houseBody.hidden = !building;
    if (building) houseName.textContent = `건물 ${building.id} · ${building.floors}층 · 높이 ${building.height} m`;
    for (const b of boxes) b.update({view, road, building, settings});
  }
  // 3D 뷰에서 도로·건물을 누른 것은 씬을 고치지 않아 토픽이 오지 않는다: 고른 것이 달라졌을 때만 다시 그린다
  const timer = setInterval(() => {
    if (!el.offsetParent) return;
    const r = ctx.engine()?.tryCall('view.city');
    if (r?.ok && JSON.stringify(r.result) !== shown) refresh();
  }, 250);
  refresh();
  return {el, refresh, dispose: () => {clearInterval(timer); boxes.forEach((b) => b.dispose());}};
}
