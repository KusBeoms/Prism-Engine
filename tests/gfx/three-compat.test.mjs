// three-compat가 r128과 최신 three 양쪽에서 같은 결과를 내는지 본다(GPU 없이 되는 부분만).
import {afterEach, describe, expect, it, vi} from 'vitest';
import * as r128 from 'three-r128';
import * as latest from 'three';

const versions = [['r128', r128], ['latest', latest]];

async function fresh(ns, colorMode = 'legacy') {
  vi.resetModules();
  delete globalThis.THREE;
  const cs = await import('../../kit/color-space.ts');
  cs.setColorMode(colorMode);
  const compat = await import('../../gfx/three-compat.ts');
  compat.useThree(ns);
  return {compat, cs};
}

afterEach(() => { delete globalThis.THREE; });

describe.each(versions)('three-compat on %s', (label, ns) => {
  it('useThree가 전역 THREE를 채운다', async () => {
    const {compat} = await fresh(ns);
    expect(globalThis.THREE).toBe(ns);
    expect(compat.threeRevision()).toBe(parseInt(ns.REVISION, 10));
  });

  it('출력 색 공간을 버전에 맞는 필드로 정한다', async () => {
    const {compat} = await fresh(ns);
    const renderer = label === 'r128' ? {outputEncoding: 0} : {outputColorSpace: ''};
    compat.setOutputSRGB(renderer, true);
    if (label === 'r128') expect(renderer.outputEncoding).toBe(ns.sRGBEncoding);
    else expect(renderer.outputColorSpace).toBe(ns.SRGBColorSpace);
    compat.setOutputSRGB(renderer, false);
    if (label === 'r128') expect(renderer.outputEncoding).toBe(ns.LinearEncoding);
    else expect(renderer.outputColorSpace).toBe(ns.LinearSRGBColorSpace);
  });

  it('planeGeometry와 markLinear', async () => {
    const {compat} = await fresh(ns);
    const g = compat.planeGeometry(2, 2);
    expect(g.attributes.position.count).toBe(4);
    const tex = new ns.Texture();
    compat.markLinear(tex);
    if (label === 'r128') expect(tex.encoding).toBe(ns.LinearEncoding);
    else expect(tex.colorSpace).toBe(ns.LinearSRGBColorSpace);
  });

  it('legacy 모드에서는 setHex가 hex를 그대로 쓴다(지금 화면 유지)', async () => {
    await fresh(ns, 'legacy');
    const c = new ns.Color().setHex(0x808080);
    expect(c.r).toBeCloseTo(128 / 255, 6);
  });

  it('srgb 모드에서 three의 setHex와 팔레트 굽기가 같은 선형 값을 낸다', async () => {
    const {cs} = await fresh(ns, 'srgb');
    const [r] = cs.paletteLinear(0x808080);
    expect(r).toBeCloseTo(0.2158605, 5);
    if (label !== 'r128') expect(new ns.Color().setHex(0x808080).r).toBeCloseTo(r, 5);
  });

  it('광원 세기 배율: r155 이후는 π, useLegacyLights가 있으면 1', async () => {
    const {compat} = await fresh(ns);
    const rev = parseInt(ns.REVISION, 10);
    expect(compat.lightScale()).toBe(rev < 155 ? 1 : Math.PI);
    if (rev >= 155) expect(compat.lightScale({useLegacyLights: false})).toBe(1);
  });

  it('kit 프리미티브와 merge가 이 버전에서 지오메트리를 만든다', async () => {
    await fresh(ns);
    const prim = await import('../../kit/prim.ts');
    const merge = await import('../../kit/merge.ts');
    const g = merge.mergePlaced([{g: prim.box(1, 2, 3, 0xff0000)}, {g: prim.cyl(1, 2, 0x00ff00), x: 3}]);
    expect(g.attributes.position.count).toBeGreaterThan(36);
    expect(merge.geoStats(g).tris).toBe(g.attributes.position.count / 3);
    // 정점색은 legacy 모드에서 hex/255
    expect(g.attributes.color.array[0]).toBeCloseTo(1, 6);
  });
});
