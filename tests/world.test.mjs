import {describe, expect, it} from 'vitest';
import {CELL_SIZE, FloatingOrigin, fromCell, toCell} from '../world/origin.ts';
import {createEngine} from '../kernel/index.ts';
import {plugin as world} from '../plugins/prism.world/index.ts';

describe('셀 좌표', () => {
  it('음수 좌표도 바닥으로 나눈다', () => {
    expect(toCell(-1, 300)).toEqual({cx: -1, cz: 1, x: CELL_SIZE - 1, z: 300 - CELL_SIZE});
    const p = toCell(123456.75, -98765.25);
    expect(fromCell(p)).toEqual({x: 123456.75, z: -98765.25});
  });
});

describe('원점 이동', () => {
  it('멀어지면 셀 경계로 옮기고 뿌리를 반대로 민다', () => {
    const o = new FloatingOrigin(1000);
    const roots = [{position: {x: 1500, z: 10}}, {position: {x: 0, z: 0}}];
    o.attachRoots(() => roots);
    expect(o.update(500, 0)).toBeNull();
    const s = o.update(1500, 10);
    expect(s).toEqual({dx: 1280, dz: 0});
    expect(roots[0].position).toEqual({x: 220, z: 10});
    expect(roots[1].position).toEqual({x: -1280, z: 0});
    expect(o.toWorld(220, 10)).toEqual({x: 1500, z: 10});
  });
  it('먼 곳에서도 렌더 좌표가 작게 남는다', () => {
    const o = new FloatingOrigin(512);
    let cam = {x: 0, z: 0};
    for (let i = 0; i < 400; i++) {
      cam.x += 250; cam.z -= 125; // world에서 100km, -50km까지 간다
      const s = o.update(cam.x, cam.z);
      if (s) {cam.x -= s.dx; cam.z -= s.dz;}
      expect(Math.abs(cam.x)).toBeLessThan(512 + 256);
    }
    expect(o.toWorld(cam.x, cam.z)).toEqual({x: 100000, z: -50000});
  });
});

describe('prism.world 플러그인', () => {
  it('host가 켜면 카메라를 따라 원점을 옮기고 토픽을 낸다', () => {
    const scene = {children: [{position: {x: 0, z: 0}}]};
    const cam = {position: {x: 5000, z: 0}};
    scene.children.push(cam);
    const engine = createEngine({plugins: [world], host: {scene, camera: () => cam, floatingOrigin: true}, log() {}});
    engine.frame(0);
    const r = engine.commands.execute('world.origin', {});
    expect(r.result.shifts).toBe(1);
    expect(cam.position.x).toBe(5000 - 4864);
    expect(engine.commands.execute('world.toCell', {x: 5000, z: 0}).result.render).toEqual({x: 136, z: 0});
    engine.dispose();
  });
  it('host가 켜지 않으면 아무것도 옮기지 않는다', () => {
    const cam = {position: {x: 5000, z: 0}};
    const engine = createEngine({plugins: [world], host: {scene: {children: [cam]}, camera: () => cam}, log() {}});
    engine.frame(0);
    expect(cam.position.x).toBe(5000);
    engine.dispose();
  });
});
