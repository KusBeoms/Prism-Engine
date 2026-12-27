// 게임 스크립트의 에디터 쪽: 바꿔 넣기, 파일 이름, 오류 자리, 패드, 예제 게임의 글
import {describe, expect, it, vi} from 'vitest';
import {tsToJs, type Engine} from '@prism/editor';
import {errorPlace, freeName} from '../src/features/script/bench.js';
import {debugView, stepOf, whereText, type DebugState} from '../src/features/script/debug.js';
import {EXAMPLE_SCREEN, EXAMPLE_SCRIPTS} from '../src/features/script/example.js';
import {HUNT_SCREEN, HUNT_SCRIPTS, TEAM_SCREEN, TEAM_SCRIPTS} from '../src/features/script/example-ai.js';
import {DRIVE_SCREEN, DRIVE_SCRIPTS} from '../src/features/script/example-drive.js';
import {ONLINE_SCREEN, ONLINE_SCRIPTS} from '../src/features/script/example-online.js';
import {SOCCER_SCREEN, SOCCER_SCRIPTS} from '../src/features/script/example-soccer.js';
import {ScriptService} from '../src/features/script/service.js';
import {PadSeats, padEvents, parseError} from '../src/player/runtime.js';

function fakeEngine(files: Record<string, string>) {
  const calls: string[] = [];
  const engine = {
    before: new Set<(c: string) => void>(),
    tryCall(name: string, args: {path: string; text: string}) {
      calls.push(name);
      if (name === 'script.list')
        return {ok: true, result: {blocked: false, files: Object.keys(files).filter((p) => p.endsWith('.ts')).map((path) => ({path, compiled: path.replace(/ts$/, 'js') in files}))}};
      if (name === 'script.file.get') return {ok: true, result: {text: files[args.path]}};
      if (name === 'script.file.compiled') files[args.path] = args.text;
      if (name === 'script.get') return {ok: true, result: {files: {...files}}};
      return {ok: true, result: {}};
    },
  };
  return {engine: engine as unknown as Engine, calls};
}

describe('게임 스크립트', () => {
  it('JS가 없는 .ts만 바꾸고, 시작과 저장 바로 전에도 바꾼다', () => {
    const files: Record<string, string> = {'a.ts': 'export const n: number = 1;\n', 'b.ts': 'x', 'b.js': 'x'};
    const {engine} = fakeEngine(files);
    const s = new ScriptService(engine, async () => null, () => {});
    expect(s.compile()).toBe(1);
    expect(files['a.js']).toContain('const n = 1');
    expect(files['b.js']).toBe('x');
    s.start();
    delete files['a.js'];
    engine.before.forEach((f) => f('scene.set'));
    expect(files['a.js']).toBeUndefined();
    engine.before.forEach((f) => f('play.start'));
    expect(files['a.js']).toContain('const n = 1');
  });

  it('틀린 글은 한 번만 알리고, 고치면 다시 바꾼다', () => {
    const files: Record<string, string> = {'a.ts': 'const = ;'};
    const notify = vi.fn();
    const s = new ScriptService(fakeEngine(files).engine, async () => null, notify);
    s.compile();
    s.compile();
    expect(notify).toHaveBeenCalledTimes(1);
    files['a.ts'] = 'export {};';
    expect(s.compile()).toBe(1);
  });

  it('글이 바뀐 때만 디스크에 쓴다', () => {
    const files: Record<string, string> = {'a.js': '1'};
    const sync = vi.fn(async () => null);
    const s = new ScriptService(fakeEngine(files).engine, sync, () => {});
    s.onHistory();
    s.onHistory();
    expect(sync).not.toHaveBeenCalled();
    files['a.js'] = '2';
    s.onHistory();
    expect(sync).toHaveBeenCalledTimes(1);
  });

  it('파일 이름과 오류 자리', () => {
    expect(freeName('player.ts', [])).toBe('player.ts');
    expect(freeName('player.ts', ['player.ts', 'player-2.ts'])).toBe('player-3.ts');
    expect(errorPlace('lib/a.ts:12: 없는 값')).toEqual({path: 'lib/a.ts', line: 12});
    expect(errorPlace('시간을 넘김')).toBeNull();
    expect(parseError({node: 4, message: 'a.ts:3: 까닭'})).toEqual({file: 'a.ts', line: 3, message: '까닭', node: 4});
    expect(parseError({node: 0, message: '메모리'})).toEqual({message: '메모리'});
  });

  it('패드는 달라진 것만, 가운데 떨림은 0으로', () => {
    const last = new Map<string, number>();
    const pad = (b0: number, x: number) => ({buttons: [{value: b0}] as unknown as GamepadButton[], axes: [x]});
    expect(padEvents(pad(1, 0.05), last)).toEqual([['pad', 0, 1, 0]]);
    expect(padEvents(pad(1, -0.8), last)).toEqual([['axis', 0, -0.8, 0]]);
    expect(padEvents(null, last)).toEqual([['pad', 0, 0, 0], ['axis', 0, 0, 0]]);
  });

  it('패드 넷은 자리 넷에 앉고, 뽑힌 자리는 다시 꽂은 패드가 채운다', () => {
    const pad = (index: number, b0 = 0) => ({index, connected: true, mapping: 'standard' as const, buttons: [{value: b0}] as unknown as GamepadButton[], axes: [0]});
    const seats = new PadSeats();
    expect(seats.poll([pad(0), null, pad(2, 1)])).toEqual([['plug', 0, 1], ['plug', 1, 1], ['pad', 0, 1, 1]]);
    expect(seats.poll([null, null, pad(2, 1)])).toEqual([['plug', 0, 0]]);
    expect(seats.poll([pad(0, 1), null, pad(2, 1)])).toEqual([['plug', 0, 1], ['pad', 0, 1, 0]]);
    expect(seats.poll([pad(0, 1), pad(1), pad(2, 1), pad(3), pad(4, 1)])).toEqual([['plug', 2, 1], ['plug', 3, 1]]);
  });

  it('예제 게임의 TS가 모두 바뀐다', () => {
    for (const [p, t] of [...Object.entries(EXAMPLE_SCRIPTS), ...Object.entries(SOCCER_SCRIPTS), ...Object.entries(TEAM_SCRIPTS), ...Object.entries(HUNT_SCRIPTS), ...Object.entries(DRIVE_SCRIPTS), ...Object.entries(ONLINE_SCRIPTS), ['online.ts', ONLINE_SCREEN['app.ts']], ['drive.ts', DRIVE_SCREEN['app.ts']], ['team.ts', TEAM_SCREEN['app.ts']], ['hunt.ts', HUNT_SCREEN['app.ts']], ['app.ts', EXAMPLE_SCREEN['app.ts']], ['hud.ts', SOCCER_SCREEN['app.ts']]]) expect(tsToJs(t, p)).not.toMatch(/: (GameNode|Vec3|number|string)\b/);
  });
});

describe('디버거 칸', () => {
  const stopped = {file: 'a.ts', line: 7, hit: true, step: 1, steps: 9, cut: false,
    stack: [{name: 'update', file: 'a.ts', line: 7}], vars: [{name: 'speed', kind: 'local' as const, value: '10'}]};

  it('누른 줄에 중단점을 걸고 빼고, 멈추면 그 줄을 열고, 키로 옮긴다', () => {
    const state: DebugState = {breakpoints: [], running: true, armed: true, stopped: null};
    const calls: [string, unknown][] = [];
    const go = vi.fn();
    const view = debugView((name, args) => {
      calls.push([name, args]);
      const a = args as {path: string; line: number; on: boolean};
      if (name === 'script.debug.break') state.breakpoints = a.on ? [{path: a.path, line: a.line, at: a.line + 1}] : [];
      return structuredClone(state);
    }, go, () => {});
    view.toggle('a.ts', 6);
    expect(view.points('a.ts')).toEqual([7]);
    expect(view.points('b.ts')).toEqual([]);
    expect(view.element.hidden).toBe(false);
    expect(view.element.querySelector<HTMLButtonElement>('[data-step=over]')!.disabled).toBe(true);
    state.stopped = stopped;
    view.update();
    view.update();
    expect(go).toHaveBeenCalledTimes(1);
    expect(go).toHaveBeenCalledWith('a.ts', 7);
    expect(view.element.querySelector('.pr-debug-vars')!.textContent).toBe('speed10');
    view.element.querySelector<HTMLButtonElement>('[data-step=into]')!.click();
    expect(calls.at(-1)).toEqual(['script.debug.step', {kind: 'into'}]);
    view.toggle('a.ts', 7);  // 옮겨 걸린 줄을 눌러도 빠진다
    expect(calls.at(-1)).toEqual(['script.debug.break', {path: 'a.ts', line: 6, on: false}]);
    expect(stepOf({key: 'F11', shiftKey: true})).toBe('out');
    expect(stepOf({key: 'F10', shiftKey: false, ctrlKey: true})).toBeNull();
    expect(whereText({...state, breakpoints: [{path: 'a.ts', line: 1, at: 0}], armed: false, stopped: null})).toContain('다시 시작');
  });
});
