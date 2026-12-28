// 편집이 끊기지 않게: 노드를 고칠 때마다 온 에셋이나 온 명령 목록을 다시 읽지 않는다.
import {afterEach, beforeEach, describe, expect, it, vi} from 'vitest';
import type {NativeCommandInfo} from '../../editor/native-bridge.js';
import type {EditorApp} from '../src/api/index.js';
import {makeEngine, type EngineFs} from '../src/app/engine.js';
import {handleCallAsync, toolsOf} from '../src/app/mcp.js';
import {changedTopics, Topics, type ChangeStamp, type EditorTopics} from '../src/app/topics.js';
import {assetsPanel} from '../src/features/assets/assets.js';

const stamp = (o: Partial<ChangeStamp> = {}): ChangeStamp => ({revision: 1, active: '씬 1', scenes: 1, selection: [],
  history: {position: 0, size: 0}, log: 0, dirty: false, assets: 1, commands: 1, ...o});

describe('에셋 창', () => {
  let seen: ((list: {isIntersecting: boolean}[]) => void)[] = [];
  beforeEach(() => {
    vi.useFakeTimers();
    seen = [];
    vi.stubGlobal('IntersectionObserver', class {
      constructor(cb: (list: {isIntersecting: boolean}[]) => void) {seen.push(cb);}
      observe() {}
      disconnect() {}
    });
  });
  afterEach(() => {vi.useRealTimers(); vi.unstubAllGlobals();});

  const open = () => {
    const calls: [string, unknown][] = [];
    let last = stamp();
    const items = [{id: 'a'.repeat(32), kind: 'mesh', name: '바퀴', folder: '차', path: ''}];
    const topics = new Topics<EditorTopics>();
    const ctx = {topics, engine: () => ({tryCall: (name: string, args: unknown) => {
      calls.push([name, args]);
      return {ok: true, result: {root: '', folders: ['', '차'], items}};
    }})} as unknown as EditorApp;
    const view = assetsPanel(ctx);
    const change = (o: Partial<ChangeStamp>) => {
      const next = {...last, ...o};
      for (const t of changedTopics(last, next)) topics.emit(t, next as never);
      last = next;
    };
    return {calls, items, view, change, lists: () => calls.filter(([n]) => n === 'asset.list')};
  };

  it('열 때 한 번에 읽는다: 폴더 나무와 타일이 같은 결과에서 나온다', () => {
    const p = open();
    expect(p.lists()).toEqual([['asset.list', {kind: 'all', query: ''}]]);
    expect(p.view.element.querySelectorAll('[role=treeitem]')).toHaveLength(2);
    expect(p.view.element.querySelectorAll('.pr-asset-tile')).toHaveLength(1);
    p.view.dispose?.();
  });
  it('노드를 옮기고 되돌리는 동안에는 다시 읽지 않는다', () => {
    const p = open();
    for (let i = 1; i <= 50; ++i) p.change({revision: i + 1, history: {position: i, size: i}, dirty: true});
    p.change({revision: 60, history: {position: 49, size: 50}});
    vi.advanceTimersByTime(5000);
    expect(p.lists()).toHaveLength(1);
    p.view.dispose?.();
  });
  it('에셋이 달라지면 읽는다. 잇달아 달라지면 멈춘 뒤 한 번', () => {
    const p = open();
    for (let i = 2; i < 30; ++i) {p.change({assets: i}); vi.advanceTimersByTime(16);}
    expect(p.lists()).toHaveLength(1);
    vi.advanceTimersByTime(1000);
    expect(p.lists()).toHaveLength(2);
    p.view.dispose?.();
  });
  it('가려진 동안에는 읽지 않고, 다시 보일 때 달라졌으면 읽는다', () => {
    const p = open();
    const eye = (on: boolean) => seen.forEach((f) => f([{isIntersecting: on}]));
    eye(false);
    p.change({assets: 2});
    vi.advanceTimersByTime(1000);
    expect(p.lists()).toHaveLength(1);
    eye(true);
    expect(p.lists()).toHaveLength(2);
    eye(false);
    eye(true);
    expect(p.lists()).toHaveLength(2);
    p.view.dispose?.();
  });
  it('다시 읽어도 목록이 그대로면 타일을 갈아 끼우지 않는다', () => {
    const p = open();
    const tile = p.view.element.querySelector('.pr-asset-tile');
    p.change({assets: 2});
    vi.advanceTimersByTime(1000);
    expect(p.lists()).toHaveLength(2);
    expect(p.view.element.querySelector('.pr-asset-tile')).toBe(tile);
    p.items.push({...p.items[0], id: 'b'.repeat(32), name: '문'});
    p.change({assets: 3});
    vi.advanceTimersByTime(1000);
    expect(p.view.element.querySelectorAll('.pr-asset-tile')).toHaveLength(2);
    p.view.dispose?.();
  });
  it('타일을 끄는 동안에는 놓을 자리와 타일을 바꾸지 않고, 놓은 뒤에 읽는다', () => {
    const p = open();
    const tile = p.view.element.querySelector('.pr-asset-tile')!;
    p.items.push({...p.items[0], id: 'b'.repeat(32), name: '문'});
    p.change({assets: 2});  // 끌기 전에 달라져 곧 읽을 참이었다
    tile.dispatchEvent(new Event('dragstart', {bubbles: true}));
    vi.advanceTimersByTime(1000);
    p.change({assets: 3});
    vi.advanceTimersByTime(1000);
    expect(p.lists()).toHaveLength(1);
    expect(p.view.element.querySelector('.pr-asset-tile')).toBe(tile);
    tile.dispatchEvent(new Event('dragend', {bubbles: true}));
    expect(p.lists()).toHaveLength(2);
    expect(p.view.element.querySelectorAll('.pr-asset-tile')).toHaveLength(2);
    p.view.dispose?.();
  });
});

describe('명령 목록', () => {
  const cmd = (name: string): NativeCommandInfo => ({name, description: name, plugin: 'p', schema: {type: 'object', properties: {}} as NativeCommandInfo['schema']});
  const make = () => {
    let asked = 0, next = '';
    const commands = [cmd('scene.tree'), cmd('scene.create')];
    const engine = makeEngine({list: () => {++asked; return [...commands];}, call: () => ({ok: true, result: {}})}, {} as EngineFs, () => next);
    return {engine, commands, asked: () => asked, poll: (o: Partial<ChangeStamp>) => {next = JSON.stringify(stamp(o)); engine.poll(); next = '';}};
  };

  it('MCP로 몇 번을 불러도 명령이 그대로면 한 번만 묻는다', async () => {
    const e = make();
    e.poll({});
    for (let i = 0; i < 20; ++i) {
      e.poll({revision: i});
      expect(await handleCallAsync(e.engine, false, {type: 'call', id: i, tool: 'scene_create', args: {}})).toMatchObject({ok: true});
    }
    expect(e.asked()).toBe(1);
    expect(toolsOf(e.engine, false)).toBe(toolsOf(e.engine, false));
    expect(toolsOf(e.engine, true)).not.toBe(toolsOf(e.engine, false));
  });
  it('플러그인이 붙어 번호가 오르면 다시 묻는다', () => {
    const e = make();
    e.poll({});
    expect(e.engine.list()).toHaveLength(2);
    e.commands.push(cmd('new.command'));
    expect(e.engine.list()).toHaveLength(2);
    e.poll({commands: 2});
    expect(e.engine.list()).toHaveLength(3);
    expect(toolsOf(e.engine, false).map((t) => t.name)).toContain('new_command');
  });
  it('번호를 모르면 부를 때마다 묻는다', () => {
    const e = make();
    e.engine.list();
    e.engine.list();
    e.poll({commands: undefined});
    e.engine.list();
    expect(e.asked()).toBe(3);
  });
});
