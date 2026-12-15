// prism.collision: 정적·동적 충돌체와 데크(collision/)를 플러그인으로 감싼다.
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {buildForm, h} from '../../editor/forms.js';
import {deckCount, deckHeights} from '../../collision/deck.js';
import {dynSolidCount, hitAny, solidCellCount, solidCount} from '../../collision/solids.js';

export const manifest: PluginManifest = {
  name: 'prism.collision',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '정적·동적 충돌체, 데크, 셀 격자 질의',
  dependsOn: {},
  components: [],
  systems: [],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['collision.query', 'collision.stats'],
  editorPanels: ['collision.panel'],
  mcpTools: ['collision_query', 'collision_stats'],
};

const stats = () => ({solids: solidCount(), solidCells: solidCellCount(), dynamicSolids: dynSolidCount(), decks: deckCount()});

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    ctx.addCommand({
      name: 'collision.query', title: '충돌 질의', readonly: true,
      description: '월드 좌표 (x, z)에 반지름 r인 원기둥을 놓았을 때 충돌하는지와, 그 자리의 데크 높이 목록을 본다.',
      schema: {type: 'object', additionalProperties: false, required: ['x', 'z'], properties: {
        x: {type: 'number', title: 'x'}, z: {type: 'number', title: 'z'},
        r: {type: 'number', title: '반지름', minimum: 0, default: 0.5},
        y: {type: 'number', title: '높이(선택)'},
      }},
      run: ({x, z, r = 0.5, y}: {x: number; z: number; r?: number; y?: number}) =>
        ({result: {hit: hitAny(x, z, r, y), deckHeights: deckHeights(x, z)}}),
    });
    ctx.addCommand({
      name: 'collision.stats', title: '충돌체 통계', readonly: true, schema: emptyObject,
      description: '정적 충돌체 수, 셀 격자 칸 수, 동적 충돌체 수, 데크 수.',
      run: () => ({result: stats()}),
    });
    ctx.addPanel({id: 'collision.panel', title: '충돌', mount(el, api) {
      const out = h('pre', {class: 'prism-out'});
      const cmd = api.commands.list().find(c => c.name === 'collision.query')!;
      const form = buildForm(cmd.schema, {x: 0, z: 0});
      const btn = h('button', {}, '질의');
      btn.onclick = () => { out.textContent = JSON.stringify(api.execute('collision.query', form.value()), null, 1); };
      const refresh = h('button', {}, '통계');
      refresh.onclick = () => { out.textContent = JSON.stringify(stats(), null, 1); };
      el.append(form.el, btn, refresh, out);
    }});
  },
});
