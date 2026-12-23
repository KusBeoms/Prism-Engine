// 불·폭발·자국 창: fire.*, fx.*
import {field, h, look, nodePanel, section, type CustomPanel, type NodeRow, type PanelContext} from '@prism/editor';

interface FxInfo {
  explosions: unknown[];
  decals: {count: number};
  fires: {id: number; name: string; position: number[]; cells: number; burning: number; burnt: number}[];
  flammables: {id: number; name: string; points: number; burning: number; burnt: number}[];
  snow_tracks: number;
  buildings: {count: number; burning: number; burnt: number};
}

export function firePanel(ctx: PanelContext): CustomPanel {
  const f = field<FxInfo>('fire');
  const blast: Record<string, unknown> = {size: 4, scorch: true, ignite: true};
  const mark: Record<string, unknown> = {kind: 'scorch', size: 2, lifetime: 120};
  const step: Record<string, unknown> = {kind: 'feet', length: 0.3, width: 0.11};
  const arg = (command: string, bag: Record<string, unknown>, key: string, more: Partial<NodeRow<FxInfo>> = {}): NodeRow<FxInfo> =>
    ({command, key, read: () => bag[key], local: (v) => {bag[key] = v;}, ...more});
  return nodePanel<FxInfo>(ctx, {
    component: 'fire', shape: 'fire', noun: '불 영역', info: 'fx.info',
    items: (i) => i.fires.map((a) => ({id: a.id, name: a.name, detail: `타는 칸 ${a.burning} · 탄 칸 ${a.burnt} / ${a.cells}`})),
    summary: (i) => `불 영역 ${i.fires.length}곳 · 폭발 ${i.explosions.length} · 자국 ${i.decals.count} · 눈 자국 ${i.snow_tracks} · 타는 메시 ${i.flammables.filter((m) => m.burning > 0).length}/${i.flammables.length} · 불난 건물 ${i.buildings.count}`,
    actions: ({call, state}) => [
      ['불 붙이기', () => call('fire.ignite', {ids: state()!.ids}), true],
      ['불 끄기', () => call('fire.extinguish', {ids: state()!.ids}), true],
      ['터뜨리기', () => {
        const s = state()!;
        for (const a of s.info.fires) if (s.ids.includes(a.id)) call('fx.explode', {...blast, position: a.position});
      }, true],
      ['다시 시작', () => call('fx.clear', {ids: state()!.ids}), true],
    ],
    sections: [['번지기', true, [f('enabled', {label: '번지기'}), f('cell_size'), f('burn_time', {max: 120}), f('spread'), f('wind_factor'), f('buildings')]]],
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
      // 고른 메시를 타게 하거나 불을 붙인다 (값은 인스펙터의 "불에 타기" 칸)
      const mesh = (name: string, run: (ids: number[]) => void) => {
        const b = h('button', {}, name);
        b.addEventListener('click', () => {
          const ids = call<{ids: number[]}>('selection.get')?.ids ?? [];
          if (ids.length) run(ids);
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
        section('타는 메시·건물', true,
          h('div', {class: 'pr-fx-actions'},
            mesh('고른 메시를 타게', (ids) => call('scene.set', {ids, component: 'flammable', value: {enabled: true}})),
            mesh('고른 메시에 불', (ids) => call('fire.ignite', {ids})),
            at('3D 커서 옆 건물에 불', (position) => call('fire.ignite', {ids: [], position})))),
        section('눈 위 자국', false,
          rows(arg('snow.track', step, 'kind'), arg('snow.track', step, 'length', {max: 3}), arg('snow.track', step, 'width', {max: 3}), look('snow_depth', {max: 0.5})),
          h('div', {class: 'pr-fx-actions'},
            at('3D 커서에 찍기', (position) => call('snow.track', {...step, position})),
            mesh('고른 노드가 자국을 남기게', (ids) => call('scene.set', {ids, component: 'tracks', value: {enabled: true}})))),
        section('자국', false,
          rows(arg('fx.decal', mark, 'kind'), arg('fx.decal', mark, 'size', {max: 10}), arg('fx.decal', mark, 'lifetime', {max: 600})),
          h('div', {class: 'pr-fx-actions'}, at('3D 커서에 자국 찍기', (position) => call('fx.decal', {...mark, position})))),
        h('div', {class: 'pr-fx-actions'}, clear)];
    },
    // 타는 칸과 폭발은 씬을 고치지 않아 토픽이 오지 않는다
    live: (i) => i.explosions.length > 0 || i.fires.some((a) => a.burning > 0) || i.flammables.some((a) => a.burning > 0) || i.buildings.burning > 0,
  });
}
