import {describe, expect, it} from 'vitest';
import {handleCall, handleCallAsync, toolName, toolsOf} from '../src/app/mcp.js';
import type {NativeCommandInfo} from '../../editor/native-bridge.js';

const cmd = (name: string, extra: Record<string, unknown> = {}): NativeCommandInfo =>
  ({name, description: name, plugin: 'p', schema: {type: 'object', properties: {}, ...extra} as NativeCommandInfo['schema']});
const list = [cmd('scene.create'), cmd('scene.tree', {'x-readonly': true}), cmd('mcp.set', {'x-human-only': true})];
const calls: [string, unknown, string][] = [];
const engine = {
  list: () => list,
  callAs: (name: string, args: unknown, origin: string) => {calls.push([name, args, origin]); return {ok: true as const, result: {done: name}};},
};

describe('에디터 MCP 다리', () => {
  it('도구 이름은 점을 _로, 사람만 부르는 명령은 빼고, 읽기 전용이면 읽는 것만', () => {
    expect(toolName('scene.create')).toBe('scene_create');
    expect(toolsOf(engine, false).map((t) => t.name)).toEqual(['scene_create', 'scene_tree']);
    expect(toolsOf(engine, true).map((t) => t.name)).toEqual(['scene_tree']);
    expect(JSON.stringify(toolsOf(engine, false)[1].inputSchema)).not.toContain('x-readonly');
  });
  it('부르기는 origin "mcp"로 같은 엔진 명령을 부른다', () => {
    expect(handleCall(engine, false, {type: 'call', id: 3, tool: 'scene_create', args: {name: 'a'}}))
      .toEqual({type: 'result', id: 3, ok: true, result: {done: 'scene.create'}});
    expect(calls.at(-1)).toEqual(['scene.create', {name: 'a'}, 'mcp']);
    expect(handleCall(engine, true, {type: 'call', id: 4, tool: 'scene_create', args: {}})).toMatchObject({ok: false});
    expect(handleCall(engine, false, {type: 'hello'})).toBeNull();
  });
  it('앱 훅: guard가 막으면 엔진을 부르지 않고, after가 까닭을 주면 실패로 답한다', async () => {
    const n = calls.length;
    const hooks = {guard: (c: string) => (c === 'scene.create' ? '막음' : null), after: async (c: string) => (c === 'scene.tree' ? '디스크에 못 씀' : null)};
    expect(handleCall(engine, false, {type: 'call', id: 5, tool: 'scene_create', args: {}}, hooks))
      .toEqual({type: 'result', id: 5, ok: false, error: 'scene.create: 막음'});
    expect(calls.length).toBe(n);
    expect(await handleCallAsync(engine, false, {type: 'call', id: 6, tool: 'scene_tree', args: {}}, hooks))
      .toEqual({type: 'result', id: 6, ok: false, error: 'scene.tree: 디스크에 못 씀'});
    expect(await handleCallAsync(engine, false, {type: 'call', id: 7, tool: 'scene_tree', args: {}}, {}))
      .toMatchObject({ok: true});
  });
  it('x-follow: 화면 저장처럼 프레임이 지나야 끝나는 명령은 뒤따르는 명령이 ready를 줄 때까지 기다린다', async () => {
    let polls = 0;
    const eng = {
      list: () => [cmd('view.screenshot', {'x-readonly': true, 'x-follow': {command: 'view.screenshot.get', args: {path: 'path'}, until: 'ready', frames: 10}}),
        cmd('view.screenshot.get', {'x-readonly': true})],
      callAs: (name: string, args: unknown) => {
        if (name === 'view.screenshot') return {ok: true as const, result: {path: 'a.png'}};
        expect(args).toEqual({path: 'a.png'});
        return {ok: true as const, result: ++polls < 3 ? {path: 'a.png', ready: false} : {path: 'a.png', ready: true, data: 'AAA', mimeType: 'image/png'}};
      },
    };
    const out = await handleCallAsync(eng, true, {type: 'call', id: 9, tool: 'view_screenshot', args: {}}, {}, async () => {});
    expect(out).toEqual({type: 'result', id: 9, ok: true, result: {path: 'a.png', ready: true, data: 'AAA', mimeType: 'image/png'}});
    expect(polls).toBe(3);
  });
});
