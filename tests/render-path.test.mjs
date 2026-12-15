import * as THREE from 'three';
import * as THREE128 from 'three-r128';
import {afterEach, describe, expect, it} from 'vitest';
import {useThree} from '../gfx/three-compat.ts';
import {buildProvingGround} from '../kit/proving-ground.ts';
import {createEngine, definePlugin} from '../kernel/index.ts';
import {builtinPlugins} from '../plugins/index.ts';
import {tierFor} from '../plugins/prism.render/index.ts';
import {effects, post, setGraphicsEffects, setPostSettings} from '../gfx/graphics-effects.ts';
import {resetEnvironment} from '../gfx/ibl/environment.ts';
import {defaultPostSettings} from '../gfx/post/hdr-post.ts';

afterEach(() => {resetEnvironment(); setGraphicsEffects({hdr: false}); setPostSettings(defaultPostSettings());});

describe('명령 안의 명령은 되돌리기 하나로 묶인다', () => {
  const counter = definePlugin({
    manifest: {name: 'test.counter', version: '0.1.0', engineApi: '^1.0.0', description: '', dependsOn: {}, components: [], systems: [],
      topics: {publishes: [], subscribes: []}, services: {provides: [], uses: []}, commands: ['count.add', 'count.addTwice', 'count.fail'], editorPanels: [], mcpTools: ['count_add', 'count_addTwice', 'count_fail']},
    setup(ctx) {
      const state = {n: 0};
      ctx.host.state = state;
      ctx.addCommand({name: 'count.add', title: '더하기', schema: {type: 'object', properties: {by: {type: 'number'}}},
        run({by = 1}) {state.n += by; return {result: state.n, undo: () => {state.n -= by;}};}});
      ctx.addCommand({name: 'count.addTwice', title: '두 번', schema: {type: 'object', properties: {}},
        run() {ctx.execute('count.add', {by: 1}); ctx.execute('count.add', {by: 10}); return {result: state.n};}});
      ctx.addCommand({name: 'count.fail', title: '실패', schema: {type: 'object', properties: {}},
        run() {ctx.execute('count.add', {by: 100}); throw new Error('중간에 실패');}});
    },
  });
  it('묶음 명령 하나를 되돌리면 안에서 한 일이 모두 돌아가고, 다시 하면 다시 된다', () => {
    const host = {};
    const engine = createEngine({plugins: [counter], host});
    const c = engine.commands;
    c.execute('count.add', {by: 5});
    expect(c.execute('count.addTwice').ok).toBe(true);
    expect(host.state.n).toBe(16);
    expect(c.history().undo).toHaveLength(2);
    c.undo();
    expect(host.state.n).toBe(5);
    c.redo();
    expect(host.state.n).toBe(16);
    c.undo(); c.undo();
    expect(host.state.n).toBe(0);
  });
  it('묶음 명령이 실패하면 안에서 바꾼 것도 되돌리고 기록을 남기지 않는다', () => {
    const host = {};
    const engine = createEngine({plugins: [counter], host});
    expect(engine.commands.execute('count.fail').ok).toBe(false);
    expect(host.state.n).toBe(0);
    expect(engine.commands.history().undo).toHaveLength(0);
  });
});

describe('렌더 경로', () => {
  it('pbr 묶음: desktop은 TAA, mobile은 FXAA, power는 classic과 같다', () => {
    expect(tierFor('pbr', 'desktop')).toMatchObject({hdr: true, taa: true, fxaa: false, ibl: true, prismMaterial: true});
    expect(tierFor('pbr', 'mobile')).toMatchObject({hdr: true, taa: false, fxaa: true});
    expect(tierFor('pbr', 'power')).toEqual(tierFor('classic', 'desktop'));
  });
  for (const [name, T] of [['latest', THREE], ['r128', THREE128]]) {
    it(`${name}: pbr로 바꾸면 효과가 한꺼번에 켜지고, 되돌리기 한 번에 모두 돌아온다`, () => {
      useThree(T);
      const scene = new T.Scene(), pg = buildProvingGround(1);
      scene.add(pg.root);
      pg.setTime('day', {}, scene);
      const engine = createEngine({plugins: builtinPlugins, host: {scene}});
      const ex = (n, i) => engine.commands.execute(n, i);
      const r = ex('render.setPath', {path: 'pbr'});
      expect(r.ok).toBe(true);
      const tier = r.result.tier;
      expect(effects.hdr).toBe(tier.hdr);
      expect(post.taa).toBe(tier.taa);
      expect(ex('material.status').result.on).toBe(tier.prismMaterial);
      expect(ex('env.get').result.on).toBe(tier.ibl);
      expect(ex('lights.status').result.count > 0).toBe(tier.nightLights > 0);
      expect(ex('shadows.get').result.on).toBe(!!tier.csm);
      expect(effects.shadows).toBe(!tier.csm);
      expect(engine.commands.history().undo.at(-1).name).toBe('render.setPath');
      ex('history.undo');
      expect(effects.hdr).toBe(false);
      expect(post.taa).toBe(false);
      expect(ex('material.status').result).toMatchObject({on: false, meshes: 0});
      expect(ex('env.get').result).toMatchObject({on: false, dome: false});
      expect(ex('lights.status').result.count).toBe(0);
      expect(ex('shadows.get').result.on).toBe(false);
      expect(effects.shadows).toBe(true);
      expect(ex('render.getPath').result.path).toBe('classic');
    });
  }
});
