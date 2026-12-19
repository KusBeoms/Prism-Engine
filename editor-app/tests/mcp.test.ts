import {describe, expect, it} from 'vitest';
import {handleCall, toolName, toolsOf} from '../src/app/mcp.js';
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
});
