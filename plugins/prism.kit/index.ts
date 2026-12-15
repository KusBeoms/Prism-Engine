// prism.kit: 팔레트, 프리미티브, rng, merge(kit/)를 플러그인으로 감싼다. 코드는 아직 kit/에 있다.
import {definePlugin, defineService, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {h} from '../../editor/forms.js';
import {PAL, rgb, type PalName} from '../../kit/palette.js';
import {paletteLinear} from '../../kit/color-space.js';

export const PaletteService = defineService<PalName, [number, number, number]>('kit.palette');

export const manifest: PluginManifest = {
  name: 'prism.kit',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '로우폴리 팔레트·프리미티브·rng·merge 공통 도구',
  dependsOn: {},
  components: [],
  systems: [],
  topics: {publishes: [], subscribes: []},
  services: {provides: ['kit.palette'], uses: []},
  commands: ['palette.list'],
  editorPanels: ['kit.palette'],
  mcpTools: ['palette_list'],
};

const hex = (c: number) => '#' + c.toString(16).padStart(6, '0');

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    ctx.services.provide(PaletteService, manifest.name, name => paletteLinear(PAL[name]));
    ctx.addCommand({
      name: 'palette.list', title: '팔레트', readonly: true, schema: emptyObject,
      description: '팔레트 토큰과 hex, 지금 색 모드에서 정점색으로 굽는 선형 값을 본다.',
      run: () => ({result: (Object.keys(PAL) as PalName[]).map(name => ({
        name, hex: hex(PAL[name]), raw: rgb(PAL[name]), baked: paletteLinear(PAL[name]),
      }))}),
    });
    ctx.addPanel({id: 'kit.palette', title: '팔레트', mount(el) {
      const grid = h('div', {class: 'prism-swatches'});
      for (const name of Object.keys(PAL) as PalName[]) {
        const sw = h('div', {class: 'prism-swatch', title: `${name} ${hex(PAL[name])}`});
        sw.style.background = hex(PAL[name]);
        sw.append(h('span', {}, name));
        grid.append(sw);
      }
      el.append(grid);
    }});
  },
});
