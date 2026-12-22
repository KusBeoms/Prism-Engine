// 소리 패널: 전체 크기, 소리 노드 듣기, 비·바람 바탕 소리, 잔향과 공간 음향, 물건이 부딪는 소리.
// audio.set·audio.play·audio.stop·audio.ambience.set·audio.env.set·audio.contact.set 명령을 부른다(MCP와 같은 명령).
import {h, type PanelContext} from './common.js';
import {caller, controlRows, section, type ControlBox, type ControlRow, type CustomPanel} from './controls.js';

interface S {
  master: number;
  sources: {id: number; name: string; playing: boolean}[];
  ambience: {source: string; settings: Record<string, unknown>; sky: number; thunder_coming: number;
    sources: {id: number; name: string; kind: string; distance: number; gain: number}[]} & Record<string, unknown>;
  env: {settings: Record<string, unknown>; room: number; enclosure: number; rt60: number[]};
  contact: Record<string, unknown>;
}

const KIND: Record<string, string> = {waves: '파도', lake: '호수', river: '강', waterfall: '폭포', fire: '불'};

export function audioPanel(ctx: PanelContext): CustomPanel {
  const call = caller(ctx);
  const boxes: ControlBox<S>[] = [];
  const rows = (...list: ControlRow<S>[]) => {
    const b = controlRows(ctx, list);
    boxes.push(b);
    return b.el;
  };
  const byWeather = (s: S) => s.ambience.source === 'weather' ? '날씨가 정한다. "날씨 따르기"를 끄면 손으로 바꿀 수 있다' : null;
  // 날씨를 따르는 동안은 날씨가 준 값을, 아니면 손으로 준 값을 보인다
  const amb = (key: string, more: Partial<ControlRow<S>> = {}): ControlRow<S> =>
    ({command: 'audio.ambience.set', key, read: (s) => s.ambience.source === 'weather' ? s.ambience[key] : s.ambience.settings[key], locked: byWeather, ...more});
  const env = (key: string, more: Partial<ControlRow<S>> = {}): ControlRow<S> => ({command: 'audio.env.set', key, read: (s) => s.env.settings[key], ...more});
  const contact = (key: string, more: Partial<ControlRow<S>> = {}): ControlRow<S> => ({command: 'audio.contact.set', key, read: (s) => s.contact[key], ...more});

  const list = h('div', {class: 'pr-fx-list'});
  const none = h('div', {class: 'pr-empty'}, '씬에 소리 노드가 없음');
  const button = (name: string, run: () => void) => {
    const b = h('button', {}, name);
    b.addEventListener('click', () => {run(); refresh();});
    return b;
  };
  // 크기는 날씨를 따르는 동안에도 바꾼다
  const free = (key: string): ControlRow<S> => amb(key, {read: (s) => s.ambience.settings[key], locked: undefined, max: 2});
  const nature = h('div', {class: 'pr-env-head pr-audio-nature'});
  const now = h('div', {class: 'pr-env-head'}), space = h('div', {class: 'pr-env-head'});
  const el = h('div', {class: 'pr-env pr-audio'},
    section('소리', true,
      rows({command: 'audio.set', key: 'master', read: (s) => s.master, ungrouped: true}), none, list,
      h('div', {class: 'pr-fx-actions'}, button('소리 만들기', () => call('scene.create', {shape: 'sound', name: '소리'})),
        button('모두 재생', () => call('audio.play', {all: true})), button('모두 멈춤', () => call('audio.stop', {all: true})))),
    section('비·바람 바탕 소리', true, now, rows(
      amb('follow_weather', {read: (s) => s.ambience.settings.follow_weather, locked: undefined}), amb('gain', {read: (s) => s.ambience.settings.gain, locked: undefined}),
      amb('rain'), amb('snow'), amb('wind', {max: 40}), amb('gust'), amb('thunder', {max: 30}), amb('wet'))),
    section('물·불·폭발 소리', true, nature, rows(free('water_gain'), free('fire_gain'), free('explosion_gain'))),
    section('잔향과 공간', true, space, rows(
      env('reverb'), env('reverb_gain', {locked: (s) => s.env.settings.reverb === false ? '잔향을 켜야 쓴다' : null}),
      env('reflections'), env('occlusion'), env('doppler'), env('hrtf'), env('speed_of_sound', {max: 1000}))),
    section('부딪는 소리', false, rows(contact('enabled'), contact('gain'), contact('min_impulse', {max: 5}), contact('max_distance', {max: 300}), contact('ground'))));

  function refresh() {
    const info = call<{master: number; sources: S['sources']}>('audio.info'), ambience = call<S['ambience']>('audio.ambience.info');
    const e = call<S['env']>('audio.env.info'), c = call<S['contact']>('audio.contact.info');
    if (!info || !ambience || !e || !c) return;
    none.hidden = info.sources.length > 0;
    list.hidden = !info.sources.length;
    const want = info.sources.slice(0, 100);
    if (list.children.length !== want.length)
      list.replaceChildren(...want.map(() => {
        const b = h('button', {title: '누르면 고르고 재생하거나 멈춘다'}, h('span'), h('span'));
        b.addEventListener('click', () => {
          const ids = [Number(b.dataset.id)];
          call('selection.set', {ids});
          call(b.getAttribute('aria-pressed') === 'true' ? 'audio.stop' : 'audio.play', {ids});
          refresh();
        });
        return b;
      }));
    want.forEach((s, i) => {
      const b = list.children[i] as HTMLButtonElement;
      b.dataset.id = String(s.id);
      b.children[0].textContent = s.name;
      b.children[1].textContent = s.playing ? '재생 중' : '멈춤';
      b.setAttribute('aria-pressed', String(s.playing));
    });
    now.textContent = `${ambience.source === 'weather' ? '날씨를 따르는 중' : '손으로 정한 값'} · 듣는 자리에서 하늘이 ${Math.round(ambience.sky * 100)}% 열림${ambience.thunder_coming ? ` · 오는 천둥 ${ambience.thunder_coming}` : ''}`;
    const loud = [...ambience.sources].sort((a, b) => b.gain - a.gain).slice(0, 4);
    nature.textContent = loud.length ? loud.map((s) => `${s.name || KIND[s.kind]} (${KIND[s.kind]}) ${s.distance.toFixed(0)} m`).join(' · ') : '가까이에 흐르는 물이나 타는 불이 없음';
    space.textContent = `방 크기 ${e.room.toFixed(1)} m · 막힌 정도 ${Math.round(e.enclosure * 100)}% · 잔향 ${(e.rt60[1] ?? 0).toFixed(2)}초`;
    for (const b of boxes) b.update({master: info.master, sources: info.sources, ambience, env: e, contact: c});
  }
  // 재생 상태와 듣는 자리(카메라)는 씬을 고치지 않는다
  const timer = setInterval(() => {if (el.offsetParent) refresh();}, 500);
  refresh();
  return {el, refresh, dispose: () => {clearInterval(timer); boxes.forEach((b) => b.dispose());}};
}
