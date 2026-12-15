import * as THREE from 'three';
import {beforeAll, describe, expect, it} from 'vitest';
import {useThree} from '../gfx/three-compat.ts';
import {buildProvingGround, provingGroundBench, SHOTS} from '../kit/proving-ground.ts';
import {countTris} from '../kit/merge.ts';

beforeAll(() => useThree(THREE));

describe('시험장', () => {
  it('같은 시드면 같은 장면', () => {
    const a = buildProvingGround(7), b = buildProvingGround(7), c = buildProvingGround(8);
    expect(countTris(a.root)).toBe(countTris(b.root));
    expect(a.stats.buildings).toBe(60);
    expect(countTris(a.root)).not.toBe(countTris(c.root));
  });
  it('카메라 8곳과 시간대를 바꾼다', () => {
    expect(SHOTS).toHaveLength(8);
    const pg = buildProvingGround(1), scene = new THREE.Scene(), cam = new THREE.PerspectiveCamera();
    const renderer = {setClearColor() {}};
    const bench = provingGroundBench(pg, cam, renderer, scene);
    bench.apply('aerial', 'night');
    expect(cam.position.y).toBe(220);
    expect(scene.fog).toBeTruthy();
    expect(pg.sun.intensity).toBeLessThan(1);
  });
});
