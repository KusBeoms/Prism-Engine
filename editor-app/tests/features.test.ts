// UI API: 기능 모으기, 잘못된 기능 빼기, 저절로 만든 창, 그리고 기능끼리 서로 가져다 쓰지 않는지
import {readFileSync, readdirSync} from 'node:fs';
import * as path from 'node:path';
import {describe, expect, it, vi} from 'vitest';
import features from 'virtual:features';
import {commandPanel, defineFeature, EDITOR_API, type EditorApp, type EditorFeature} from '@prism/editor';
import {featureFiles} from '../features.mjs';
import {createPanel} from '../src/app/dock.js';
import {autoPanel, autoPanels, collect, menuItems} from '../src/app/registry.js';

const make = (id: string, more: Partial<EditorFeature> = {}) => defineFeature({id, api: EDITOR_API, ...more});
const panel = (id: string, more = {}) => ({id, title: id, create: () => ({element: document.createElement('div')}), ...more});

describe('기능 모으기', () => {
  it('들어 있는 기능이 모두 붙고, 작업 공간 배치가 예전과 같다', () => {
    const reg = collect(features);
    expect(reg.problems).toEqual([]);
    expect(reg.features.length).toBe(featureFiles().length);
    expect(reg.features.map((f) => f.id)).toContain('prism.ui');  // engine/plugins/ui/editor
    expect(reg.workspaces.map(({title, right, bottom, center}) => [title, right, bottom, center])).toEqual([
      ['편집', [], [], []],
      ['도시', ['f-city', 'f-world'], ['v-cells'], []],
      ['조명', ['f-light', 'f-env', 'f-material'], [], []],
      ['애니메이션', ['f-socket'], ['v-timeline', 'v-anim-graph', 'v-face', 'f-anim', 'f-audio', 'f-fx', 'f-water', 'f-fire'], []],
      ['성능', ['v-perf', 'f-perf', 'f-mcp'], [], []],
      ['게임', [], [], ['script-bench']],
      ['2D 화면', ['f-ui'], [], ['ui-bench']],
    ]);
  });

  it('판이 다르거나 이름이 겹치는 기능만 빼고 까닭을 남긴다', () => {
    const reg = collect([make('a', {panels: [panel('p')]}), make('old', {api: EDITOR_API + 1}), make('a'), make('b', {panels: [panel('p')]}), make('c', {panels: [panel('q')]})]);
    expect(reg.features.map((f) => f.id)).toEqual(['a', 'c']);
    expect(reg.panels.map((p) => p.id)).toEqual(['p', 'q']);
    expect(reg.problems).toHaveLength(3);
    expect(reg.problems[0]).toContain('UI API');
  });

  it('창 하나가 만들다 실패해도 그 창에만 까닭이 보인다', () => {
    const log = vi.spyOn(console, 'error').mockImplementation(() => {});
    const view = createPanel(panel('x', {create: () => {throw new Error('고장');}}), 'x', {} as EditorApp);
    expect(view.element.textContent).toContain('고장');
    expect(createPanel(undefined, '없는창', {} as EditorApp).element.textContent).toContain('없는창');
    log.mockRestore();
  });

  it('메뉴는 차례대로, 백의 자리가 바뀌면 줄', () => {
    const items = menuItems([{menu: 'm', label: 'c', order: 210}, {menu: 'm', label: 'a', order: 100}, {menu: 'm', label: 'b', order: 200}], (e) => ({label: e.label}));
    expect(items.map((i) => i.sep ? '-' : i.label)).toEqual(['a', '-', 'b', 'c']);
  });
});

describe('화면 코드가 없는 플러그인', () => {
  it('x-panel 명령이 있고 다루는 기능이 없으면 창이 저절로 생긴다', () => {
    const own = [commandPanel({id: 'f', title: 'f', prefixes: ['ui.screen.'], status: []})];
    const cmds = [{name: 'trees.grow', schema: {'x-panel': '나무'}}, {name: 'trees.cut', schema: {}}, {name: 'ui.file.set', schema: {'x-panel': true}}, {name: 'file.open', schema: {}}];
    expect(autoPanels(cmds, own).map((p) => [p.id, p.title, p.prefixes])).toEqual([['auto:trees', '나무', ['trees.']]]);
    // 저장된 배치에서 이름만으로 다시 만든다
    expect(autoPanel('auto:trees')?.prefixes).toEqual(['trees.']);
    expect(autoPanel('f-city')).toBeUndefined();
  });
});

describe('기능 경계', () => {
  it('기능은 @prism/editor와 자기 폴더, npm 패키지만 가져다 쓴다', () => {
    const bad: string[] = [];
    for (const index of [...featureFiles(), path.resolve('../engine/plugins/_template/editor/index.ts')]) {
      const dir = path.dirname(index);
      for (const f of readdirSync(dir, {recursive: true, encoding: 'utf8'}).filter((n) => n.endsWith('.ts')))
        for (const [, from] of readFileSync(path.join(dir, f), 'utf8').matchAll(/(?:from|import)\s*\(?\s*'([^']+)'/g)) {
          const inside = from.startsWith('.') && !path.relative(dir, path.resolve(dir, path.dirname(f), from)).startsWith('..');
          if (!inside && (from.startsWith('.') || from.startsWith('/') || from.startsWith('virtual:'))) bad.push(`${path.relative('..', path.join(dir, f))} → ${from}`);
        }
    }
    expect(bad).toEqual([]);
  });
});
