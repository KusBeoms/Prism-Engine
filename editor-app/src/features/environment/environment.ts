// 환경 패널: 시간 막대, 날씨 미리 설정 단추, 바람, 구름·안개·비와 눈·밤하늘 칸.
// 모두 time.set·weather.set·weather.preset·wind.set·render.settings 명령을 부른다(MCP와 같은 명령, 같은 되돌리기 기록).
// 날씨를 켜면 날씨가 구름 모양을 정하므로(engine/src/gfx/environment.cpp apply_environment), 그동안 안 먹는 칸은 잠그고 까닭을 보인다.
import {caller, controlRows, groupedRange, h, section, type ControlBox, type ControlRow, type CustomPanel, type PanelContext} from '@prism/editor';

type Falling = 'none' | 'rain' | 'sleet' | 'snow';
const FALLING: Record<Falling, string> = {none: '내리지 않음', rain: '비', sleet: '진눈깨비', snow: '눈'};

interface Env {
  time: {clock: boolean; running: boolean; time_scale: number; date: string; now: {date: string; hour: number};
    sun: {elevation: number}; moon: {elevation: number; illumination: number}; night: boolean} & Record<string, unknown>;
  weather: {enabled: boolean; preset: string; state: Record<string, unknown>; current: Record<string, unknown>; falling: Falling; changing: boolean; seconds_left: number};
  wind: Record<string, unknown>;
  render: Record<string, unknown>;
}

/** 13.5 → "13:30" */
export function clockText(hour: number): string {
  const m = Math.min(1439, Math.max(0, Math.round(hour * 60)));
  return `${String(Math.floor(m / 60)).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`;
}

const time = (key: string, more: Partial<ControlRow<Env>> = {}): ControlRow<Env> => ({command: 'time.set', key, read: (s) => s.time[key], ...more});
const weather = (key: string, more: Partial<ControlRow<Env>> = {}): ControlRow<Env> => ({command: 'weather.set', key, read: (s) => s.weather.state[key], ...more});
// 쌓이는 값은 목표가 아니라 지금 쌓인 만큼을 보인다
const piled = (key: string): ControlRow<Env> => weather(key, {read: (s) => (s.weather.enabled ? s.weather.current : s.weather.state)[key]});
const wind = (key: string, more: Partial<ControlRow<Env>> = {}): ControlRow<Env> => ({command: 'wind.set', key, read: (s) => s.wind[key], ...more});
const look = (key: string, more: Partial<ControlRow<Env>> = {}): ControlRow<Env> => ({command: 'render.settings', key, read: (s) => s.render[key], ...more});
const byWeather = (s: Env) => s.weather.enabled ? '날씨가 정한다. 날씨를 끄면 손으로 바꿀 수 있다' : null;
const weatherOff = (s: Env) => !s.weather.enabled;
const weatherOn = (s: Env) => s.weather.enabled;

const SPEEDS: [number, string][] = [[1, '실제 빠르기'], [60, '1초에 1분'], [600, '1초에 10분'], [3600, '1초에 1시간']];

export function environmentPanel(ctx: PanelContext): CustomPanel {
  const call = caller(ctx);
  const boxes: ControlBox<Env>[] = [];
  const rows = (...list: ControlRow<Env>[]) => {
    const b = controlRows(ctx, list);
    boxes.push(b);
    return b.el;
  };

  // 시간
  const clock = h('output', {class: 'pr-env-clock'});
  const sky = h('span', {class: 'pr-env-sky'});
  const bar = groupedRange(ctx, '시각', {min: 0, max: 1439, step: 1}, (m) => {
    clock.textContent = clockText(m / 60);
    call('time.set', {hour: m / 60});
  });
  bar.el.classList.add('pr-env-time');
  const run = h('button', {class: 'pr-env-run'});
  run.addEventListener('click', () => call('time.set', {clock: true, running: run.getAttribute('aria-pressed') !== 'true'}));
  const speed = h('select', {className: 'pr-input', title: '시간 빠르기'});
  speed.setAttribute('aria-label', '시간 빠르기');
  speed.addEventListener('change', () => call('time.set', {time_scale: Number(speed.value)}));
  const date = h('input', {type: 'date', className: 'pr-input', title: '날짜'});
  date.setAttribute('aria-label', '날짜');
  date.addEventListener('change', () => {if (date.value) call('time.set', {date: date.value});});
  const timeBox = section('시간', true,
    h('div', {class: 'pr-env-head'}, clock, sky), h('div', {class: 'pr-env-bar'}, bar.el),
    h('div', {class: 'pr-env-line'}, run, speed, date),
    rows(time('clock', {label: '시각으로 해 움직이기'}),
      look('sun_elevation', {show: (s) => !s.time.clock}), look('sun_azimuth', {show: (s) => !s.time.clock}),
      time('auto_street_lights'), time('latitude'), time('longitude'), time('utc_offset'), time('north_azimuth')));

  // 날씨
  const presets = h('div', {class: 'pr-env-presets'});
  presets.setAttribute('role', 'group');
  presets.setAttribute('aria-label', '날씨 미리 설정');
  const seconds = h('input', {type: 'number', className: 'pr-input', min: '0', max: '3600', value: '10'});
  seconds.setAttribute('aria-label', '바뀌는 시간(초)');
  seconds.addEventListener('keydown', (e) => e.stopPropagation());
  const change = h('span', {class: 'pr-env-change'});
  for (const p of call<{presets: {name: string; title: string}[]}>('weather.presets')?.presets ?? []) {
    const b = h('button', {}, p.title);
    b.dataset.preset = p.name;
    b.addEventListener('click', () => call('weather.preset', {name: p.name, seconds: Math.min(3600, Math.max(0, Number(seconds.value) || 0))}));
    presets.append(b);
  }
  const strike = h('button', {title: '보는 쪽에 번개를 한 번 친다'}, '번개 치기');
  strike.dataset.action = 'strike';
  strike.addEventListener('click', () => call('weather.strike', {}));
  const weatherBox = section('날씨', true,
    rows({command: 'weather.set', key: 'enabled', label: '날씨 켜기', read: (s) => s.weather.enabled}),
    presets,
    h('div', {class: 'pr-field-row'}, h('span', {class: 'pr-label'}, '바뀌는 시간(초)'), h('div', {class: 'pr-cell pr-env-seconds'}, seconds, change)),
    rows(weather('humidity'), weather('lightning_rate', {max: 30}), weather('dust'), look('lightning_bolts')),
    h('div', {class: 'pr-env-line'}, strike));

  // 비인지 눈인지는 고르지 않는다: 기온이 정한 것을 보여 준다
  const falling = h('div', {class: 'pr-env-falling', title: '2°C 위는 비, -1°C 아래는 눈, 그 사이는 진눈깨비'});

  const el = h('div', {class: 'pr-env'}, timeBox, weatherBox,
    section('바람', true, rows(wind('speed', {max: 40}), wind('direction', {min: 0}), wind('gust'), look('vegetation_wind'))),
    section('구름', true, rows(
      weather('cloud_cover', {show: weatherOn}), weather('cloud_type', {show: weatherOn}),
      look('clouds', {show: weatherOff}), look('cloud_cover', {show: weatherOff}), look('cloud_type', {show: weatherOff}),
      look('cloud_volumetric'), look('cloud_shadow'), look('cloud_density', {locked: byWeather}), look('cloud_height', {max: 10000, locked: byWeather}),
      look('cloud_thickness', {max: 8000, locked: byWeather}), look('cloud_scale', {max: 10, locked: byWeather}), look('cloud_detail', {locked: byWeather}))),
    section('안개', false, rows(
      weather('fog', {show: weatherOn, label: '날씨 안개'}),
      look('fog'), look('fog_distance_density', {max: 5}), look('fog_height_density', {max: 50}), look('fog_height', {min: -50, max: 200}),
      look('fog_height_falloff', {max: 500}), look('fog_color'), look('fog_volumetric'), look('fog_sun_scatter'), look('fog_lights'),
      look('fog_noise'))),
    section('강수', true, rows(
      weather('precipitation', {show: weatherOn, label: '강수 세기'}), look('rain', {show: weatherOff, label: '강수 세기'}),
      weather('temperature', {min: -30, max: 45, label: '기온(°C)'})),
    falling,
    rows(
      piled('wetness'), piled('puddles'), piled('snow_cover'), look('snow_depth', {max: 0.5}),
      look('rain_streaks'), look('rain_cover'), look('rain_splashes'), look('puddle_size', {max: 20}), look('lens_rain'), look('particle_collision'), look('smoke_shadows'),
      weather('precip_kind', {show: weatherOn, label: '연출용으로 못 박기'}), look('precip_kind', {show: weatherOff, label: '연출용으로 못 박기'}))),
    section('밤하늘', false, rows(
      look('moon_size'), look('stars'), look('planets'), look('star_brightness'), look('milky_way'), look('light_pollution'), look('aurora'), look('rainbow'), look('night_key'))));

  let state: Env | null = null;
  const refresh = () => {
    const t = call<Env['time']>('time.get'), w = call<Env['weather']>('weather.get'), v = call<Env['wind']>('wind.get');
    const r = call<{settings: Record<string, unknown>}>('render.info');
    if (!t || !w || !v || !r) return;
    state = {time: t, weather: w, wind: v, render: r.settings};
    bar.set(Math.round(t.now.hour * 60));
    clock.textContent = clockText(t.now.hour);
    sky.textContent = !t.clock ? '해 자리를 손으로 정함' : t.night ? `밤 · 달 ${Math.round(t.moon.illumination * 100)}%` : `해 높이 ${Math.round(t.sun.elevation)}°`;
    const running = t.clock && t.running;
    run.textContent = running ? '시간 멈추기' : '시간 흐르기';
    run.setAttribute('aria-pressed', String(running));
    const speeds = SPEEDS.some(([s]) => s === t.time_scale) ? SPEEDS : [...SPEEDS, [t.time_scale, `1초에 ${t.time_scale}초`] as [number, string]];
    if (speed.options.length !== speeds.length || speed.value !== String(t.time_scale))
      speed.replaceChildren(...speeds.map(([s, name]) => h('option', {value: String(s), textContent: name, selected: s === t.time_scale})));
    if (document.activeElement !== date) date.value = t.now.date;
    for (const b of presets.querySelectorAll('button')) b.setAttribute('aria-pressed', String(w.enabled && b.dataset.preset === w.preset));
    change.textContent = w.changing ? `바뀌는 중, ${Math.ceil(w.seconds_left)}초 남음` : '';
    falling.textContent = `지금 내리는 것: ${FALLING[w.falling]}`;
    for (const b of boxes) b.update(state);
  };
  // 흐르는 시각과 바뀌는 날씨는 씬을 고치지 않아 토픽이 오지 않는다: 창이 보이고 움직이는 것이 있을 때만 다시 읽는다
  const timer = setInterval(() => {
    if (state && el.offsetParent && ((state.time.clock && state.time.running) || state.weather.enabled)) refresh();
  }, 500);
  refresh();
  return {el, refresh, dispose: () => {clearInterval(timer); bar.end(); boxes.forEach((b) => b.dispose());}};
}
