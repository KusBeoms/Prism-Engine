import {describe, expect, it} from 'vitest';
import {createEngine, definePlugin, defineSoA, defineTopic, satisfies, resolveOrder, KERNEL_API} from '../../kernel/index.ts';

const Pos = defineSoA('test.e.pos', {x: 'f32'});
const Vel = defineSoA('test.e.vel', {x: 'f32'});
const Moved = defineTopic('test/moved');

const manifest = (name, extra = {}) => ({
  name, version: '1.0.0', engineApi: '^1.0.0', description: name, dependsOn: {}, components: [], systems: [],
  topics: {publishes: [], subscribes: []}, services: {provides: [], uses: []}, commands: [], editorPanels: [], mcpTools: [],
  ...extra,
});

describe('버전 범위', () => {
  it('^ ~ 정확', () => {
    expect(satisfies('1.4.2', '^1.0.0')).toBe(true);
    expect(satisfies('2.0.0', '^1.0.0')).toBe(false);
    expect(satisfies('0.3.1', '^0.3.0')).toBe(true);
    expect(satisfies('0.4.0', '^0.3.0')).toBe(false);
    expect(satisfies('1.2.9', '~1.2.0')).toBe(true);
    expect(satisfies('1.3.0', '~1.2.0')).toBe(false);
    expect(satisfies(KERNEL_API, '^1.0.0')).toBe(true);
  });
});

describe('플러그인 로더', () => {
  it('의존 순서로 올리고, 빠진 의존과 순환을 막는다', () => {
    const a = definePlugin({manifest: manifest('test.a'), setup() {}});
    const b = definePlugin({manifest: manifest('test.b', {dependsOn: {'test.a': '^1.0.0'}}), setup() {}});
    expect(resolveOrder([b, a]).map(p => p.manifest.name)).toEqual(['test.a', 'test.b']);
    expect(() => resolveOrder([b])).toThrow(/test.a가 필요한데 없다/);
    const c1 = definePlugin({manifest: manifest('test.c1', {dependsOn: {'test.c2': '*'}}), setup() {}});
    const c2 = definePlugin({manifest: manifest('test.c2', {dependsOn: {'test.c1': '*'}}), setup() {}});
    expect(() => resolveOrder([c1, c2])).toThrow(/순환/);
  });
  it('명령에 맞는 MCP 도구가 매니페스트에 없으면 막는다', () => {
    const p = definePlugin({manifest: manifest('test.nomcp', {commands: ['x.do']}), setup() {}});
    expect(() => resolveOrder([p])).toThrow(/x_do/);
  });
  it('매니페스트와 다르게 등록하면 막는다', () => {
    const p = definePlugin({manifest: manifest('test.liar'), setup(ctx) {
      ctx.addSystem({name: 'secret', phase: 'simulate', run() {}});
    }});
    expect(() => createEngine({plugins: [p], log: () => {}})).toThrow(/secret/);
  });
});

describe('엔진 프레임', () => {
  it('시스템이 ECS를 돌고, 충돌하지 않는 시스템은 같은 스테이지에 묶인다', () => {
    let world;
    const sim = definePlugin({
      manifest: manifest('test.sim', {
        components: ['test.e.pos', 'test.e.vel'],
        systems: [
          {name: 'integrate', phase: 'simulate', reads: ['test.e.vel'], writes: ['test.e.pos']},
          {name: 'damp', phase: 'simulate', reads: [], writes: ['test.e.vel']},
          {name: 'report', phase: 'late', reads: ['test.e.pos'], writes: []},
        ],
        topics: {publishes: ['test/moved'], subscribes: []},
      }),
      setup(ctx) {
        world = ctx.world;
        const pos = ctx.world.store(Pos), vel = ctx.world.store(Vel);
        const e = ctx.world.create();
        pos.add(e); vel.fields.x[vel.add(e)] = 10;
        ctx.addSystem({name: 'integrate', phase: 'simulate', reads: [Vel], writes: [Pos], run(f) {
          for (let i = 0; i < pos.count; i++) pos.fields.x[i] += vel.fields.x[vel.indexOf(pos.dense[i])] * f.dt;
        }});
        ctx.addSystem({name: 'damp', phase: 'simulate', writes: [Vel], run() {
          for (let i = 0; i < vel.count; i++) vel.fields.x[i] *= 0.5;
        }});
        ctx.addSystem({name: 'report', phase: 'late', reads: [Pos], run() { ctx.bus.publish(Moved, pos.fields.x[0]); }});
      },
    });
    const engine = createEngine({plugins: [sim], log: () => {}});
    const got = [];
    engine.bus.subscribe(Moved, b => got.push(...b));
    engine.frame(0); engine.frame(1000);
    const simStages = engine.scheduler.plan().find(p => p.phase === 'simulate').stages;
    // integrate가 vel을 읽고 damp가 vel을 쓰므로 다른 스테이지
    expect(simStages).toEqual([['integrate'], ['damp']]);
    // 첫 프레임 dt=0에 damp가 속도를 5로 줄이고, 둘째 프레임은 dt가 0.25초로 잘린다
    expect(got[1]).toBeCloseTo(5 * 0.25, 5);
    const info = engine.commands.execute('engine.info');
    expect(info.ok).toBe(true);
    expect(info.result.plugins.map(p => p.name)).toEqual(['test.sim']);
    expect(engine.commands.execute('profiler.get').result.entries.some(e => e.name === 'integrate')).toBe(true);
    expect(world.entityCount).toBe(1);
  });
  it('되돌리기 명령은 엔진에 기본으로 있다', () => {
    let value = 0;
    const p = definePlugin({manifest: manifest('test.cmd', {commands: ['val.set'], mcpTools: ['val_set']}), setup(ctx) {
      ctx.addCommand({name: 'val.set', title: '', description: '', schema: {type: 'object', properties: {v: {type: 'number'}}, required: ['v']},
        run: ({v}) => { const prev = value; value = v; return {undo: () => { value = prev; }}; }});
    }});
    const engine = createEngine({plugins: [p], log: () => {}});
    engine.commands.execute('val.set', {v: 3}, 'mcp');
    expect(engine.commands.execute('history.undo', {}, 'editor').ok).toBe(true);
    expect(value).toBe(0);
    expect(engine.commands.execute('history.redo').ok).toBe(true);
    expect(value).toBe(3);
  });
});
