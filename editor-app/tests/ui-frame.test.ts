import {readFileSync} from 'node:fs';
import {expect, test} from 'vitest';
import {PreviewFrame} from '../src/features/ui/frame.js';

/** iframe 안쪽을 흉내 낸다: 받은 말을 모으고, 안에서 온 말을 보낸다 */
const inside = (f: PreviewFrame) => {
  const sent: {prism?: string; html?: string}[] = [];
  const win = {postMessage: (m: object) => {sent.push(m);}};
  Object.defineProperty(f.iframe, 'contentWindow', {value: win});
  const say = (data: object) => {
    const e = new MessageEvent('message', {data});
    Object.defineProperty(e, 'source', {value: win});
    window.dispatchEvent(e);
  };
  return {sent, say, loads: () => sent.filter((m) => m.prism === 'load').map((m) => m.html)};
};
/** ui-preview.html의 스크립트를 그 주소에서 돌려 부모에게 하는 말 */
const readyOf = (src: string) => {
  const html = readFileSync('src/app/ui-preview.html', 'utf8');
  const said: object[] = [];
  new Function('window', 'document', 'location', 'parent', /<script>([^]*)<\/script>/.exec(html)![1])(
    {addEventListener() {}, removeEventListener() {}}, {}, new URL(src, 'http://a/'), {postMessage: (m: object) => said.push(m)});
  return said[0];
};

test('2D 화면이 아무리 늦게 떠도 게임에 겹친 화면으로 켜진다', async () => {
  const f = new PreviewFrame();
  const {sent, say} = inside(f);
  f.setForward(true);
  f.setState({people: 1});
  await f.load('<p>', 1);  // 기다리는 시간을 넘긴 뒤에 뜬다
  sent.length = 0;
  say(readyOf(f.iframe.getAttribute('src')!));
  say({prism: 'loaded'});
  // 값이 닿아 단추가 보이기 전에 먼저 켜져야 한다
  expect(sent.slice(0, 3)).toEqual([{prism: 'load', html: '<p>'}, {prism: 'forward', on: true}, {prism: 'state', values: {people: 1}}]);
  f.dispose();
});

test('이어서 두 번 실으면 앞 문서가 늦게 말해도 남는 문서에 내용이 간다', () => {
  const f = new PreviewFrame();
  const {say, loads} = inside(f);
  void f.load('<p>앞', 1);
  const first = f.iframe.getAttribute('src')!;
  void f.load('<p>뒤', 1);
  say(readyOf(first));  // 곧 사라질 문서
  expect(loads()).toEqual([]);
  say(readyOf(f.iframe.getAttribute('src')!));
  expect(loads()).toEqual(['<p>뒤']);
  f.dispose();
});

test('창을 옮겨 iframe이 다시 읽혀도 빈 채로 남지 않는다', () => {
  const f = new PreviewFrame();
  const {say, loads} = inside(f);
  void f.load('<p>', 1);
  const ready = readyOf(f.iframe.getAttribute('src')!);
  say(ready);
  say(ready);
  expect(loads()).toEqual(['<p>', '<p>']);
  f.dispose();
});
