import {describe, expect, it, vi} from 'vitest';
import type {CodeEditor, MonacoModule} from '../src/code/types.js';
import {codeBox} from '../src/code/box.js';

function fake() {
  const inputs: (() => void)[] = [];
  const ed: CodeEditor & {opened: unknown[]; type(t: string): void} = {
    opened: [], value: '',
    open(path, text, readOnly) {this.opened.push([path, text, readOnly]); this.value = text;},
    focused: () => false, onInput: (f) => void inputs.push(f), onBlur() {}, onSave() {}, project() {}, reveal() {}, marks() {}, onMark() {}, dispose() {},
    type(t) {this.value = t; inputs.forEach((f) => f());},
  };
  return ed;
}

describe('코드 칸', () => {
  it('monaco를 다 읽으면 글과 처리기를 옮긴다', async () => {
    const ed = fake();
    const box = codeBox(async () => ({create: () => ed, monaco: null}) satisfies MonacoModule);
    const input = vi.fn();
    box.onInput(input);
    box.open('hud/app.ts', 'let a;', false);
    expect(box.element.querySelector('textarea')!.value).toBe('let a;');
    await vi.waitFor(() => expect(box.element.querySelector('textarea')).toBeNull());
    expect(ed.opened).toEqual([['hud/app.ts', 'let a;', false]]);
    ed.type('let b;');
    expect(input).toHaveBeenCalledTimes(1);
    expect(box.value).toBe('let b;');
  });

  it('치는 중에는 바꾸지 않고, 칸을 떠나면 바꾼다', async () => {
    const ed = fake();
    const box = codeBox(async () => ({create: () => ed, monaco: null}));
    document.body.append(box.element);
    box.open('hud/app.ts', '', false);
    const t = box.element.querySelector('textarea')!;
    t.focus();
    await new Promise((r) => setTimeout(r, 5));
    expect(box.element.querySelector('textarea')).toBe(t);
    t.value = '친 글';
    t.blur();
    await vi.waitFor(() => expect(box.element.querySelector('textarea')).toBeNull());
    expect(ed.opened).toEqual([['hud/app.ts', '친 글', false]]);
    box.element.remove();
  });

  it('읽지 못하면 글 상자를 그대로 쓴다', async () => {
    const warn = vi.spyOn(console, 'warn').mockImplementation(() => {});
    const box = codeBox(() => Promise.reject(new Error('없음')));
    await vi.waitFor(() => expect(warn).toHaveBeenCalled());
    box.open('hud/a.css', 'a{}', true);
    expect(box.element.querySelector('textarea')!.readOnly).toBe(true);
    expect(box.value).toBe('a{}');
    warn.mockRestore();
  });
});
