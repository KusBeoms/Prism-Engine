import {describe, expect, it} from 'vitest';
import {arrow, BOX, freeName, placeOf, removeState, renameParam, renameState, transitionText, usesOf, type Graph} from '../src/features/anim/graph-model.js';

const graph = (): Graph => ({
  params: [{name: 'speed'}, {name: 'jump', type: 'trigger'}, {name: 'armed', type: 'flag'}],
  layers: [{name: '온몸', start: 'idle', states: [{name: 'idle', clip: 'idle'}, {name: 'move', blend: [{at: 0, clip: 'walk'}, {at: 6, clip: 'run'}], by: 'speed', speed_by: 'speed'}],
    transitions: [{from: 'idle', to: 'move', when: [{param: 'speed', op: '>', value: 0.1}]}, {from: '*', to: 'idle', exit: 1, when: [{param: 'jump'}, {param: 'armed', is: false}]}]}],
});

describe('상태 기계 고치기', () => {
  it('상태 이름을 바꾸거나 지우면 시작 상태와 전환도 따라간다', () => {
    const g = graph(), r = renameState(g, 0, 'idle', '쉬기').layers[0]!;
    expect([r.start, r.states[0]!.name, r.transitions![0]!.from, r.transitions![1]!.to, r.transitions![1]!.from]).toEqual(['쉬기', '쉬기', '쉬기', '쉬기', '*']);
    const d = removeState(g, 0, 'idle').layers[0]!;
    expect([d.start, d.states.length, d.transitions!.length]).toEqual([undefined, 1, 0]);
    expect(g).toEqual(graph());  // 원본은 그대로
  });
  it('값 이름을 바꾸면 쓰는 곳이 모두 따라간다', () => {
    const g = renameParam(graph(), 'speed', '빠르기');
    expect(usesOf(g, 'speed')).toBe(0);
    expect(usesOf(g, '빠르기')).toBe(3);
    expect(g.params![0]!.name).toBe('빠르기');
  });
  it('조건을 말로 적고, 이름을 겹치지 않게 짓는다', () => {
    const g = graph(), [a, b] = g.layers[0]!.transitions!;
    expect(transitionText(g, a!)).toBe('speed > 0.1');
    expect(transitionText(g, b!)).toBe('jump, armed 꺼짐, 클립이 끝나면');
    expect(freeName('상태', ['상태', '상태 2'])).toBe('상태 3');
  });
  it('오가는 두 화살표는 겹치지 않고 상자 밖에서 끝난다', () => {
    const a = placeOf({name: 'a'}, 0), b = placeOf({name: 'b'}, 1), go = arrow(a, b), back = arrow(b, a);
    expect(Math.abs(go[1] - back[1])).toBeGreaterThan(10);
    expect(go[0]).toBeGreaterThanOrEqual(a[0] + BOX.w);
    expect(go[2]).toBeLessThanOrEqual(b[0]);
  });
});
