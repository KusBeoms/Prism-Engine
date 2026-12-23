// 물 창: 물 목록·값 칸·물길(water.*, curve.point), 모든 물의 바람과 그리기
import {field, h, look, nodePanel, section, wind, type CustomPanel, type NodePanelApi, type NodeState, type PanelContext} from '@prism/editor';

interface WaterInfo {bodies: {id: number; name: string; kind: string; wave_height: number; curved: boolean; size?: number[]}[]; count: number; wind: {speed: number}; drawn?: {underwater?: boolean}}

/** 곡선 강의 물길: 점 자리 칸과 끼우기·빼기. 3D 뷰에서 점을 끌어도 된다 */
function riverPath({call, state}: NodePanelApi<WaterInfo>) {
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
  return {el, update: (s: NodeState<WaterInfo>) => {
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

/** 배·사람이 만드는 물결: 고른 노드에 붙이기, 3D 커서 자리에 일으키기 */
function ripples(call: NodePanelApi<WaterInfo>['call'], refresh: () => void) {
  const wake = h('button', {title: '고른 노드가 물을 지나거나 물에 떨어지면 물결과 거품을 남긴다'}, '고른 노드가 물결을 일으키게');
  wake.addEventListener('click', () => {
    const ids = call<{ids: number[]}>('selection.get')?.ids ?? [];
    if (ids.length) call('scene.set', {ids, component: 'wake', value: {enabled: true}});
    refresh();
  });
  const drop = h('button', {}, '3D 커서에 물결');
  drop.addEventListener('click', () => {
    const p = call<{position: number[]}>('cursor.get')?.position;
    if (p) call('water.splash', {x: p[0], z: p[2]});
    refresh();
  });
  return {wake, drop};
}

export function waterPanel(ctx: PanelContext): CustomPanel {
  const f = field<WaterInfo>('water');
  return nodePanel<WaterInfo>(ctx, {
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
    always: ({rows, call, refresh}) => {
      const {wake, drop} = ripples(call, refresh);
      return [section('모든 물', true, rows(
      wind('speed', {label: '바람 세기(m/s)', max: 40}), wind('direction', {label: '바람이 불어 가는 쪽(도)', min: 0}),
      look('water'), look('water_fft'), look('water_ripples'), look('water_caustics'), look('underwater')),
      h('div', {class: 'pr-fx-actions'}, wake, drop))];
    },
  });
}
