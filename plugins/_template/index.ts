// 새 플러그인의 틀. 폴더를 복사해 이름을 바꾸고, manifest와 setup을 채운 뒤
// `npm run plugins:json`으로 plugin.json을 다시 만들고 `npm run check`를 돌린다.
// 규칙: 다른 플러그인의 내부 파일을 import하지 않는다. kernel/index.js와 editor/forms.js만 쓴다.

import {definePlugin, defineSoA, type PluginManifest} from '../../kernel/index.js';
import {mountTemplatePanel} from './editor/panel.js';

export const Spin = defineSoA('template.spin', {angle: 'f32', speed: 'f32'});

export const manifest: PluginManifest = {
  name: 'prism.template',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '새 플러그인의 틀. 엔티티를 돌리는 시스템 하나, 속도를 바꾸는 명령 하나, 패널 하나',
  dependsOn: {},
  components: ['template.spin'],
  systems: [{name: 'template.spin', phase: 'simulate', reads: [], writes: ['template.spin']}],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['template.setSpeed'],
  editorPanels: ['template.panel'],
  mcpTools: ['template_setSpeed'],
};

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const spin = ctx.world.store(Spin);
    // 핫 패스: TypedArray만 돈다. 할당, 문자열 조회, 직렬화 없음.
    ctx.addSystem({name: 'template.spin', phase: 'simulate', writes: [Spin], run(f) {
      const a = spin.fields.angle, s = spin.fields.speed;
      for (let i = 0; i < spin.count; i++) a[i] += s[i] * f.dt;
    }});
    // 상태를 바꾸는 일은 명령으로만. 에디터 칸과 MCP 도구(template_setSpeed)가 이 스키마에서 나온다.
    ctx.addCommand({
      name: 'template.setSpeed', title: '회전 속도', description: '모든 회전 엔티티의 속도(라디안/초)를 바꾼다.',
      schema: {type: 'object', properties: {speed: {type: 'number', minimum: -10, maximum: 10, default: 1, title: '속도'}},
        required: ['speed'], additionalProperties: false},
      coalesce: () => 'speed',
      run({speed}: {speed: number}) {
        const prev = Float32Array.from(spin.fields.speed.subarray(0, spin.count));
        spin.fields.speed.fill(speed, 0, spin.count);
        return {result: {count: spin.count}, undo: () => spin.fields.speed.set(prev.subarray(0, Math.min(prev.length, spin.count)))};
      },
    });
    ctx.addPanel({id: 'template.panel', title: '템플릿', mount: mountTemplatePanel});
  },
});
