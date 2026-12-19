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
