import {expect, test} from 'vitest';
import {PreviewFrame} from '../src/features/ui/frame.js';

test('2D 화면이 아무리 늦게 떠도 게임에 겹친 화면으로 켜진다', async () => {
  const f = new PreviewFrame();
  let sent: unknown[] = [];
  const inside = {postMessage: (m: unknown) => {sent.push(m);}};
  Object.defineProperty(f.iframe, 'contentWindow', {value: inside});
  const say = (data: object) => {
    const e = new MessageEvent('message', {data});
    Object.defineProperty(e, 'source', {value: inside});
    window.dispatchEvent(e);
  };
  f.setForward(true);
  f.setState({people: 1});
  await f.load('<p>', 1);  // 기다리는 시간을 넘긴 뒤에 뜬다
  sent = [];
  say({prism: 'ready'});
  say({prism: 'loaded'});
  // 값이 닿아 단추가 보이기 전에 먼저 켜져야 한다
  expect(sent.slice(0, 3)).toEqual([{prism: 'load', html: '<p>'}, {prism: 'forward', on: true}, {prism: 'state', values: {people: 1}}]);
  f.dispose();
});
