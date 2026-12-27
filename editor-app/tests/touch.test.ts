import {beforeAll, beforeEach, describe, expect, it} from 'vitest';
import TOUCH from 'virtual:text/engine/apps/app/touch.js';
import {rumble} from '../src/player/runtime.js';

let sent: unknown[][] = [];
const finger = (type: string, id: number, el: Element | null, x = 0, y = 0) => {
  const e = new Event(type, {bubbles: true, cancelable: true});
  Object.assign(e, {pointerId: id, pointerType: 'touch', button: 0, clientX: x, clientY: y});
  (el ?? document.body).dispatchEvent(e);
};
const last = () => {
  const m = new Map<string, unknown>();
  for (const e of sent) if (e[0] === 'action') m.set(`${e[3]} ${e[1]}`, e[2]);
  return Object.fromEntries(m);
};

describe('화면의 스틱과 단추', () => {
  beforeAll(() => { (0, eval)(TOUCH)((e: unknown[]) => sent.push(e)); });
  beforeEach(() => {
    sent = [];
    document.body.innerHTML = `<div id="s" data-stick="left right forward back"><i></i></div><button id="a" data-action="jump"></button>
      <div data-player="2"><button id="b" data-action="jump fire"></button></div><button id="c" data-action="jump"></button><div id="l" data-look="2"></div>`;
    document.getElementById('s')!.getBoundingClientRect = () => ({left: 0, top: 0, width: 100, height: 100}) as DOMRect;
  });
  const el = (id: string) => document.getElementById(id)!;

  it('스틱과 단추를 여러 손가락으로 같이 누른다', () => {
    finger('pointerdown', 1, el('s'), 50, 0);
    finger('pointerdown', 2, el('b'));
    expect(last()).toEqual({'1 forward': 1, '2 jump': 1, '2 fire': 1});
    finger('pointermove', 1, el('s'), 500, 50);  // 밖으로 끌어도 끝까지 민 것
    expect(last()).toMatchObject({'1 forward': 0, '1 right': 1});
    expect(el('s').style.getPropertyValue('--x')).toBe('1.000');
    finger('pointerup', 1, el('s'));
    expect(last()).toMatchObject({'1 right': 0, '2 jump': 1});
    finger('pointercancel', 2, null);
    expect(last()).toMatchObject({'2 jump': 0, '2 fire': 0});
  });
  it('가운데 근처는 0이고, 같은 동작을 두 손가락이 누르면 둘 다 떼야 끝난다', () => {
    finger('pointerdown', 1, el('s'), 53, 50);
    expect(sent).toEqual([]);
    finger('pointerup', 1, el('s'));
    finger('pointerdown', 1, el('a'));
    finger('pointerdown', 2, el('c'));
    finger('pointerup', 1, el('a'));
    expect(last()).toEqual({'1 jump': 1});
    finger('pointerup', 2, el('c'));
    expect(last()).toEqual({'1 jump': 0});
  });
  it('끌어서 둘러보고, 창을 벗어나면 모두 뗀다', () => {
    finger('pointerdown', 1, el('l'), 10, 10);
    finger('pointermove', 1, el('l'), 15, 8);
    expect(sent.at(-1)).toEqual(['move', 10, -4]);
    finger('pointerdown', 2, el('a'));
    window.dispatchEvent(new Event('blur'));
    expect(last()).toEqual({'1 jump': 0});
    expect(document.documentElement.classList.contains('prism-touch')).toBe(true);
  });
});

describe('패드 진동', () => {
  it('그 자리의 패드를 떨고, 패드가 없는 1번은 기기가 떤다', () => {
    const log: unknown[] = [];
    const pad = {index: 3, vibrationActuator: {playEffect: (...a: unknown[]) => { log.push(a); return Promise.reject(new Error('못 함')); }}} as unknown as Gamepad;
    rumble([[1, 1, 0.5, 0.2], [0, 1, 1, 0.1], [2, 1, 1, 1]], [null, pad], (s) => s === 1 ? 3 : undefined, (ms) => log.push(ms));
    expect(log).toEqual([['dual-rumble', {duration: 200, strongMagnitude: 1, weakMagnitude: 0.5}], 100]);
    rumble([[0, 0, 0, 0]], [], () => undefined, (ms) => log.push(ms));
    expect(log.at(-1)).toBe(0);
    rumble([[1, 1, 1, 1]], [{index: 3} as Gamepad], () => 3);  // 못 하는 패드
  });
});
