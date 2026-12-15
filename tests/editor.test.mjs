// @vitest-environment happy-dom
import * as THREE from 'three';
import {beforeAll, describe, expect, it} from 'vitest';
import {useThree} from '../gfx/three-compat.ts';
import {createEngine} from '../kernel/index.ts';
import {builtinPlugins} from '../plugins/index.ts';
import {openEditor} from '../editor/shell.ts';
import {effects} from '../gfx/graphics-effects.ts';

beforeAll(() => useThree(THREE));

const boot = () => {
  const scene = new THREE.Scene();
  const m = new THREE.Mesh(new THREE.BoxGeometry(), new THREE.MeshBasicMaterial()); m.name = 'tower'; scene.add(m);
  return createEngine({plugins: builtinPlugins, host: {scene, camera: () => new THREE.PerspectiveCamera()}, log() {}});
};
const tab = (ed, title) => [...ed.el.querySelectorAll('header button')].find(b => b.textContent === title);

describe('에디터 셸', () => {
  it('기본 패널과 플러그인 패널이 모두 탭으로 열리고 오류 없이 그려진다', () => {
    const engine = boot();
    const ed = openEditor(engine);
    const titles = [...ed.el.querySelectorAll('header button')].map(b => b.textContent);
    expect(titles.slice(0, 4)).toEqual(['명령', '기록', '프로파일러', 'MCP']);
    for (const p of engine.panels) expect(titles).toContain(p.title);
    for (const b of ed.el.querySelectorAll('header button')) {
      b.click();
      expect(ed.el.querySelector('.prism-body').textContent, b.textContent).not.toMatch(/패널 오류/);
    }
    ed.close();
    expect(document.querySelector('.prism-ed')).toBeNull();
    engine.dispose();
  });

  it('그래픽 패널의 칸을 바꾸면 명령이 불리고, Ctrl+Z로 되돌린다', () => {
    const engine = boot();
    const ed = openEditor(engine);
    tab(ed, '그래픽').click();
    const before = effects.bloom;
    const box = [...ed.el.querySelectorAll('.prism-body input[type=checkbox]')].find(i => i.closest('label')?.textContent.includes('블룸'));
    box.checked = !before;
    box.dispatchEvent(new Event('change', {bubbles: true}));
    box.dispatchEvent(new Event('input', {bubbles: true}));
    expect(effects.bloom).toBe(!before);
    expect(engine.commands.history().undo.at(-1).source).toBe('editor');
    window.dispatchEvent(new KeyboardEvent('keydown', {key: 'z', ctrlKey: true}));
    expect(effects.bloom).toBe(before);
    ed.close();
    engine.dispose();
  });

  it('장면 패널이 트리를 그리고 물체를 고르면 인스펙터가 뜬다', () => {
    const engine = boot();
    const ed = openEditor(engine);
    tab(ed, '장면').click();
    const row = [...ed.el.querySelectorAll('.prism-row')].find(r => r.textContent.startsWith('tower'));
    expect(row).toBeDefined();
    row.click();
    expect(ed.el.querySelector('.prism-body pre').textContent).toContain('"triangles": 12');
    ed.close();
    engine.dispose();
  });
});
