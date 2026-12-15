// prism.world: 셀 좌표와 원점 이동. host.floatingOrigin이 true이고 host.scene, host.camera()가 있으면
// 매 프레임 카메라를 보고 원점을 옮긴다. 없으면 좌표 변환 명령만 연다(지금 게임은 손대지 않는다).
import {defineService, defineTopic, definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {CELL_SIZE, FloatingOrigin, toCell} from '../../world/origin.js';

/** 요청 없이 원점 객체를 돌려준다. 다른 플러그인이 toRender/toWorld/onShift를 쓴다. */
export const OriginService = defineService<void, FloatingOrigin>('world.origin');
export const OriginShifted = defineTopic<{dx: number; dz: number; ox: number; oz: number}>('world/originShifted');

export const manifest: PluginManifest = {
  name: 'prism.world',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '셀 좌표(256m 격자)와 카메라를 따라가는 원점 이동',
  dependsOn: {},
  components: [],
  systems: [{name: 'world.rebase', phase: 'late', reads: [], writes: []}],
  topics: {publishes: ['world/originShifted'], subscribes: []},
  services: {provides: ['world.origin'], uses: []},
  commands: ['world.origin', 'world.toCell', 'world.setRebaseThreshold'],
  editorPanels: [],
  mcpTools: ['world_origin', 'world_toCell', 'world_setRebaseThreshold'],
};

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const origin = new FloatingOrigin();
    ctx.services.provide(OriginService, manifest.name, () => origin);
    const scene = ctx.host.scene as {children: any[]} | undefined;
    const camera = ctx.host.camera as (() => {position: {x: number; z: number}}) | undefined;
    const enabled = ctx.host.floatingOrigin === true && !!scene && typeof camera === 'function';
    const off = enabled ? origin.attachRoots(() => scene!.children) : null;
    origin.onShift((dx, dz) => ctx.bus.publish(OriginShifted, {dx, dz, ox: origin.ox, oz: origin.oz}));

    ctx.addSystem({name: 'world.rebase', phase: 'late', run() {
      if (!enabled) return;
      const p = camera!().position;
      origin.update(p.x, p.z);
    }});
    ctx.addCommand({
      name: 'world.origin', title: '렌더 원점', readonly: true, schema: emptyObject,
      description: '렌더 좌표 (0,0)이 가리키는 world 좌표, 원점을 옮긴 횟수, 원점 이동이 켜졌는지.',
      run: () => ({result: {ox: origin.ox, oz: origin.oz, shifts: origin.shifts, threshold: origin.threshold, cellSize: CELL_SIZE, enabled}}),
    });
    ctx.addCommand({
      name: 'world.toCell', title: '셀 좌표로', readonly: true,
      description: 'world 좌표(x, z)가 어느 셀의 어디인지와, 지금 렌더 좌표가 얼마인지.',
      schema: {type: 'object', additionalProperties: false, required: ['x', 'z'], properties: {x: {type: 'number'}, z: {type: 'number'}}},
      run: ({x, z}: {x: number; z: number}) => ({result: {...toCell(x, z), render: origin.toRender(x, z)}}),
    });
    ctx.addCommand({
      name: 'world.setRebaseThreshold', title: '원점 이동 거리',
      description: '카메라가 원점에서 이 거리(m)보다 멀어지면 원점을 옮긴다. 되돌릴 수 있다.',
      schema: {type: 'object', additionalProperties: false, required: ['meters'], properties: {meters: {type: 'number', minimum: 64, maximum: 100000}}},
      run({meters}: {meters: number}) {
        const prev = origin.threshold;
        origin.threshold = meters;
        return {result: {threshold: meters}, undo: () => {origin.threshold = prev;}};
      },
    });
    return () => off?.();
  },
});
