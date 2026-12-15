// prism.material: 엔진 BRDF로 그리는 PrismMaterial과 팔레트 재질 표.
// 장면의 정점색 Lambert 재질을 PrismMaterial로 바꾸고(material.apply), 팔레트 색마다 거칠기·금속도·반사율·발광을 고친다(material.set).
// 디버그 보기(기반색, 법선, 거칠기, 금속도, 디퓨즈만, 스펙큘러만, 그림자, 재질 칸)도 여기서 고른다.
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {buildForm, h} from '../../editor/forms.js';
import {getSurface, listSurfaces, PAL_NAMES, resetMaterialTable, setSurface, type SurfaceParams} from '../../gfx/material-table.js';
import {applyPrismMaterial, createPrismMaterial, DEBUG_VIEWS, restoreMaterials, type DebugView, type PrismMaterialHandle} from '../../gfx/prism-material.js';
import {hasThree} from '../../gfx/three-compat.js';

export const manifest: PluginManifest = {
  name: 'prism.material',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '엔진 BRDF(GGX·Smith·Schlick, 다중 산란 보정)로 그리는 PrismMaterial, 팔레트 재질 표, 재질 디버그 보기',
  dependsOn: {},
  components: [],
  systems: [{name: 'material.sync', phase: 'late', reads: [], writes: []}],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['material.list', 'material.get', 'material.set', 'material.reset', 'material.apply', 'material.debugView', 'material.status'],
  editorPanels: ['material.table'],
  mcpTools: ['material_list', 'material_get', 'material_set', 'material_reset', 'material_apply', 'material_debugView', 'material_status'],
};

const NAMES = ['default', ...PAL_NAMES];
const surfaceProps = {
  roughness: {type: 'number' as const, minimum: 0, maximum: 1, title: '거칠기'},
  metallic: {type: 'number' as const, minimum: 0, maximum: 1, title: '금속도'},
  reflectance: {type: 'number' as const, minimum: 0, maximum: 1, title: '반사율(비금속, 0.5 = f0 0.04)'},
  emissive: {type: 'number' as const, minimum: 0, maximum: 50, title: '발광'},
};

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const scene = ctx.host.scene as any, renderer = ctx.host.renderer as any;
    let handle: PrismMaterialHandle | null = null, applied = false, debug: DebugView = 'off';
    const getHandle = () => handle ??= createPrismMaterial(renderer);


    const apply = (on: boolean) => {
      if (!scene) throw new Error('게임이 host.scene을 넘기지 않았다');
      if (on === applied) return 0;
      applied = on;
      return on ? applyPrismMaterial(scene, getHandle()) : restoreMaterials(scene);
    };
    // ?mat=prism이면 첫 프레임에 켠다(시험장·테스트용). 장면이 다 만들어진 뒤라야 해서 setup이 아니라 시스템에서 한다.
    let auto = !!scene && hasThree() && typeof location !== 'undefined' && new URLSearchParams(location.search).get('mat') === 'prism';
    ctx.addSystem({name: 'material.sync', phase: 'late', run() {
      if (auto) {auto = false; apply(true);}
      handle?.sync();
    }});

    ctx.addCommand({
      name: 'material.list', title: '재질 표', readonly: true, schema: emptyObject,
      description: '팔레트 색 이름마다 거칠기·금속도·반사율·발광. default는 팔레트에 없는 정점색에 쓴다.',
      run: () => ({result: listSurfaces()}),
    });
    ctx.addCommand({
      name: 'material.get', title: '재질 한 칸', readonly: true,
      description: '팔레트 색 이름 하나의 재질 값.',
      schema: {type: 'object', additionalProperties: false, required: ['name'], properties: {name: {type: 'string', enum: NAMES, title: '팔레트 색'}}},
      run: ({name}: {name: string}) => ({result: getSurface(name as any)}),
    });
    ctx.addCommand({
      name: 'material.set', title: '재질 값 바꾸기',
      description: '팔레트 색 하나의 거칠기·금속도·반사율·발광을 바꾼다. 준 값만 바꾼다. 다시 굽지 않고 바로 화면에 반영된다. 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['name'], properties: {name: {type: 'string', enum: NAMES, title: '팔레트 색'}, ...surfaceProps}},
      coalesce: ({name}: {name: string}) => name,
      run({name, ...patch}: {name: string} & Partial<SurfaceParams>) {
        const prev = getSurface(name as any);
        const next = setSurface(name as any, patch);
        return {result: {name, ...next}, undo: () => setSurface(name as any, prev)};
      },
    });
    ctx.addCommand({
      name: 'material.reset', title: '재질 표 처음 값으로', schema: emptyObject,
      description: '재질 표 전체를 처음 값으로 돌린다. 되돌릴 수 있다.',
      run() {
        const prev = listSurfaces();
        resetMaterialTable();
        return {result: listSurfaces(), undo: () => {for (const {name, ...s} of prev) setSurface(name as any, s);}};
      },
    });
    ctx.addCommand({
      name: 'material.apply', title: 'PrismMaterial 켜기·끄기',
      description: '장면의 정점색 Lambert·Phong·Standard 재질을 PrismMaterial로 바꾸거나 원래대로 돌린다. 빛나는 재질과 투명 재질은 그대로. 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['on'], properties: {on: {type: 'boolean', title: '켜기'}}},
      run({on}: {on: boolean}) {
        const before = applied, meshes = apply(on);
        return {result: {on: applied, meshes}, undo: () => apply(before)};
      },
    });
    ctx.addCommand({
      name: 'material.debugView', title: '재질 디버그 보기',
      description: 'PrismMaterial이 무엇을 그릴지 고른다: off(보통), baseColor, normal, roughness, metallic, diffuse(디퓨즈만), specular(스펙큘러만), shadow(그림자 마스크), slot(재질 칸 색). 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['view'], properties: {view: {type: 'string', enum: [...DEBUG_VIEWS], title: '보기'}}},
      run({view}: {view: DebugView}) {
        const prev = debug;
        const set = (v: DebugView) => {debug = v; getHandle().setDebug(v);};
        set(view);
        return {result: {view}, undo: () => set(prev)};
      },
    });
    ctx.addCommand({
      name: 'material.status', title: 'PrismMaterial 상태', readonly: true, schema: emptyObject,
      description: 'PrismMaterial이 켜졌는지, 지금 디버그 보기, 바뀐 메시 수.',
      run() {
        let meshes = 0;
        scene?.traverse((o: any) => {if (o.userData?.prismOriginalMaterial) meshes++;});
        return {result: {on: applied, debugView: debug, meshes}};
      },
    });

    ctx.addPanel({id: 'material.table', title: '재질', mount(el, api) {
      const onBox = h('input', {type: 'checkbox'}) as HTMLInputElement;
      onBox.checked = applied;
      onBox.onchange = () => api.execute('material.apply', {on: onBox.checked});
      const onLabel = h('label', {}, ' PrismMaterial로 그리기');
      onLabel.prepend(onBox);
      const view = h('select', {}) as HTMLSelectElement;
      for (const v of DEBUG_VIEWS) view.append(h('option', {value: v}, v));
      view.value = debug;
      view.onchange = () => api.execute('material.debugView', {view: view.value});
      const pick = h('select', {}) as HTMLSelectElement;
      for (const n of NAMES) pick.append(h('option', {value: n}, n));
      const slot = h('div', {});
      const draw = () => {
        const form = buildForm({type: 'object', properties: surfaceProps}, {...getSurface(pick.value as any)},
          v => api.execute('material.set', {name: pick.value, ...v}));
        slot.replaceChildren(form.el);
      };
      pick.onchange = draw;
      draw();
      const reset = h('button', {}, '처음 값으로');
      reset.onclick = () => {api.execute('material.reset', {}); draw();};
      el.append(onLabel, h('div', {}, '디버그 보기 '), view, h('div', {}, '팔레트 색 '), pick, slot, reset);
    }});
  },
});
