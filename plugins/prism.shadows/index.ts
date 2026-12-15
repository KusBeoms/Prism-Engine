// prism.shadows: 해 그림자를 캐스케이드(CSM)로 그린다. PrismMaterial만 읽는다(three 재질은 예전 그림자 그대로).
// 게임 host가 pipeline.addPrePass를 주면 본 장면 직전에 조각 지도를 그린다.
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {buildForm, h} from '../../editor/forms.js';
import {csmBytes, csmState, defaultCsmSettings, renderCascades, resetCsm, setCsmSettings, type CsmSettings} from '../../gfx/shadows/csm.js';

export const manifest: PluginManifest = {
  name: 'prism.shadows',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '해 그림자 캐스케이드(CSM): 카메라 앞을 2~4 조각으로 나눈 깊이 지도 아틀라스, 텍셀 맞춤, 4×4 쌍선형 PCF, 조각 경계 섞기',
  dependsOn: {},
  components: [],
  systems: [],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['shadows.get', 'shadows.set'],
  editorPanels: ['shadows.panel'],
  mcpTools: ['shadows_get', 'shadows_set'],
};

export const csmSchema = {
  type: 'object' as const, additionalProperties: false, properties: {
    on: {type: 'boolean' as const, title: '켜기'},
    cascades: {type: 'integer' as const, minimum: 1, maximum: 4, title: '조각 수'},
    size: {type: 'integer' as const, enum: [512, 1024, 1536, 2048, 4096], title: '조각 지도 크기'},
    maxDistance: {type: 'number' as const, minimum: 10, maximum: 2000, title: '최대 거리(m)'},
    lambda: {type: 'number' as const, minimum: 0, maximum: 1, title: '분할(0 균등, 1 로그)'},
    normalBias: {type: 'number' as const, minimum: 0, maximum: 8, title: '법선 밀기(텍셀)'},
    depthBias: {type: 'number' as const, minimum: 0, maximum: 0.01, title: '깊이 여유'},
    blend: {type: 'number' as const, minimum: 0, maximum: 0.5, title: '조각 경계 섞기'},
    pad: {type: 'number' as const, minimum: 0, maximum: 1000, title: '화면 밖 가림막 거리(m)'},
    cache: {type: 'boolean' as const, title: '먼 조각은 덜 자주 다시 그리기'},
  },
};

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    resetCsm();
    const host = ctx.host as any;
    if (typeof location !== 'undefined' && new URLSearchParams(location.search).get('csm') === '1') setCsmSettings({on: true});
    const off = host.pipeline?.addPrePass?.('csm', (camera: any) => renderCascades(host.renderer, host.scene, camera));

    const status = () => {
      const st = csmState();
      return {
        ...st.settings,
        splits: st.splits.map(v => +v.toFixed(2)),
        texels: st.cascades.map(c => +c.texel.toFixed(4)),
        renders: st.renders, drawn: st.drawn, renderMs: +st.renderMs.toFixed(2), casters: st.casters,
        megabytes: +(csmBytes() / 2 ** 20).toFixed(1), attached: !!off,
      };
    };
    ctx.addCommand({
      name: 'shadows.get', title: '캐스케이드 그림자 상태', readonly: true, schema: emptyObject,
      description: '설정, 조각 경계 거리(m), 조각마다 월드 텍셀 크기(m), 그린 횟수, 마지막 프레임에 다시 그린 조각 수, 마지막 그리기 CPU 시간(ms), 그림자 드리우는 메시 수, 아틀라스 메모리(MB).',
      run: () => ({result: status()}),
    });
    ctx.addCommand({
      name: 'shadows.set', title: '캐스케이드 그림자 설정', schema: csmSchema,
      description: '캐스케이드 그림자를 켜고 끄거나 조각 수, 지도 크기, 거리, 분할, 여유 값, 먼 조각 캐시를 바꾼다. PrismMaterial(material.apply)에만 보인다. 되돌릴 수 있다.',
      coalesce: () => 'csm',
      run(next: Partial<CsmSettings>) {
        const prev = {...csmState().settings};
        setCsmSettings(next);
        return {result: status(), undo: () => setCsmSettings(prev)};
      },
    });

    ctx.addPanel({id: 'shadows.panel', title: '캐스케이드 그림자', mount(el, api) {
      const info = h('pre', {class: 'prism-pre'});
      const show = () => {info.textContent = JSON.stringify(status(), null, 1);};
      const form = buildForm(csmSchema, {...defaultCsmSettings(), ...csmState().settings}, v => {api.execute('shadows.set', v); show();});
      show();
      el.append(form.el, info);
    }});
    return () => {off?.();};
  },
});
