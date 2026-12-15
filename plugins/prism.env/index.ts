// prism.env: 환경광(IBL)과 하늘 돔.
// 장면의 반구광·방향광·안개에서 해석적 하늘을 만들고(밝기는 반구광과 같게 맞춘다), 바뀌었을 때만
// SH 조도 9계수와 팔면체 사전 필터 지도를 CPU에서 다시 굽는다. PrismMaterial이 이것으로 주변 디퓨즈·스펙큘러를 그린다.
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {buildForm, h} from '../../editor/forms.js';
import {envState, setEnvOptions, updateEnvironment} from '../../gfx/ibl/environment.js';
import {sampleAtlas} from '../../gfx/ibl/prefilter.js';
import {evalSH} from '../../gfx/ibl/sh.js';
import {createSkyDome, type SkyDome} from '../../gfx/ibl/sky-dome.js';
import {normalize, skyFromScene, type SkyParams, type Vec3} from '../../gfx/ibl/sky-model.js';
import {usesLegacyLights} from '../../gfx/prism-material.js';
import {hasThree} from '../../gfx/three-compat.js';

export const manifest: PluginManifest = {
  name: 'prism.env',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '환경광(IBL): 장면 광원에서 만든 해석적 하늘, SH 조도, 사전 필터 환경 지도, 하늘 돔',
  dependsOn: {},
  components: [],
  systems: [{name: 'env.update', phase: 'late', reads: [], writes: []}],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['env.get', 'env.set', 'env.rebuild', 'env.probe'],
  editorPanels: ['env.panel'],
  mcpTools: ['env_get', 'env_set', 'env_rebuild', 'env_probe'],
};

const vec3 = (title: string) => ({type: 'array' as const, title, items: {type: 'number' as const}, minItems: 3, maxItems: 3});
const setSchema = {
  type: 'object' as const, additionalProperties: false,
  properties: {
    on: {type: 'boolean' as const, title: '환경광 켜기'},
    intensity: {type: 'number' as const, minimum: 0, maximum: 8, title: '환경광 세기'},
    dome: {type: 'boolean' as const, title: '하늘 돔 그리기'},
    source: {type: 'string' as const, enum: ['scene', 'manual'], title: '하늘 출처', description: 'scene: 장면 광원에서 매 프레임 만든다. manual: 아래 값으로 고정.'},
    haloPower: {type: 'number' as const, minimum: 1, maximum: 256, title: '달무리 날카로움'},
    horizonSharpness: {type: 'number' as const, minimum: 0.05, maximum: 2, title: '지평선 띠 두께'},
    sunDir: vec3('해 방향(월드)'), zenith: vec3('천정 휘도'), horizon: vec3('지평선 휘도'), ground: vec3('땅 휘도'), halo: vec3('달무리 휘도'),
  },
};

type Options = {on: boolean; intensity: number; dome: boolean; source: 'scene' | 'manual'; manual: Partial<SkyParams>};

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const scene = ctx.host.scene as any, renderer = ctx.host.renderer as any;
    const q = typeof location !== 'undefined' ? new URLSearchParams(location.search) : new URLSearchParams();
    const opt: Options = {on: q.get('ibl') === '1', intensity: 1, dome: q.get('sky') === '1', source: 'scene', manual: {}};
    setEnvOptions({on: opt.on, intensity: opt.intensity});
    let dome: SkyDome | null = null, lastKey = '', base: SkyParams | null = null;

    // 장면 광원을 싸게 요약한 열쇠. 바뀔 때만 하늘을 다시 만든다(하늘 만들기는 조도 적분이 들어 있어 매 프레임 하기엔 아깝다).
    const lightKey = () => {
      let k = '';
      scene.traverse((o: any) => {
        if (!o.visible) return;
        if (o.isHemisphereLight) k += `h${o.color.getHexString()}${o.groundColor.getHexString()}${o.intensity.toFixed(3)}`;
        if (o.isDirectionalLight) k += `d${o.color.getHexString()}${o.intensity.toFixed(3)}${o.position.x.toFixed(1)},${o.position.y.toFixed(1)},${o.position.z.toFixed(1)}`;
      });
      const f = scene.fog?.color ?? (scene.background?.isColor ? scene.background : null);
      return k + (f ? f.getHexString() : '');
    };
    const currentSky = (): SkyParams | null => {
      if (!scene || !hasThree()) return null;
      const key = lightKey() + (usesLegacyLights(renderer) ? 'L' : '');
      if (key !== lastKey) {lastKey = key; base = skyFromScene(scene, usesLegacyLights(renderer) ? Math.PI : 1);}
      if (opt.source === 'scene' || !base) return base;
      const m = {...base, ...opt.manual};
      if (opt.manual.sunDir) m.sunDir = normalize(opt.manual.sunDir as Vec3);
      return m;
    };
    const tick = (force = false) => {
      if (!opt.on && !opt.dome) return;
      const sky = currentSky();
      updateEnvironment(sky, force);
      if (opt.dome && sky && scene) {
        if (!dome) {dome = createSkyDome(); scene.add(dome.mesh);}
        dome.update(sky, scene.fog?.color ?? null);
      }
      if (dome) dome.mesh.visible = opt.dome && !!sky;
    };
    ctx.addSystem({name: 'env.update', phase: 'late', run() {tick();}});

    const snapshot = () => {
      const e = envState();
      return {
        on: opt.on, intensity: opt.intensity, dome: opt.dome, source: opt.source, manual: opt.manual,
        sky: e.sky, builds: e.builds, buildMs: +e.buildMs.toFixed(2),
        irradianceUp: e.sky ? evalSH(e.sh, [0, 1, 0]).map(x => +x.toFixed(4)) : null,
        irradianceDown: e.sky ? evalSH(e.sh, [0, -1, 0]).map(x => +x.toFixed(4)) : null,
      };
    };
    const applyOptions = (o: Options) => {
      Object.assign(opt, {...o, manual: {...o.manual}});
      setEnvOptions({on: opt.on, intensity: opt.intensity});
      if (dome) dome.mesh.visible = opt.dome;
      tick(true);
    };

    ctx.addCommand({
      name: 'env.get', title: '환경광 상태', readonly: true, schema: emptyObject,
      description: '환경광이 켜졌는지, 세기, 하늘 돔, 하늘 값(선형 휘도), 굽기 횟수와 시간(ms), 위·아래 조도.',
      run: () => ({result: snapshot()}),
    });
    ctx.addCommand({
      name: 'env.set', title: '환경광 설정',
      description: '환경광 켜기·세기, 하늘 돔, 하늘 출처(scene 또는 manual)와 손으로 정한 하늘 값. 준 값만 바꾼다. 되돌릴 수 있다. 하늘 값을 주면 출처가 manual이 된다.',
      schema: setSchema, coalesce: () => 'env',
      run(input: any) {
        const prev: Options = {...opt, manual: {...opt.manual}};
        const next: Options = {...opt, manual: {...opt.manual}};
        for (const k of ['on', 'intensity', 'dome', 'source'] as const) if (input[k] !== undefined) (next as any)[k] = input[k];
        const skyKeys = ['haloPower', 'horizonSharpness', 'sunDir', 'zenith', 'horizon', 'ground', 'halo'] as const;
        let manual = false;
        for (const k of skyKeys) if (input[k] !== undefined) {(next.manual as any)[k] = input[k]; manual = true;}
        if (manual && input.source === undefined) next.source = 'manual';
        applyOptions(next);
        return {result: snapshot(), undo: () => applyOptions(prev)};
      },
    });
    ctx.addCommand({
      name: 'env.rebuild', title: '환경광 다시 굽기', readonly: true, schema: emptyObject,
      description: '하늘이 같아도 SH와 사전 필터 지도를 다시 굽는다. 굽는 시간을 재는 데 쓴다.',
      run() {
        lastKey = '';
        const was = opt.on;
        if (!was && !opt.dome) {opt.on = true; tick(true); opt.on = false;} else tick(true);
        return {result: {buildMs: +envState().buildMs.toFixed(2), builds: envState().builds}};
      },
    });
    ctx.addCommand({
      name: 'env.probe', title: '환경광 한 방향 읽기', readonly: true,
      description: '방향 하나에서 SH 조도(디퓨즈용)와 거칠기별 사전 필터 휘도(스펙큘러용)를 읽는다. 환경광이 한 번도 구워지지 않았으면 null.',
      schema: {type: 'object', additionalProperties: false, required: ['dir'], properties: {
        dir: vec3('방향(월드)'), roughness: {type: 'number', minimum: 0, maximum: 1, title: '거칠기'},
      }},
      run({dir, roughness = 0}: {dir: Vec3; roughness?: number}) {
        const e = envState();
        if (!e.atlas) return {result: null};
        const d = normalize(dir);
        return {result: {irradiance: evalSH(e.sh, d), radiance: sampleAtlas(e.atlas, d, roughness)}};
      },
    });

    ctx.addPanel({id: 'env.panel', title: '환경광', mount(el, api) {
      const props = {on: setSchema.properties.on, intensity: setSchema.properties.intensity, dome: setSchema.properties.dome,
        source: setSchema.properties.source, haloPower: setSchema.properties.haloPower, horizonSharpness: setSchema.properties.horizonSharpness};
      const s = snapshot();
      const form = buildForm({type: 'object', properties: props},
        {on: s.on, intensity: s.intensity, dome: s.dome, source: s.source, haloPower: s.sky?.haloPower ?? 8, horizonSharpness: s.sky?.horizonSharpness ?? 0.45},
        v => api.execute('env.set', v));
      const info = h('pre', {class: 'prism-pre'});
      const show = () => {const x = snapshot(); info.textContent = `굽기 ${x.builds}번, 마지막 ${x.buildMs} ms\n위 조도 ${x.irradianceUp?.join(', ') ?? '-'}\n아래 조도 ${x.irradianceDown?.join(', ') ?? '-'}`;};
      const again = h('button', {}, '다시 굽기');
      again.onclick = () => {api.execute('env.rebuild', {}); show();};
      show();
      el.append(form.el, again, info);
    }});
  },
});
