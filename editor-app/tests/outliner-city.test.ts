import {describe, expect, it} from 'vitest';
import {CITY_ROW, flatten, rangeIds, withCity} from '../src/features/outliner/model.js';
import {changedTopics, type ChangeStamp} from '../src/app/topics.js';

describe('아웃라이너의 도시 줄', () => {
  const rows = flatten([{id: 1, name: '가', components: [], children: []}, {id: 2, name: '나', components: [], children: []}], new Set());
  it('도시가 있을 때만 맨 위에 두고, 찾는 중에는 이름이 맞을 때만', () => {
    expect(withCity(rows, false)).toBe(rows);
    expect(withCity(rows, true).map((r) => r.id)).toEqual([CITY_ROW, 1, 2]);
    expect(withCity(rows, true, '도시')[0].id).toBe(CITY_ROW);
    expect(withCity(rows, true, '나무')).toBe(rows);
  });
  it('Shift로 이어 고를 때 도시는 노드와 섞이지 않는다', () => {
    expect(rangeIds(withCity(rows, true), CITY_ROW, 2)).toEqual([1, 2]);
  });
  it('도시 고르기만 바뀌어도 selection 토픽이 온다', () => {
    const s: ChangeStamp = {revision: 1, active: '씬 1', scenes: 1, selection: [], city: false, history: {position: 0, size: 0}, log: 0, dirty: false};
    expect(changedTopics(s, {...s, city: true})).toEqual(['selection']);
  });
});
