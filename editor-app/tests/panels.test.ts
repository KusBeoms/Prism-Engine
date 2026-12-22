import {describe, expect, it} from 'vitest';
import {flatten, kindOf, parentMap, rangeIds, visibleRange, withAncestors, type TreeNode} from '../src/app/panels/outliner-model.js';
import {clamp, fieldKind, fromHex, toHex} from '../src/app/panels/inspector.js';

const n = (id: number, name: string, children: TreeNode[] = [], extra: Partial<TreeNode> = {}): TreeNode =>
  ({id, name, components: ['transform'], children, ...extra});
const tree = [n(1, '가', [n(2, '나', [n(3, '다')]), n(4, '라')]), n(5, '마', [], {hidden: true})];

describe('아웃라이너 자료', () => {
  it('펼친 노드만 자식을 보이고, 찾는 중에는 조상을 모두 펼친다', () => {
    expect(flatten(tree, new Set()).map((r) => r.name)).toEqual(['가', '마']);
    expect(flatten(tree, new Set([1])).map((r) => `${r.depth}${r.name}`)).toEqual(['0가', '1나', '1라', '0마']);
    const parents = parentMap(tree);
    expect(parents.get(3)).toBe(2);
    const filter = withAncestors([3], parents);
    expect([...filter].sort()).toEqual([1, 2, 3]);
    expect(flatten(tree, new Set(), filter).map((r) => r.name)).toEqual(['가', '나', '다']);
    expect(flatten(tree, new Set())[1].hidden).toBe(true);
  });
  it('Shift 범위, 보이는 줄 범위, 종류', () => {
    const rows = flatten(tree, new Set([1, 2]));
    expect(rangeIds(rows, 4, 2)).toEqual([2, 3, 4]);
    expect(rangeIds(rows, 99, 2)).toEqual([2]);
    expect(visibleRange(1600, 320, 16, 100000, 0)).toEqual([100, 120]);
    expect(visibleRange(0, 320, 16, 5)).toEqual([0, 5]);
    expect(kindOf(['transform', 'light'])).toBe('light');
    expect(kindOf([])).toBe('folder');
  });
});

describe('인스펙터 칸', () => {
  it('스키마로 칸 종류를 고른다', () => {
    expect(fieldKind({type: 'boolean'}, true)).toBe('bool');
    expect(fieldKind({type: 'integer'}, 1)).toBe('number');
    expect(fieldKind({type: 'string', enum: ['a', 'b']}, 'a')).toBe('enum');
    expect(fieldKind({type: 'array', items: {type: 'number'}, minItems: 3, maxItems: 3}, [0, 0, 0])).toBe('vector');
    expect(fieldKind({type: 'array', items: {type: 'number'}, maxItems: 3, 'x-widget': 'color'}, [1, 0, 0])).toBe('color');
    expect(fieldKind(undefined, [1, 2, 3])).toBe('vector');
    expect(fieldKind(undefined, {a: 1})).toBe('json');
  });
  it('색 바꾸기와 범위 맞추기', () => {
    expect(toHex([1, 0.5, 0])).toBe('#ff8000');
    expect(fromHex('#ff8000', [0, 0, 0])).toEqual([1, 0.502, 0]);
    expect(fromHex('#000000', [0, 0, 0, 0.5])).toEqual([0, 0, 0, 0.5]);
    expect(clamp(5.6, {type: 'integer', maximum: 4})).toBe(4);
    expect(clamp(-1, {minimum: 0})).toBe(0);
  });
});

import {folderRows} from '../src/app/panels/assets.js';
import {keyString} from '../src/app/shell.js';

describe('에셋 폴더와 키 글', () => {
  it('폴더 목록을 나무 줄로', () => {
    expect(folderRows(['', '가구/의자', '가구', '가구'])).toEqual([['', 0, '전체'], ['가구', 1, '가구'], ['가구/의자', 2, '의자']]);
  });
  it('키 이벤트를 엔진 키맵 글로(맥 Cmd는 Ctrl)', () => {
    expect(keyString(new KeyboardEvent('keydown', {key: 'd', code: 'KeyD', metaKey: true}))).toBe('Ctrl+D');
    expect(keyString(new KeyboardEvent('keydown', {key: 'Delete', code: 'Delete', ctrlKey: true, shiftKey: true}))).toBe('Ctrl+Shift+Delete');
    expect(keyString(new KeyboardEvent('keydown', {key: '!', code: 'Digit1', ctrlKey: true, shiftKey: true}))).toBe('Ctrl+Shift+1');
  });
});

describe('MCP 사람 확인 칸과 오른쪽 클릭 메뉴', () => {
  it('기다리는 AI 요청마다 승인·거절 단추가 그 명령을 부른다', async () => {
    const {mcpPendingBox} = await import('../src/app/panels/features.js');
    const calls: [string, unknown][] = [];
    let pending = [{id: 7, title: '노드 만들기', command: 'scene.create', args: {}, seconds_ago: 3}];
    const engine = {
      tryCall(name: string, args: unknown) {
        calls.push([name, args]);
        if (name === 'mcp.pending') return {ok: true, result: {pending}};
        if (name === 'mcp.approve') pending = [];
        return {ok: true, result: {}};
      },
    };
    let refreshed = 0;
    const box = mcpPendingBox({engine: () => engine as never, topics: null as never}, () => {refreshed++;})!;
    expect(box.textContent).toContain('노드 만들기');
    const [approve] = [...box.querySelectorAll('button')];
    approve.click();
    expect(calls.at(-1)).toEqual(['mcp.approve', {id: 7}]);
    expect(refreshed).toBe(1);
    expect(mcpPendingBox({engine: () => engine as never, topics: null as never}, () => {})!.textContent).toContain('기다리는 AI 요청이 없음');
  });

  it('오른쪽 클릭 메뉴는 context.commands를 보이고, 인자 없는 명령은 바로 부른다', async () => {
    const {openContextMenu} = await import('../src/app/panels/context-menu.js');
    const calls: string[] = [];
    const engine = {
      list: () => [],
      tryCall(name: string) {
        calls.push(name);
        if (name === 'context.commands') return {ok: true, result: {on: 'node', commands: [{name: 'scene.duplicate', title: '복제', keys: ['Ctrl+D']}]}};
        return {ok: true, result: {}};
      },
    };
    let done = false;
    const menu = openContextMenu(engine as never, 10, 20, () => {done = true;})!;
    expect(menu.textContent).toContain('복제');
    menu.querySelector<HTMLButtonElement>('[data-command="scene.duplicate"]')!.click();
    expect(calls).toEqual(['context.commands', 'scene.duplicate']);
    expect(done).toBe(true);
    expect(document.querySelector('.pr-context-menu')).toBeNull();
  });
});

import {enumLabels, shortTitle, sliderStep} from '../src/app/panels/controls.js';
import {clockText} from '../src/app/panels/environment.js';

describe('값 칸과 환경 패널', () => {
  it('이름과 고를 것을 스키마 제목에서', () => {
    expect(shortTitle('구름 덮임 (0 맑음, 1 흐림)')).toBe('구름 덮임');
    expect(shortTitle('기온(°C)')).toBe('기온(°C)');
    expect(enumLabels({enum: ['rain', 'sleet', 'snow'], title: '내리는 것 (비, 진눈깨비, 눈)'})).toEqual(['비', '진눈깨비', '눈']);
    expect(enumLabels({enum: ['a', 'b'], title: '방식 (설명)'})).toEqual(['a', 'b']);
  });
  it('막대 단위와 시각 글', () => {
    expect(sliderStep(0, 1)).toBe(0.005);
    expect(sliderStep(-90, 90)).toBe(0.5);
    expect(sliderStep(1, 8, true)).toBe(1);
    expect(clockText(13.5)).toBe('13:30');
    expect(clockText(24)).toBe('23:59');
  });
});
