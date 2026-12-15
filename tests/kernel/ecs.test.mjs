import {describe, expect, it} from 'vitest';
import {defineComponent, defineSoA, World, entityIndex} from '../../kernel/ecs.ts';

const Name = defineComponent('test.name');
const Pos = defineSoA('test.pos', {x: 'f32', z: 'f32'});

describe('ECS', () => {
  it('지운 엔티티의 자리를 세대 번호로 구분한다', () => {
    const w = new World();
    const a = w.create();
    w.destroy(a);
    const b = w.create();
    expect(entityIndex(a)).toBe(entityIndex(b));
    expect(a).not.toBe(b);
    expect(w.isAlive(a)).toBe(false);
    expect(w.isAlive(b)).toBe(true);
  });
  it('SoA 저장소가 커지고 지우면 빈틈없이 채운다', () => {
    const w = new World();
    const pos = w.store(Pos);
    const es = [];
    for (let i = 0; i < 1000; i++) {
      const e = w.create(); es.push(e);
      const d = pos.add(e); pos.fields.x[d] = i; pos.fields.z[d] = -i;
    }
    expect(pos.count).toBe(1000);
    w.destroy(es[10]);
    expect(pos.count).toBe(999);
    // 마지막 항목이 지운 자리로 옮겨졌다
    expect(pos.fields.x[10]).toBe(999);
    expect(pos.indexOf(es[999])).toBe(10);
  });
  it('each는 모든 컴포넌트를 가진 엔티티만 돈다', () => {
    const w = new World();
    const names = w.store(Name), pos = w.store(Pos);
    const a = w.create(), b = w.create(), c = w.create();
    names.set(a, 'a'); names.set(b, 'b'); pos.add(b); pos.add(c);
    const seen = [];
    w.each([Name, Pos], e => seen.push(names.get(e)));
    expect(seen).toEqual(['b']);
  });
});
