// prism.render: 렌더 경로 하나를 고르면 그에 맞는 효과를 한꺼번에 켜고 끈다.
// classic은 예전 화면(three 재질, 엔진 후처리 없음), pbr은 엔진 BRDF·HDR 후처리·환경광·하늘 돔을 쓰고,
// 품질 프로필(desktop, mobile, power)에 따라 무거운 것(TAA 등)을 덜어낸다.
// 각 효과는 그 기능 플러그인의 명령으로 바꾼다(플러그인끼리 import하지 않는다). 묶음 전체가 되돌리기 한 번에 돌아간다.
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {h} from '../../editor/forms.js';
import {onQualityChange, Q, type Profile} from '../../gfx/quality.js';

export const manifest: PluginManifest = {
  name: 'prism.render',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '렌더 경로(classic, pbr)와 품질 프로필별 효과 묶음',
  dependsOn: {'prism.gfx': '^0.1.0', 'prism.material': '^0.1.0', 'prism.env': '^0.1.0', 'prism.lights': '^0.1.0', 'prism.shadows': '^0.1.0'},
  components: [],
  systems: [{name: 'render.boot', phase: 'late', reads: [], writes: []}],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['render.getPath', 'render.setPath'],
  editorPanels: ['render.path'],
  mcpTools: ['render_getPath', 'render_setPath'],
};

export const RENDER_PATHS = ['classic', 'pbr'] as const;
export type RenderPath = typeof RENDER_PATHS[number];

export interface Tier {
  hdr: boolean; prismMaterial: boolean; ibl: boolean; sky: boolean; taa: boolean; fxaa: boolean;
  /** 밤 조명(빛나는 메시에서 뽑은 점광원) 최대 수. 0이면 끈다 */
  nightLights: number;
  /** 캐스케이드 그림자(켜면 three 그림자 지도는 끈다). null이면 three 그림자 */
  csm: {cascades: number; size: number; maxDistance: number} | null;
}

/**
 * 경로와 프로필에서 효과 묶음. power(저전력)는 pbr을 골라도 classic과 같다(예산 27ms를 못 지킨다).
 * 하늘 돔은 아직 낮 하늘이 희게 나와서 묶음에서 뺐다(3단계 하늘 모델에서 다시 넣는다). 따로 켜려면 env.set {dome: true}.
 */
export function tierFor(path: RenderPath, profile: Profile): Tier {
  if (path === 'classic' || profile === 'power') return {hdr: false, prismMaterial: false, ibl: false, sky: false, taa: false, fxaa: true, nightLights: 0, csm: null};
  if (profile === 'mobile') return {hdr: true, prismMaterial: true, ibl: true, sky: false, taa: false, fxaa: true, nightLights: 256, csm: {cascades: 2, size: 1024, maxDistance: 120}};
  return {hdr: true, prismMaterial: true, ibl: true, sky: false, taa: true, fxaa: false, nightLights: 1024, csm: {cascades: 4, size: 2048, maxDistance: 250}};
}

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const q = typeof location !== 'undefined' ? new URLSearchParams(location.search) : new URLSearchParams();
    let path: RenderPath = q.get('path') === 'pbr' ? 'pbr' : 'classic';
    let applied: {path: RenderPath; profile: Profile} | null = null;

    const apply = (p: RenderPath) => {
      const t = tierFor(p, Q.profile);
      const run = (name: string, input: unknown) => {
        const r = ctx.execute(name, input);
        if (!r.ok) throw new Error(`${name}: ${r.error}`);
      };
      run('gfx.setEffects', {hdr: t.hdr, shadows: !t.csm});
      run('shadows.set', t.csm ? {on: true, ...t.csm} : {on: false});
      run('gfx.setPost', {taa: t.taa, fxaa: t.fxaa});
      run('material.apply', {on: t.prismMaterial});
      run('env.set', {on: t.ibl, dome: t.sky});
      if (t.nightLights > 0) run('lights.fromGlow', {maxLights: t.nightLights});
      else run('lights.clear', {});
      path = p;
      applied = {path: p, profile: Q.profile};
      return t;
    };

    // ?path=pbr이면 장면이 다 만들어진 첫 프레임에 켠다. 이후 품질 프로필이 바뀌면 같은 경로로 다시 맞춘다.
    let boot = path !== 'classic';
    ctx.addSystem({name: 'render.boot', phase: 'late', run() {
      if (!boot) return;
      boot = false;
      try {apply(path);} catch (e) {ctx.log(String(e));}
    }});
    const off = onQualityChange(quality => {
      if (applied && applied.path !== 'classic' && applied.profile !== quality.profile) {
        try {apply(applied.path);} catch (e) {ctx.log(String(e));}
      }
    });

    const status = () => ({path, profile: Q.profile, tier: tierFor(path, Q.profile), applied: !!applied});
    ctx.addCommand({
      name: 'render.getPath', title: '렌더 경로 보기', readonly: true, schema: emptyObject,
      description: '지금 렌더 경로(classic, pbr), 품질 프로필, 그 조합으로 켜지는 효과.',
      run: () => ({result: status()}),
    });
    ctx.addCommand({
      name: 'render.setPath', title: '렌더 경로 바꾸기',
      description: 'classic: 예전 화면. pbr: 엔진 BRDF 재질, HDR 후처리, 환경광, 밤 조명, 캐스케이드 그림자, (desktop이면) TAA. 품질 프로필이 power면 pbr도 classic처럼 가볍게 돈다. 되돌리기 한 번에 묶음 전체가 돌아간다.',
      schema: {type: 'object', additionalProperties: false, required: ['path'], properties: {path: {type: 'string', enum: [...RENDER_PATHS], title: '경로'}}},
      run({path: next}: {path: RenderPath}) {
        const prevPath = path, prevApplied = applied;
        apply(next);
        // 안에서 부른 명령들의 되돌리기는 커널이 이 명령에 묶는다. 여기서는 경로 이름만 돌린다.
        return {result: status(), undo: () => {path = prevPath; applied = prevApplied;}};
      },
    });

    ctx.addPanel({id: 'render.path', title: '렌더 경로', mount(el, api) {
      const pick = h('select', {}) as HTMLSelectElement;
      for (const p of RENDER_PATHS) pick.append(h('option', {value: p}, p));
      pick.value = path;
      const info = h('pre', {class: 'prism-pre'});
      const show = () => {info.textContent = JSON.stringify(status(), null, 1);};
      pick.onchange = () => {api.execute('render.setPath', {path: pick.value}); show();};
      show();
      el.append(h('div', {}, '경로 '), pick, info);
    }});
    return () => {off();};
  },
});
