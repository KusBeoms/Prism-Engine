import {expect, test, vi} from 'vitest';
import {startGame} from '../src/player/runtime.js';

(window as unknown as {happyDOM: {settings: {disableIframePageLoading: boolean}}}).happyDOM.settings.disableIframePageLoading = true;

/** 2D 화면 하나가 겹친 게임. events: 엔진에 들어간 입력 */
const game = () => {
  const events: unknown[][] = [];
  const results: Record<string, unknown> = {
    'play.state': {active: true, mode: 'game'}, 'ui.screen.list': {screens: [{name: 'hud', visible: true}]},
    'ui.get': {screens: [{name: 'hud', entry: 'index.html', files: {'index.html': '<p>'}}]}, 'ui.state.get': {values: {}}, 'script.status': {errors: []},
  };
  const tryCall = (name: string, args?: {events?: unknown[][]}) => {
    if (name === 'input.send') events.push(...args!.events!);
    return {ok: true, result: results[name] ?? {}};
  };
  const canvas = document.createElement('canvas'), uiRoot = document.createElement('div');
  canvas.tabIndex = 0;
  document.body.append(canvas, uiRoot);
  const handle = startGame({engine: {tryCall, call: tryCall, scriptsBlocked: false} as never, canvas, uiRoot, onError() {}});
  const iframe = uiRoot.querySelector('iframe')!;
  iframe.tabIndex = 0;
  const win = {postMessage() {}};
  Object.defineProperty(iframe, 'contentWindow', {value: win});
  return {
    canvas, iframe, stop: () => {
      handle.stop();
      canvas.remove();
      uiRoot.remove();
    },
    /** 2D 화면이 넘긴 입력 */
    hud(event: unknown[]) {
      const e = new MessageEvent('message', {data: {prism: 'input', event}});
      Object.defineProperty(e, 'source', {value: win});
      window.dispatchEvent(e);
    },
    /** 프레임이 돌아 엔진에 들어간 것 */
    async sent() {
      const n = events.length;
      await vi.waitFor(() => expect(events.length).toBeGreaterThan(n));
      return events.splice(0);
    },
  };
};

test('2D 화면에서 캔버스로 넘어와 누른 키는, 화면을 떠났다는 말이 늦게 와도 눌린 채로 있다', async () => {
  const g = game();
  g.iframe.focus();
  g.hud(['key', 'KeyW', 1]);  // 화면에서 누른 채
  await g.sent();
  g.canvas.focus();
  g.canvas.dispatchEvent(new KeyboardEvent('keydown', {code: 'KeyS'}));
  g.hud(['release']);
  expect(await g.sent()).toEqual([['release'], ['key', 'KeyS', 1]]);  // 화면에서 누른 것만 뗀다
  g.stop();
});

test('2D 화면을 보다가 창을 떠나면 눌린 키를 뗀다', async () => {
  const g = game();
  g.iframe.focus();
  await g.sent();
  g.hud(['release']);
  expect(await g.sent()).toContainEqual(['release']);
  g.stop();
});
