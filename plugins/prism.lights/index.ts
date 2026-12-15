// prism.lights: 밤 조명(점광원 수백~천 개). 빛나는 메시에서 뽑거나 손으로 더하고, 월드 격자로 PrismMaterial에 넘긴다.
// 밤 배율은 자동이면 안개(하늘) 밝기에서 정한다: 낮이면 0, 해질녘 조금, 밤이면 1.
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {buildForm, h} from '../../editor/forms.js';
import {lightsFromGlow} from '../../gfx/lights/from-glow.js';
import {MAX_LIGHTS, type PointLight} from '../../gfx/lights/light-grid.js';
import {lightsState, resetLights, setLights, setLightScale} from '../../gfx/lights/lights-state.js';

export const manifest: PluginManifest = {
  name: 'prism.lights',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '밤 조명: 월드 격자로 묶은 점광원 수백~천 개(가로등, 창문), 빛나는 메시에서 자동 배치, 시간대 따라 켜기',
  dependsOn: {},
  components: [],
  systems: [{name: 'lights.update', phase: 'late', reads: [], writes: []}],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['lights.status', 'lights.list', 'lights.add', 'lights.clear', 'lights.fromGlow', 'lights.setNight'],
  editorPanels: ['lights.panel'],
  mcpTools: ['lights_status', 'lights_list', 'lights_add', 'lights_clear', 'lights_fromGlow', 'lights_setNight'],
};

const vec3 = (title: string) => ({type: 'array' as const, title, items: {type: 'number' as const}, minItems: 3, maxItems: 3});
const glowSchema = {
  type: 'object' as const, additionalProperties: false, properties: {
    intensity: {type: 'number' as const, minimum: 0, maximum: 100, title: '세기(색에 곱함)'},
    radius: {type: 'number' as const, minimum: 1, maximum: 200, title: '반경(m)'},
    bucket: {type: 'number' as const, minimum: 0.5, maximum: 50, title: '묶음 칸 크기(m)'},
    maxLights: {type: 'integer' as const, minimum: 1, maximum: MAX_LIGHTS, title: '최대 광원 수'},
  },
};

/** 하늘·안개 밝기에서 밤 배율: 밝으면 0, 어두우면 1. */
export function autoNightScale(fogLuminance: number): number {
  const t = Math.min(1, Math.max(0, (fogLuminance - 0.08) / 0.67));
  return 1 - t * t * (3 - 2 * t);
}

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const scene = ctx.host.scene as any;
    resetLights();
    let mode: 'auto' | 'manual' = 'auto', manual = 1;
    let boot = typeof location !== 'undefined' && new URLSearchParams(location.search).get('lights') === 'glow';

    const autoScale = () => {
      const c = scene?.fog?.color ?? (scene?.background?.isColor ? scene.background : null);
      return c ? autoNightScale(0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b) : 1;
    };
    ctx.addSystem({name: 'lights.update', phase: 'late', run() {
      if (boot && scene) {boot = false; setLights(lightsFromGlow(scene));}
      setLightScale(mode === 'auto' ? autoScale() : manual);
    }});

    const status = () => {
      const s = lightsState();
      return {count: s.grid.count, grid: {nx: s.grid.nx, nz: s.grid.nz, cell: +s.grid.cell.toFixed(2)}, dropped: s.grid.dropped,
        night: {mode, scale: +s.scale.toFixed(3)}, buildMs: +s.buildMs.toFixed(2)};
    };
    const replace = (next: PointLight[], cell?: number) => {
      const prev = lightsState().lights.map(l => ({...l})), prevCell = lightsState().cell;
      setLights(next, cell);
      return () => setLights(prev, prevCell);
    };

    ctx.addCommand({
      name: 'lights.status', title: '밤 조명 상태', readonly: true, schema: emptyObject,
      description: '광원 수, 격자 크기, 칸이 넘쳐 빠진 수, 밤 배율(자동이면 하늘 밝기에서), 격자 만드는 시간(ms).',
      run: () => ({result: status()}),
    });
    ctx.addCommand({
      name: 'lights.list', title: '밤 조명 목록', readonly: true,
      description: '광원 목록(위치, 색×세기, 반경). offset부터 limit개.',
      schema: {type: 'object', additionalProperties: false, properties: {offset: {type: 'integer', minimum: 0}, limit: {type: 'integer', minimum: 1, maximum: 500}}},
      run: ({offset = 0, limit = 50}: {offset?: number; limit?: number}) => ({result: {total: lightsState().lights.length, lights: lightsState().lights.slice(offset, offset + limit)}}),
    });
    ctx.addCommand({
      name: 'lights.add', title: '점광원 더하기',
      description: `점광원 하나를 더한다. 최대 ${MAX_LIGHTS}개. 되돌릴 수 있다.`,
      schema: {type: 'object', additionalProperties: false, required: ['position'], properties: {
        position: vec3('위치(월드)'), color: vec3('색(선형)'), intensity: {type: 'number', minimum: 0, maximum: 1000, title: '세기'},
        radius: {type: 'number', minimum: 0.5, maximum: 200, title: '반경(m)'},
      }},
      run({position, color = [1, 0.8, 0.55], intensity = 2, radius = 14}: {position: [number, number, number]; color?: number[]; intensity?: number; radius?: number}) {
        const list = lightsState().lights;
        if (list.length >= MAX_LIGHTS) throw new Error(`광원은 ${MAX_LIGHTS}개까지다`);
        const undo = replace([...list, {position, color: color.map(c => c * intensity) as [number, number, number], radius}]);
        return {result: status(), undo};
      },
    });
    ctx.addCommand({
      name: 'lights.clear', title: '밤 조명 모두 지우기', schema: emptyObject,
      description: '광원을 모두 지운다. 되돌릴 수 있다.',
      run() {const undo = replace([]); return {result: status(), undo};},
    });
    ctx.addCommand({
      name: 'lights.fromGlow', title: '빛나는 메시에서 광원 뽑기', schema: glowSchema,
      description: '장면의 빛나는 정점색 메시(가로등 머리, 창문, 네온)를 칸으로 묶어 칸마다 광원 하나를 둔다. 지금 목록을 바꾼다. 되돌릴 수 있다.',
      run(opts: {intensity?: number; radius?: number; bucket?: number; maxLights?: number}) {
        if (!scene) throw new Error('게임이 host.scene을 넘기지 않았다');
        const undo = replace(lightsFromGlow(scene, opts));
        return {result: status(), undo};
      },
    });
    ctx.addCommand({
      name: 'lights.setNight', title: '밤 배율',
      description: 'auto: 하늘·안개 밝기에서 정한다(낮 0, 밤 1). manual: scale로 고정. 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['mode'], properties: {
        mode: {type: 'string', enum: ['auto', 'manual'], title: '방식'}, scale: {type: 'number', minimum: 0, maximum: 10, title: '배율(manual)'},
      }},
      coalesce: () => 'night',
      run({mode: m, scale}: {mode: 'auto' | 'manual'; scale?: number}) {
        const prev = {mode, manual};
        mode = m;
        if (scale !== undefined) manual = scale;
        setLightScale(mode === 'auto' ? autoScale() : manual);
        return {result: status(), undo: () => {mode = prev.mode; manual = prev.manual; setLightScale(mode === 'auto' ? autoScale() : manual);}};
      },
    });

    ctx.addPanel({id: 'lights.panel', title: '밤 조명', mount(el, api) {
      const info = h('pre', {class: 'prism-pre'});
      const show = () => {info.textContent = JSON.stringify(status(), null, 1);};
      const glow = buildForm(glowSchema, {intensity: 2, radius: 14, bucket: 3, maxLights: MAX_LIGHTS});
      const pull = h('button', {}, '빛나는 메시에서 뽑기');
      pull.onclick = () => {api.execute('lights.fromGlow', glow.value()); show();};
      const clear = h('button', {}, '모두 지우기');
      clear.onclick = () => {api.execute('lights.clear', {}); show();};
      const night = buildForm({type: 'object', properties: {mode: {type: 'string', enum: ['auto', 'manual'], title: '밤 배율'}, scale: {type: 'number', minimum: 0, maximum: 10, title: '배율'}}},
        {mode, scale: manual}, v => {api.execute('lights.setNight', v); show();});
      show();
      el.append(glow.el, pull, clear, night.el, info);
    }});
  },
});
