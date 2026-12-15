import * as THREE from 'three';
import * as THREE128 from 'three-r128';
import {afterEach, describe, expect, it} from 'vitest';
import {useThree} from '../gfx/three-compat.ts';
import {getSurface, listSurfaces, packTable, paletteSlot, PAL_NAMES, resetMaterialTable, setSurface, slotsFromColors, TABLE_SIZE} from '../gfx/material-table.ts';
import {rgb, PAL} from '../kit/palette.ts';
import {applyPrismMaterial, createPrismMaterial, restoreMaterials} from '../gfx/prism-material.ts';
import {buildProvingGround} from '../kit/proving-ground.ts';
import {createEngine} from '../kernel/index.ts';
import {builtinPlugins} from '../plugins/index.ts';

afterEach(() => resetMaterialTable());

describe('팔레트 재질 표', () => {
  it('팔레트 32색 + 기본값 한 칸', () => {
    expect(TABLE_SIZE).toBe(33);
    expect(listSurfaces()).toHaveLength(33);
    expect(getSurface('steel').metallic).toBe(1);
  });
  it('정점색에서 팔레트 칸을 찾는다', () => {
    PAL_NAMES.forEach((n, i) => expect(paletteSlot(...rgb(PAL[n]))).toBe(i + 1));
    expect(paletteSlot(0.123, 0.987, 0.555)).toBe(0);
    const [r, g, b] = rgb(PAL.brick);
    expect([...slotsFromColors([r, g, b, 0.5, 0.01, 0.99], 2)]).toEqual([PAL_NAMES.indexOf('brick') + 1, 0]);
  });
  it('값은 0..1로 자르고 표에 반영된다', () => {
    setSurface('brick', {roughness: 3, metallic: -1, emissive: 2});
    const s = getSurface('brick');
    expect([s.roughness, s.metallic, s.emissive]).toEqual([1, 0, 2]);
    const t = packTable(), i = PAL_NAMES.indexOf('brick') + 1;
    expect([...t.slice(i * 4, i * 4 + 4)]).toEqual([1, 0, s.reflectance, 2]);
  });
});

describe('PrismMaterial', () => {
  for (const [label, ns, legacy] of [['최신', THREE, false], ['r128', THREE128, true]]) {
    it(`${label} three로 만들어지고 광원 단위를 맞춘다`, () => {
      useThree(ns);
      const h = createPrismMaterial({});
      expect(h.material.isShaderMaterial).toBe(true);
      expect(h.material.lights).toBe(true);
      expect('PRISM_LEGACY_LIGHTS' in h.material.defines).toBe(legacy);
      expect(h.material.fragmentShader).toContain('prismDirectLightSplit');
      expect(h.material.fragmentShader).toContain(legacy ? 'encodings_fragment' : 'colorspace_fragment');
      expect(h.material.uniforms.uPrismTable.value).toHaveLength(TABLE_SIZE);
      setSurface('stone', {roughness: 0.123});
      h.sync();
      expect(h.material.uniforms.uPrismTable.value[PAL_NAMES.indexOf('stone') + 1].x).toBeCloseTo(0.123, 6);
      h.setDebug('normal');
      expect(h.material.uniforms.uPrismDebug.value).toBe(2);
    });
  }
  it('시험장의 정점색 재질만 바꾸고 되돌린다', () => {
    useThree(THREE);
    const pg = buildProvingGround(1), h = createPrismMaterial();
    const before = [];
    pg.root.traverse(o => o.isMesh && before.push(o.material));
    const n = applyPrismMaterial(pg.root, h);
    expect(n).toBeGreaterThan(0);
    let glow = 0;
    pg.root.traverse(o => {
      if (!o.isMesh) return;
      if (o.material === h.material) expect(o.geometry.attributes.prismMat.count).toBe(o.geometry.attributes.position.count);
      else glow++;
    });
    expect(glow).toBeGreaterThan(0); // 빛나는 Basic 재질은 그대로
    expect(restoreMaterials(pg.root)).toBe(n);
    const after = [];
    pg.root.traverse(o => o.isMesh && after.push(o.material));
    expect(after).toEqual(before);
  });
});

describe('prism.material 플러그인', () => {
  it('명령으로 값을 바꾸고 되돌린다, 켜기·끄기도 되돌린다', () => {
    useThree(THREE);
    const scene = new THREE.Scene(), pg = buildProvingGround(2);
    scene.add(pg.root);
    const engine = createEngine({plugins: builtinPlugins, host: {scene}});
    const ex = (n, i) => engine.commands.execute(n, i);
    expect(ex('material.set', {name: 'glass', roughness: 0.4}).ok).toBe(true);
    expect(ex('material.get', {name: 'glass'}).result.roughness).toBe(0.4);
    ex('history.undo');
    expect(ex('material.get', {name: 'glass'}).result.roughness).toBeCloseTo(0.06, 6);
    expect(ex('material.set', {name: 'nope', roughness: 1}).ok).toBe(false);
    const on = ex('material.apply', {on: true});
    expect(on.result.meshes).toBeGreaterThan(0);
    expect(ex('material.status').result).toMatchObject({on: true, meshes: on.result.meshes});
    ex('history.undo');
    expect(ex('material.status').result).toMatchObject({on: false, meshes: 0});
    expect(ex('material.debugView', {view: 'roughness'}).ok).toBe(true);
    expect(ex('material.debugView', {view: 'bogus'}).ok).toBe(false);
  });
});
