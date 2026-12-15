import * as THREE from 'three';
import {beforeAll, describe, expect, it} from 'vitest';
import {useThree} from '../gfx/three-compat.ts';
import {createEngine} from '../kernel/index.ts';
import {plugin as scenePlugin} from '../plugins/prism.scene/index.ts';

beforeAll(() => useThree(THREE));

function setup() {
  const scene = new THREE.Scene();
  const city = new THREE.Group(); city.name = 'city'; scene.add(city);
  const tower = new THREE.Mesh(new THREE.BoxGeometry(1, 1, 1), new THREE.MeshBasicMaterial()); tower.name = 'tower'; city.add(tower);
  const camera = new THREE.PerspectiveCamera(60, 1, 0.1, 1000);
  let renders = 0;
  const renderer = {render: () => renders++, domElement: {width: 320, height: 200, toDataURL: () => 'data:image/png;base64,QUJD'}};
  const engine = createEngine({plugins: [scenePlugin], host: {scene, camera: () => camera, renderer}, log() {}});
  const run = (n, i = {}) => engine.commands.execute(n, i, 'editor');
  return {scene, tower, camera, engine, run, renders: () => renders};
}

describe('prism.scene', () => {
  it('장면 트리와 물체 보기', () => {
    const {run, tower} = setup();
    const list = run('scene.list', {depth: 3}).result.objects;
    expect(list.map(o => o.name)).toEqual(['', 'city', 'tower']);
    expect(run('scene.list', {match: 'tow', depth: 3}).result.objects).toHaveLength(1);
    const d = run('scene.get', {id: tower.id}).result;
    expect(d.triangles).toBe(12);
    expect(d.materials[0].type).toBe('MeshBasicMaterial');
    expect(run('scene.get', {id: 999999}).ok).toBe(false);
  });

  it('옮기기는 연속 편집을 한 기록으로 합치고 되돌린다', () => {
    const {run, tower, engine} = setup();
    run('object.transform', {id: tower.id, position: [1, 2, 3]});
    run('object.transform', {id: tower.id, position: [4, 5, 6], rotation: [0, 1, 0]});
    expect(engine.commands.history().undo).toHaveLength(1);
    expect(tower.position.toArray()).toEqual([4, 5, 6]);
    run('history.undo');
    expect(tower.position.toArray()).toEqual([0, 0, 0]);
    expect(tower.rotation.y).toBe(0);
  });

  it('만들기·지우기와 게임 물체 보호', () => {
    const {run, scene, tower} = setup();
    const made = run('object.create', {shape: 'box', position: [0, 1, 0], name: 'probe'}).result;
    expect(scene.getObjectById(made.id).name).toBe('probe');
    expect(run('object.delete', {id: tower.id}).ok).toBe(false);
    expect(run('object.delete', {id: made.id}).ok).toBe(true);
    expect(scene.getObjectById(made.id)).toBeUndefined();
    run('history.undo');
    expect(scene.getObjectById(made.id)).toBeDefined();
    run('history.undo');
    expect(scene.getObjectById(made.id)).toBeUndefined();
  });

  it('카메라 두기와 화면 캡처', () => {
    const {run, camera, renders} = setup();
    run('camera.set', {position: [10, 20, 30], lookAt: [0, 0, 0], fov: 45});
    expect(camera.position.toArray()).toEqual([10, 20, 30]);
    expect(camera.fov).toBe(45);
    run('history.undo');
    expect(camera.position.toArray()).toEqual([0, 0, 0]);
    expect(camera.fov).toBe(60);
    const shot = run('render.screenshot', {}).result;
    expect(shot).toEqual({mimeType: 'image/png', width: 320, height: 200, data: 'QUJD'});
    expect(renders()).toBe(1);
  });
});
