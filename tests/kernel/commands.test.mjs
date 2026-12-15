import {describe, expect, it} from 'vitest';
import {CommandRegistry, toolName} from '../../kernel/commands.ts';
import {validate} from '../../kernel/schema.ts';

function counter() {
  const state = {v: 0};
  const reg = new CommandRegistry(() => reg.t);
  reg.t = 0;
  reg.register('test', {
    name: 'counter.set', title: '값 바꾸기', description: '',
    schema: {type: 'object', properties: {v: {type: 'number', minimum: 0}}, required: ['v'], additionalProperties: false},
    coalesce: () => 'v',
    run: ({v}) => { const prev = state.v; state.v = v; return {result: v, undo: () => { state.v = prev; }}; },
  });
  return {reg, state};
}

describe('명령과 되돌리기', () => {
  it('스키마로 입력을 막는다', () => {
    const {reg} = counter();
    expect(reg.execute('counter.set', {v: -1}).ok).toBe(false);
    expect(reg.execute('counter.set', {v: 1, extra: 1}).ok).toBe(false);
    expect(reg.execute('nope.x', {}).ok).toBe(false);
  });
  it('되돌리고 다시 한다', () => {
    const {reg, state} = counter();
    reg.coalesceMs = 0;
    reg.execute('counter.set', {v: 1}); reg.t = 10;
    reg.execute('counter.set', {v: 2}, 'mcp');
    expect(reg.history().undo.map(h => h.source)).toEqual(['script', 'mcp']);
    reg.undo(); expect(state.v).toBe(1);
    reg.undo(); expect(state.v).toBe(0);
    reg.redo(); expect(state.v).toBe(1);
    reg.redo(); expect(state.v).toBe(2);
    expect(reg.redo().ok).toBe(false);
  });
  it('연속 편집은 한 기록으로 합친다', () => {
    const {reg, state} = counter();
    for (let i = 1; i <= 5; i++) { reg.t = i * 100; reg.execute('counter.set', {v: i}, 'editor'); }
    expect(reg.history().undo.length).toBe(1);
    reg.undo(); expect(state.v).toBe(0);
    reg.redo(); expect(state.v).toBe(5);
  });
  it('이름 규칙과 MCP 도구 이름', () => {
    const reg = new CommandRegistry();
    expect(() => reg.register('t', {name: 'Bad', title: '', description: '', schema: {type: 'object', properties: {}}, run() {}})).toThrow();
    expect(toolName('object.setVisible')).toBe('object_setVisible');
  });
});

describe('스키마 검증', () => {
  it('중첩 배열과 정수', () => {
    const s = {type: 'object', properties: {p: {type: 'array', items: {type: 'integer'}, maxItems: 3}}, required: ['p']};
    expect(validate(s, {p: [1, 2]})).toEqual([]);
    expect(validate(s, {p: [1, 2.5]})).toHaveLength(1);
    expect(validate(s, {p: [1, 2, 3, 4]})).toHaveLength(1);
    expect(validate(s, {})).toHaveLength(1);
  });
});
