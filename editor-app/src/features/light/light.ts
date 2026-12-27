// 그리기 패널: 그리기 방식·품질 단추, 레이트레이싱·경로 추적, 노출과 색, 그림자, 반사, 렌즈, 도시 가로등, 프로브 GI.
// render.mode·render.quality·render.settings·probe.bake 명령을 부른다(MCP와 같은 명령). 하늘·구름·안개·비는 환경 패널에 있다.
import {caller, controlRows, enumLabels, h, section, type ControlBox, type ControlRow, type CustomPanel, type FieldSchema, type PanelContext} from '@prism/editor';

interface Mode {mode: string; active: string; quality: string; reason?: string}
interface Info {
  settings: Record<string, unknown>;
  rt?: {active?: boolean; hardware?: boolean; hardware_supported?: boolean; triangles?: number; bytes?: number; path_trace?: boolean; path_samples?: number};
  probes?: {total?: number; baked?: number; volumes?: number; ready?: boolean};
}
type S = Info & {mode: Mode};

const row = (key: string, more: Partial<ControlRow<S>> = {}): ControlRow<S> => ({command: 'render.settings', key, read: (s) => s.settings[key], ...more});
const on = (key: string) => (s: S) => s.settings[key] === true;
const auto = on('auto_exposure');
const QUALITY = [['low', '낮음'], ['medium', '보통'], ['high', '높음'], ['web', '웹']];

export function renderPanel(ctx: PanelContext): CustomPanel {
  const call = caller(ctx);
  const boxes: ControlBox<S>[] = [];
  const rows = (...list: ControlRow<S>[]) => {
    const b = controlRows(ctx, list);
    boxes.push(b);
    return b.el;
  };
  const choices = (label: string, list: [string, string][], run: (v: string) => void) => {
    const el = h('div', {class: 'pr-env-presets'});
    el.setAttribute('role', 'group');
    el.setAttribute('aria-label', label);
    for (const [v, name] of list) {
      const b = h('button', {}, name);
      b.dataset.value = v;
      b.addEventListener('click', () => {run(v); refresh();});
      el.append(b);
    }
    return {el, set: (v: string) => el.querySelectorAll('button').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.value === v)))};
  };
  const schema = (ctx.engine()?.list().find((c) => c.name === 'render.mode')?.schema as {properties?: {mode?: FieldSchema}} | undefined)?.properties?.mode ?? {};
  const names = enumLabels(schema);
  const mode = choices('그리기 방식', (schema.enum ?? []).map((v, i) => [String(v), names[i]]), (v) => call('render.mode', {mode: v}));
  const quality = choices('품질', QUALITY as [string, string][], (v) => call('render.quality', {profile: v}));
  const why = h('div', {class: 'pr-empty'});
  const rt = h('div', {class: 'pr-empty'});
  const probes = h('span', {class: 'pr-env-sky'});
  const bake = h('button', {}, '다시 굽기');
  bake.addEventListener('click', () => {call('probe.bake'); refresh();});
  const make = h('button', {}, '프로브 볼륨 만들기');
  make.addEventListener('click', () => call('scene.create', {shape: 'probe_volume', name: '프로브 볼륨'}));

  const tracing = (s: S) => s.mode.mode !== 'raster', path = (s: S) => s.mode.mode === 'path_tracing', rays = (s: S) => s.mode.mode === 'raytracing';
  const el = h('div', {class: 'pr-env pr-render'},
    section('그리기 방식', true, mode.el, why, rt, rows(
      row('rt_hardware', {show: tracing}), row('path_bounces', {show: path}), row('path_denoise', {show: path}), row('path_mirror_bounces', {show: path}),
      row('rt_reflections', {show: rays}), row('rt_reflection_bounces', {show: rays, locked: (s) => s.settings.rt_reflections ? null : '레이트레이싱 반사를 켜야 쓴다'}),
      row('rt_reflection_roughness', {show: rays}), row('rt_ao', {show: rays}), row('rt_ao_radius', {show: rays, max: 10}), row('rt_ao_rays', {show: rays}),
      row('rt_gi_resolution', {show: rays}), row('rt_gi_history', {show: rays}), row('rt_sun_angle', {show: tracing, max: 5}))),
    section('품질', true, quality.el, rows(row('taa'), row('fxaa'))),
    section('노출과 색', true, rows(
      row('exposure_ev', {min: -5, max: 5}), row('auto_exposure'), row('auto_key', {show: auto}), row('auto_min_ev', {show: auto}), row('auto_max_ev', {show: auto}),
      row('tonemap'), row('bloom'), row('bloom_radius'), row('grade_contrast'), row('grade_saturation'), row('grade_temperature'), row('vignette'))),
    section('해와 그림자', true, rows(
      row('sun_intensity', {max: 20}), row('sun_size'), row('env_intensity', {max: 4}), row('sun_shadows'), row('shadow_strength'), row('shadow_distance', {max: 1000}),
      row('shadow_resolution'), row('shadow_cascades'), row('local_shadows'))),
    section('도시 가로등', false, rows(row('street_lights'), row('street_light_lm', {max: 40000}), row('street_light_kelvin', {max: 10000}))),
    section('반사', false, rows(row('ssr'), row('ssr_roughness'), row('ssr_steps'), row('planar_reflections'), row('planar_resolution'))),
    section('프로브 GI', false, h('div', {class: 'pr-env-head'}, probes), h('div', {class: 'pr-fx-actions'}, make, bake), rows(row('rt_gi'))),
    section('렌즈', false, rows(row('lens_flare'), row('lens_starburst'), row('lens_blades'), row('lens_dirt'), row('chromatic_aberration'), row('lens_rain'), row('heat_haze'), row('camera_shake'))),
    section('보기와 하늘', false, rows(row('view'), row('path'), row('sky_mode'),
      row('atmo_rayleigh', {show: (s) => s.settings.sky_mode === 'physical'}), row('atmo_mie', {show: (s) => s.settings.sky_mode === 'physical'}),
      row('atmo_aerial', {show: (s) => s.settings.sky_mode === 'physical'}),
      row('sky_image', {show: (s) => s.settings.sky_mode === 'image'}), row('sky_image_intensity', {show: (s) => s.settings.sky_mode === 'image', max: 10}),
      row('sky_image_rotation', {show: (s) => s.settings.sky_mode === 'image'}))));

  let live = false;
  function refresh() {
    const info = call<Info>('render.info'), m = call<Mode>('render.mode');
    if (!info || !m) return;
    const s: S = {...info, mode: m};
    mode.set(m.mode);
    quality.set(m.quality);
    why.textContent = m.active === m.mode ? '' : `지금은 ${names[(schema.enum ?? []).indexOf(m.active)] ?? m.active}로 그린다: ${m.reason ?? '품질 단계나 그리기 경로가 막음'}`;
    why.hidden = !why.textContent;
    const r = info.rt ?? {};
    rt.textContent = !r.active ? '' : `삼각형 ${(r.triangles ?? 0).toLocaleString()}개 · ${((r.bytes ?? 0) / 1048576).toFixed(1)} MB · ${r.hardware ? '하드웨어 광선' : r.hardware_supported ? '소프트웨어 광선 (하드웨어 끔)' : '소프트웨어 광선 (장치가 하드웨어를 받지 않음)'}${r.path_trace ? ` · 쌓은 표본 ${r.path_samples ?? 0}` : ''}`;
    rt.hidden = !rt.textContent;
    const p = info.probes ?? {}, total = p.total ?? 0, baked = p.baked ?? 0;
    probes.textContent = !p.volumes ? '프로브 볼륨이 없어 하늘 환경광만 쓴다' : baked < total ? `굽는 중 ${baked} / ${total}` : `프로브 ${total}개 구움`;
    bake.disabled = !p.volumes;
    live = !!r.path_trace || (!!p.volumes && baked < total);
    for (const b of boxes) b.update(s);
  }
  // 경로 추적 표본과 프로브 굽기는 씬을 고치지 않고 나아간다
  const timer = setInterval(() => {if (live && el.offsetParent) refresh();}, 500);
  refresh();
  return {el, refresh, dispose: () => {clearInterval(timer); boxes.forEach((b) => b.dispose());}};
}
