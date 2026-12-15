// prism.gfx: 그래픽 파이프라인(gfx/)의 효과 켜기·끄기, 품질 프로필, 색 관리, 측정값을 명령으로 연다.
// 파이프라인 자체는 게임 어댑터가 만들고 host.pipeline으로 넘긴다(없으면 측정 명령만 빈 값을 돌려준다).
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {buildForm, h} from '../../editor/forms.js';
import {effects, setGraphicsEffects, type GraphicsEffects} from '../../gfx/graphics-effects.js';
import {Q, getGfxChoice, setGfxChoice, type GfxChoice} from '../../gfx/quality.js';
import {getColorMode, setColorMode, type ColorMode} from '../../kit/color-space.js';
import {applyColorManagement, hasThree, threeRevision} from '../../gfx/three-compat.js';
import {integrateDFG, whiteFurnace} from '../../gfx/brdf.js';

export const manifest: PluginManifest = {
  name: 'prism.gfx',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '그림자·반사·블룸·톤매핑 켜기와 끄기, 품질 프로필, 색 관리 모드, GPU·CPU 측정값',
  dependsOn: {},
  components: [],
  systems: [{name: 'gfx.reportGpu', phase: 'late', reads: [], writes: []}],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['gfx.getEffects', 'gfx.setEffects', 'gfx.setQuality', 'gfx.setColorMode', 'gfx.metrics', 'gfx.furnace'],
  editorPanels: ['gfx.settings'],
  mcpTools: ['gfx_getEffects', 'gfx_setEffects', 'gfx_setQuality', 'gfx_setColorMode', 'gfx_metrics', 'gfx_furnace'],
};

const EFFECT_KEYS = ['tone', 'shadows', 'bloom', 'reflection'] as const;
const effectsSchema = {
  type: 'object' as const, additionalProperties: false,
  properties: {
    tone: {type: 'boolean' as const, title: '톤매핑(ACES)'},
    shadows: {type: 'boolean' as const, title: '그림자'},
    bloom: {type: 'boolean' as const, title: '블룸'},
    reflection: {type: 'boolean' as const, title: '평면 반사'},
  },
};

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const pipeline = ctx.host.pipeline as {snapshot(): {gpuPassMs?: Record<string, number> | null}} | undefined;
    // 타이머 쿼리 결과(몇 프레임 늦음)를 프로파일러에 넘겨 profiler.get에서 CPU와 같이 보이게 한다.
    ctx.addSystem({name: 'gfx.reportGpu', phase: 'late', run() {
      const passes = pipeline?.snapshot().gpuPassMs;
      if (passes) for (const pass in passes) ctx.profiler.reportGpu(pass, manifest.name, passes[pass]);
    }});
    const state = () => ({effects: {...effects}, quality: {choice: getGfxChoice(), ...Q}, colorMode: getColorMode(), threeRevision: hasThree() ? threeRevision() : null});

    ctx.addCommand({
      name: 'gfx.getEffects', title: '그래픽 설정 보기', readonly: true, schema: emptyObject,
      description: '켜진 효과, 품질 프로필과 그 결과 값, 색 관리 모드, three.js 버전.',
      run: () => ({result: state()}),
    });
    ctx.addCommand({
      name: 'gfx.setEffects', title: '효과 켜기·끄기', schema: effectsSchema,
      description: '톤매핑, 그림자, 블룸, 평면 반사를 켜거나 끈다. 준 값만 바꾼다. 되돌릴 수 있다.',
      coalesce: () => 'effects',
      run(input: Partial<GraphicsEffects>) {
        const prev: Partial<GraphicsEffects> = {};
        for (const k of EFFECT_KEYS) if (k in input) prev[k] = effects[k];
        setGraphicsEffects(input);
        return {result: {...effects}, undo: () => setGraphicsEffects(prev)};
      },
    });
    ctx.addCommand({
      name: 'gfx.setQuality', title: '품질 프로필',
      description: '품질 프로필을 고른다. auto는 기기 감지값을 쓴다. 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['choice'], properties: {
        choice: {type: 'string', enum: ['auto', 'desktop', 'mobile', 'power'], title: '프로필'},
      }},
      run({choice}: {choice: GfxChoice}) {
        const prev = getGfxChoice();
        setGfxChoice(choice);
        return {result: {choice: getGfxChoice(), ...Q}, undo: () => setGfxChoice(prev)};
      },
    });
    ctx.addCommand({
      name: 'gfx.setColorMode', title: '색 관리 모드',
      description: 'legacy는 팔레트 hex를 그대로 선형 값으로 쓴다(지금 모습). srgb는 hex를 sRGB로 보고 선형으로 바꾼다. 이미 만든 재질에는 다시 만들 때 반영된다.',
      schema: {type: 'object', additionalProperties: false, required: ['mode'], properties: {
        mode: {type: 'string', enum: ['legacy', 'srgb'], title: '모드'},
      }},
      run({mode}: {mode: ColorMode}) {
        const prev = getColorMode();
        const apply = (m: ColorMode) => {setColorMode(m); if (hasThree()) applyColorManagement(m);};
        apply(mode);
        return {result: {mode}, undo: () => apply(prev)};
      },
    });
    ctx.addCommand({
      name: 'gfx.metrics', title: '그래픽 측정값', readonly: true, schema: emptyObject,
      description: '마지막 프레임의 드로 콜, 삼각형, 패스별 CPU 시간, GPU 시간(타이머 쿼리를 지원할 때), 렌더 타깃 메모리 추정.',
      run: () => ({result: pipeline ? pipeline.snapshot() : null}),
    });

    ctx.addCommand({
      name: 'gfx.furnace', title: '백색로 검사(BRDF 에너지)', readonly: true,
      description: 'BRDF가 에너지를 보존하는지 CPU에서 잰다. 거칠기마다, 사방에서 세기 1인 빛을 받을 때 나가는 빛의 양을 돌려준다. '
        + 'specular는 F=1 스펙큘러만(다중 산란 보정 없음, 1 이하여야 함), compensated는 보정 후(1에 가까워야 함), lambert는 흰 디퓨즈(1에 가까워야 함), dfgY는 LUT 값.',
      schema: {type: 'object', additionalProperties: false, properties: {
        NoV: {type: 'number', minimum: 0.05, maximum: 1, default: 0.7, title: '시선 각 cos(NoV)'},
        steps: {type: 'integer', minimum: 2, maximum: 11, default: 6, title: '거칠기 단계 수'},
      }},
      run({NoV = 0.7, steps = 6}: {NoV?: number; steps?: number}) {
        const rows = [];
        for (let i = 0; i < steps; i++) {
          const roughness = 0.1 + 0.9 * i / (steps - 1), r3 = (x: number) => Math.round(x * 1000) / 1000;
          rows.push({
            roughness: r3(roughness),
            specular: r3(whiteFurnace({NoV, roughness, lobe: 'specular', samples: 1024})),
            compensated: r3(whiteFurnace({NoV, roughness, lobe: 'specular', compensate: true, samples: 1024})),
            lambert: r3(whiteFurnace({NoV, roughness, f0: 0, diffuse: 1, lobe: 'diffuse', samples: 512})),
            dfgY: r3(integrateDFG(NoV, roughness, 512)[1]),
          });
        }
        return {result: {NoV, rows}};
      },
    });

    ctx.addPanel({id: 'gfx.settings', title: '그래픽', mount(el, api) {
      const form = buildForm(effectsSchema, {...effects}, v => api.execute('gfx.setEffects', v));
      const out = h('pre', {class: 'prism-out'});
      const btn = h('button', {}, '측정값');
      btn.onclick = () => { out.textContent = JSON.stringify(api.execute('gfx.metrics', {}), null, 1); };
      const furnace = h('button', {}, '백색로 검사');
      furnace.onclick = () => { out.textContent = JSON.stringify(api.execute('gfx.furnace', {}), null, 1); };
      el.append(form.el, btn, furnace, out);
    }});
  },
});
