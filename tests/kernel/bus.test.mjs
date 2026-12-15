import {describe, expect, it} from 'vitest';
import {defineTopic, MessageBus} from '../../kernel/bus.ts';
import {defineService, ServiceRegistry} from '../../kernel/services.ts';

describe('메시지 버스', () => {
  it('flush 때 배치로 넘기고 같은 이름은 같은 토픽이다', () => {
    const bus = new MessageBus();
    const a = defineTopic('test/a');
    expect(defineTopic('test/a')).toBe(a);
    const got = [];
    bus.subscribe(a, batch => got.push([...batch]));
    bus.publish(a, 1); bus.publish(a, 2);
    expect(got).toEqual([]);
    expect(bus.flush()).toBe(2);
    expect(got).toEqual([[1, 2]]);
    expect(bus.latest(a)).toBe(2);
  });
  it('넘기는 동안 발행한 메시지는 다음 flush로 간다', () => {
    const bus = new MessageBus();
    const t = defineTopic('test/reentrant');
    const seen = [];
    bus.subscribe(t, b => { seen.push([...b]); if (b[0] === 'x') bus.publish(t, 'y'); });
    bus.publish(t, 'x');
    bus.flush();
    expect(seen).toEqual([['x']]);
    bus.flush();
    expect(seen).toEqual([['x'], ['y']]);
  });
  it('구독을 끊을 수 있다', () => {
    const bus = new MessageBus();
    const t = defineTopic('test/unsub');
    let n = 0;
    const off = bus.subscribe(t, () => n++);
    off();
    bus.publish(t, 1); bus.flush();
    expect(n).toBe(0);
  });
});

describe('서비스', () => {
  it('하나만 제공할 수 있고 없으면 오류', () => {
    const s = new ServiceRegistry();
    const add = defineService('math.add');
    expect(() => s.call(add, [1, 2])).toThrow(/제공하는 플러그인이 없다/);
    s.provide(add, 'p1', ([a, b]) => a + b);
    expect(s.call(add, [1, 2])).toBe(3);
    expect(() => s.provide(add, 'p2', () => 0)).toThrow(/이미 p1/);
  });
});
