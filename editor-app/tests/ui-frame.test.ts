import {readFileSync} from 'node:fs';
import {expect, test, vi} from 'vitest';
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

test('문서가 뜨기 전에 또 실으면 다시 열지 않고 나중 내용을 준다', () => {
  const f = new PreviewFrame();
  const {say, loads} = inside(f);
  void f.load('<p>앞', 1);
  const first = f.iframe.getAttribute('src')!;
  void f.load('<p>뒤', 1);
  expect(f.iframe.getAttribute('src')).toBe(first);
  say(readyOf(first));
  expect(loads()).toEqual(['<p>뒤']);
  f.dispose();
});

// 내용을 받은 문서의 document.open()이 막 시작한 다음 이동을 취소해 둘 다 비던 것
test('앞 문서가 내용을 쓰는 동안 또 실으면 다 쓴 뒤에 연다', () => {
  const f = new PreviewFrame();
  const {say, loads, sent} = inside(f);
  void f.load('<p>앞', 1);
  const first = f.iframe.getAttribute('src')!;
  say(readyOf(first));
  void f.load('<p>가운데', 1);
  void f.load('<p>뒤', 1);
  expect(f.iframe.getAttribute('src')).toBe(first);
  sent.length = 0;
  say({prism: 'loaded'});
  const second = f.iframe.getAttribute('src')!;
  expect(second).not.toBe(first);
  expect(sent).toEqual([]);  // 곧 사라질 문서에는 더 말하지 않는다
  say(readyOf(first));  // 앞 문서의 늦은 말
  expect(loads()).toEqual([]);
  say(readyOf(second));
  expect(loads()).toEqual(['<p>뒤']);
  f.dispose();
});

test('문서가 끝내 말이 없어도 다음 문서는 열린다', () => {
  vi.useFakeTimers();
  const f = new PreviewFrame();
  const {say, loads} = inside(f);
  void f.load('<p>앞', 1);
  const first = f.iframe.getAttribute('src')!;
  say(readyOf(first));
  void f.load('<p>뒤', 1);
  vi.advanceTimersByTime(3000);
  const second = f.iframe.getAttribute('src')!;
  expect(second).not.toBe(first);
  say(readyOf(second));
  expect(loads()).toEqual(['<p>앞', '<p>뒤']);
  f.dispose();
  vi.useRealTimers();
});

test('화면을 지우면 빈 채로 두고, 다시 실으면 나온다', () => {
  const f = new PreviewFrame();
  const {say, loads} = inside(f);
  void f.load('<p>앞', 1);
  say(readyOf(f.iframe.getAttribute('src')!));
  f.clear();
  say({prism: 'loaded'});
  expect(f.iframe.hasAttribute('src')).toBe(false);
  void f.load('<p>뒤', 1);
  say(readyOf(f.iframe.getAttribute('src')!));
  expect(loads()).toEqual(['<p>앞', '<p>뒤']);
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
