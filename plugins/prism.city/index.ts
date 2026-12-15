// prism.city: 도시 JSON 계약(city/)과 절차적 생성(city/gen/)을 플러그인으로 감싼다.
// city/editor(도시 에디터)는 아직 따로 돈다. 에디터 셸의 탭으로 붙이는 일은 다음 단계다.
import {definePlugin, type PluginManifest} from '../../kernel/index.js';
import {h} from '../../editor/forms.js';
import {validateCitySource} from '../../city/city-validate.js';
import {buildCity} from '../../city/gen/build.js';
import type {CitySource} from '../../city/city-schema.js';

export const manifest: PluginManifest = {
  name: 'prism.city',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '도시 JSON 계약(스키마·검증·지형 코덱)과 절차적 도시 생성',
  dependsOn: {'prism.kit': '^0.1.0'},
  components: [],
  systems: [],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['city.validate', 'city.build'],
  editorPanels: ['city.panel'],
  mcpTools: ['city_validate', 'city_build'],
};

const sourceSchema = {type: 'object' as const, title: '도시 원본 JSON', description: 'data/city.source.json 형식', properties: {}, additionalProperties: true};

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    ctx.addCommand({
      name: 'city.validate', title: '도시 검증', readonly: true,
      description: '도시 원본 JSON을 스키마로 검증한다. 오류마다 경로, 코드, 설명을 돌려준다.',
      schema: {type: 'object', additionalProperties: false, required: ['source'], properties: {source: sourceSchema}},
      run: ({source}: {source: unknown}) => ({result: validateCitySource(source)}),
    });
    ctx.addCommand({
      name: 'city.build', title: '도시 생성(시험)', readonly: true,
      description: '도시 원본 JSON으로 도로·지형·필지·건물을 생성해 보고 통계만 돌려준다. 장면은 바꾸지 않는다.',
      schema: {type: 'object', additionalProperties: false, required: ['source'], properties: {source: sourceSchema}},
      run: ({source}: {source: CitySource}) => {
        const r = buildCity(source, {validate: true});
        return {result: {stats: r.stats, place: r.place, rejected: r.rejected.length, warnings: r.warnings.length}};
      },
    });
    ctx.addPanel({id: 'city.panel', title: '도시', mount(el, api) {
      const ta = h('textarea', {rows: '8', spellcheck: 'false', placeholder: '도시 원본 JSON을 붙여 넣기'});
      const out = h('pre', {class: 'prism-out'});
      const run = (name: string) => () => {
        let source: unknown;
        try { source = JSON.parse(ta.value); } catch (e) { out.textContent = `JSON 오류: ${(e as Error).message}`; return; }
        out.textContent = JSON.stringify(api.execute(name, {source}), null, 1);
      };
      const v = h('button', {}, '검증'); v.onclick = run('city.validate');
      const b = h('button', {}, '생성 시험'); b.onclick = run('city.build');
      el.append(ta, v, b, out);
    }});
  },
});
