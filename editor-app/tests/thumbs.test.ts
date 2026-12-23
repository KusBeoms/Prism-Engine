import {afterEach, beforeEach, describe, expect, it, vi} from 'vitest';
import {cssColor, Thumbs, type PreviewResult} from '../src/features/assets/thumbs.js';

describe('재질 타일 그림', () => {
  let see: (el: Element, on?: boolean) => void;
  beforeEach(() => {
    vi.useFakeTimers();
    vi.stubGlobal('IntersectionObserver', class {
      constructor(cb: (l: {target: Element; isIntersecting: boolean}[]) => void) {see = (target, on = true) => cb([{target, isIntersecting: on}]);}
      observe() {} unobserve() {} disconnect() {}
    });
  });
  afterEach(() => {vi.useRealTimers(); vi.unstubAllGlobals();});

  it('선형 색을 화면 색으로', () => {
    expect(cssColor([1, 0.5, 0])).toBe('rgb(255, 188, 0)');
    expect(cssColor([2, -1, 0.001, 1])).toBe('rgb(255, 0, 3)');
  });

  it('보이는 것만 묻고, 만드는 중이면 다시 묻고, 한 번 만든 것은 다시 묻지 않는다', () => {
    const asked: string[][] = [];
    const answers: PreviewResult[] = [{ready: [], pending: ['a'], none: ['b']}, {ready: [{id: 'a', url: 'data:x'}], pending: [], none: []}];
    const t = new Thumbs((ids) => {asked.push(ids); return {ok: true, result: answers.shift()};}, document.body);
    const [a, b, c] = ['a', 'b', 'c'].map((id) => {const el = document.createElement('div'); t.show(el, id, `${id}@1`); return el;});
    see(a); see(b);
    vi.runAllTimers();
    expect(asked).toEqual([['a', 'b'], ['a']]);
    expect(a.style.backgroundImage).toContain('data:x');
    expect(b.textContent).toBe('그림 없음');
    expect(c.className).toBe('');
    t.reset();
    const again = document.createElement('div');
    t.show(again, 'a', 'a@1');
    expect(again.style.backgroundImage).toContain('data:x');
    expect(asked.length).toBe(2);
    // 재질이 바뀌면(판이 다르면) 새로 묻는다
    const changed = document.createElement('div');
    t.show(changed, 'a', 'a@2');
    see(changed);
    t.dispose();
    vi.runAllTimers();
    expect(asked.length).toBe(2);
  });
});
