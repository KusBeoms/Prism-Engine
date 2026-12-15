// C++ 명령 다리: 가짜 C++ api(뷰어 카메라 명령을 흉내)로 TS 등록부·MCP 도구·되돌리기를 본다.
// 진짜 WASM과의 연결은 engine/tests/web/run_viewer_check.mjs가 브라우저에서 본다.
import {describe, expect, it} from 'vitest';
import {CommandRegistry} from '../kernel/commands.ts';
import {handleBridgeMessage, toolsOf} from '../editor/mcp-bridge.ts';
import {registerNativeCommands, wasmCommandApi} from '../editor/native-bridge.ts';

const undoSpec = {read: 'viewer.camera.get', write: 'viewer.camera.set'};
function fakeViewer() {
  const cam = {yaw: 40, pitch: 30, distance: 300, target: [0, 0, 0], fov: 55};
  const calls = [];
  const list = [
    {name: 'viewer.camera.get', description: '카메라', plugin: 'prism.viewer',
      schema: {type: 'object', properties: {}, additionalProperties: false, 'x-readonly': true}},
    {name: 'viewer.camera.set', description: '카메라 바꾸기', plugin: 'prism.viewer',
      schema: {type: 'object', additionalProperties: false, 'x-undo': undoSpec, properties: {
        yaw: {type: 'number'}, pitch: {type: 'number', minimum: 2, maximum: 89}, distance: {type: 'number'},
        target: {type: 'array', items: {type: 'number'}, minItems: 3, maxItems: 3}, fov: {type: 'number'}}}},
    {name: 'viewer.boom', description: '늘 실패', plugin: 'prism.viewer',
      schema: {type: 'object', properties: {}, additionalProperties: false}},
  ];
  const api = {
    list: () => list,
    call(name, args) {
      calls.push(name);
      if (name === 'viewer.camera.get') return {ok: true, result: structuredClone(cam)};
      if (name === 'viewer.camera.set') {Object.assign(cam, args); return {ok: true, result: structuredClone(cam)};}
      return {ok: false, error: 'C++에서 실패'};
    },
  };
  return {cam, calls, api};
}

describe('C++ 명령 다리', () => {
  it('C++ 명령을 TS 등록부에 올리고 읽기 전용 표시를 옮긴다', () => {
    const reg = new CommandRegistry();
    const {api} = fakeViewer();
    expect(registerNativeCommands(reg, api)).toEqual(['viewer.camera.get', 'viewer.camera.set', 'viewer.boom']);
    const info = Object.fromEntries(reg.list().map(c => [c.name, c]));
    expect(info['viewer.camera.get'].readonly).toBe(true);
    expect(info['viewer.camera.set'].readonly).toBe(false);
    expect(info['viewer.camera.get'].plugin).toBe('prism.native');
    expect(info['viewer.camera.set'].schema['x-undo']).toBeUndefined();
    // 두 번 올려도 겹치지 않는다
    expect(registerNativeCommands(reg, api)).toEqual([]);
  });

  it('MCP 도구로 불러 카메라를 바꾸고, 되돌리기로 돌아간다', () => {
    const reg = new CommandRegistry();
    const {api, cam} = fakeViewer();
    registerNativeCommands(reg, api);
    const tools = toolsOf(reg, false).map(t => t.name);
    expect(tools).toContain('viewer_camera_set');
    expect(toolsOf(reg, true).map(t => t.name)).toEqual(['viewer_camera_get']);

    const out = handleBridgeMessage(reg, false, {type: 'call', id: 1, tool: 'viewer_camera_set', args: {distance: 900}});
    expect(out).toMatchObject({type: 'result', id: 1, ok: true, result: {distance: 900}});
    expect(cam.distance).toBe(900);
    expect(reg.undo().ok).toBe(true);
    expect(cam.distance).toBe(300);

    // 읽기 전용 모드에서는 바꾸는 도구가 막힌다
    const blocked = handleBridgeMessage(reg, true, {type: 'call', id: 2, tool: 'viewer_camera_set', args: {distance: 1}});
    expect(blocked).toMatchObject({ok: false});
    expect(cam.distance).toBe(300);
  });

  it('스키마로 먼저 막고, C++ 오류는 그대로 돌려준다', () => {
    const reg = new CommandRegistry();
    const {api, calls} = fakeViewer();
    registerNativeCommands(reg, api);
    expect(reg.execute('viewer.camera.set', {pitch: 120}).ok).toBe(false);
    expect(calls).not.toContain('viewer.camera.set');
    const r = reg.execute('viewer.boom', {});
    expect(r).toEqual({ok: false, error: 'C++에서 실패'});
  });

  it('WASM 모듈의 C API를 감싼다(문자열 메모리를 풀어 준다)', () => {
    const heap = new Map();
    let next = 1;
    const alloc = s => {heap.set(next, s); return next++;};
    const freed = [];
    const m = {
      stringToNewUTF8: alloc,
      UTF8ToString: p => heap.get(p),
      _free: p => {freed.push(p); heap.delete(p);},
      _prism_string_free: p => {freed.push(p); heap.delete(p);},
      _prism_command_list: () => alloc(JSON.stringify([{name: 'a.b', tool: 'a_b', description: '', plugin: 'x', schema: {type: 'object', properties: {}}}])),
      _prism_command_call: (n, a) => {
        const name = heap.get(n), args = JSON.parse(heap.get(a));
        return alloc(JSON.stringify(name === 'a.b' ? {ok: true, result: args} : {ok: false, error: '모르는 명령'}));
      },
    };
    const api = wasmCommandApi(m);
    expect(api.list().map(c => c.name)).toEqual(['a.b']);
    expect(api.call('a.b', {x: 1})).toEqual({ok: true, result: {x: 1}});
    expect(api.call('c.d', {})).toEqual({ok: false, error: '모르는 명령'});
    expect(heap.size).toBe(0);  // 만든 문자열을 모두 풀었다
  });
  it('C++ 에디터 코어가 있으면 기록은 C++이 갖고, 부른 쪽(origin)을 넘긴다', () => {
    const cam = {distance: 300};
    const history = [];  // C++ 기록 흉내: 바꾼 명령마다 되돌릴 값
    const origins = [];
    const api = {
      list: () => [
        {name: 'viewer.camera.set', description: '', plugin: 'v', schema: {type: 'object', properties: {distance: {type: 'number'}}}},
        {name: 'viewer.camera.get', description: '', plugin: 'v', schema: {type: 'object', properties: {}, 'x-readonly': true}},
        {name: 'edit.undo', description: '', plugin: 'prism.editor', schema: {type: 'object', properties: {}, 'x-history': false}},
        {name: 'edit.history', description: '', plugin: 'prism.editor', schema: {type: 'object', 'x-readonly': true}},
        {name: 'scene.create', description: '', plugin: 'prism.editor', schema: {type: 'object', title: '노드 만들기',
          properties: {components: {type: 'object'}}}},
      ],
      call(name, args, origin) {
        origins.push(`${name}:${origin}`);
        if (name === 'edit.history') return {ok: true, result: {position: history.length}};
        if (name === 'edit.undo') {cam.distance = history.pop(); return {ok: true, result: {}};}
        if (name === 'viewer.camera.get') return {ok: true, result: {...cam}};
        if (name === 'viewer.camera.set') {
          if (args.distance !== cam.distance) history.push(cam.distance);
          cam.distance = args.distance; return {ok: true, result: {...cam}};
        }
        return {ok: true, result: {}};
      },
    };
    const reg = new CommandRegistry();
    registerNativeCommands(reg, api);
    expect(reg.list().find(c => c.name === 'scene.create').title).toBe('노드 만들기');
    // properties 없는 object 칸도 받는다
    expect(reg.execute('scene.create', {components: {tag: {}}}).ok).toBe(true);
    handleBridgeMessage(reg, false, {type: 'call', id: 1, tool: 'viewer_camera_set', args: {distance: 900}});
    expect(origins).toContain('viewer.camera.set:mcp');
    expect(history).toEqual([300]);
    expect(reg.undo('editor').ok).toBe(true);
    expect(cam.distance).toBe(300);
    expect(origins).toContain('edit.undo:editor');
    // 바뀐 것이 없으면(같은 값) TS 기록에 남기지 않는다
    reg.execute('viewer.camera.set', {distance: 300}, 'editor');
    expect(reg.undo('editor').ok).toBe(false);
  });

  it('WASM 모듈에 prism_command_call_as가 있으면 origin을 넘긴다', () => {
    const heap = new Map();
    let next = 1;
    const alloc = s => {heap.set(next, s); return next++;};
    const seen = [];
    const m = {
      stringToNewUTF8: alloc,
      UTF8ToString: p => heap.get(p),
      _free: p => heap.delete(p),
      _prism_string_free: p => heap.delete(p),
      _prism_command_list: () => alloc('[]'),
      _prism_command_call: () => alloc('{"ok":false,"error":"옛 길"}'),
      _prism_command_call_as: (n, a, o) => {seen.push(heap.get(o)); return alloc('{"ok":true,"result":1}');},
    };
    const api = wasmCommandApi(m);
    expect(api.call('a.b', {}, 'mcp')).toEqual({ok: true, result: 1});
    expect(seen).toEqual(['mcp']);
    expect(heap.size).toBe(0);
  });
});
