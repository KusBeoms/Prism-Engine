// 창들이 같이 쓰는 것: 엔진(준비되기 전엔 null), 토픽, 작은 DOM 도우미
import type {Engine} from '../app/engine.js';
import type {EditorTopics} from '../app/topics.js';
import type {Topics} from '../app/topics.js';

export interface PanelContext {
  engine(): Engine | null;
  topics: Topics<EditorTopics>;
}

export function h<K extends keyof HTMLElementTagNameMap>(tag: K, props: Partial<HTMLElementTagNameMap[K]> & {class?: string} = {},
  ...children: (Node | string)[]): HTMLElementTagNameMap[K] {
  const el = document.createElement(tag);
  const {class: cls, ...rest} = props;
  if (cls) el.className = cls;
  Object.assign(el, rest);
  el.append(...children);
  return el;
}

/** 글 한 줄 입력(Electron에는 window.prompt가 없다): el 자리에 입력 칸을 띄우고 Enter면 글, Esc나 밖을 누르면 null */
export function askText(el: HTMLElement, initial = ''): Promise<string | null> {
  return new Promise((resolve) => {
    const input = h('input', {className: 'pr-rename', value: initial});
    const keep = [...el.childNodes];
    el.replaceChildren(input);
    input.focus();
    input.select();
    let done = false;
    const finish = (v: string | null) => {
      if (done) return;
      done = true;
      el.replaceChildren(...keep);
      resolve(v && v.trim() ? v.trim() : null);
    };
    input.addEventListener('keydown', (e) => {
      e.stopPropagation();
      if (e.key === 'Enter') finish(input.value);
      if (e.key === 'Escape') finish(null);
    });
    input.addEventListener('blur', () => finish(null));
  });
}

/** 툴바와 몸통이 있는 창 틀 */
export function panelFrame(toolbar?: HTMLElement[]): {root: HTMLElement; body: HTMLElement} {
  const body = h('div', {class: 'pr-panel-body', tabIndex: 0});
  const root = h('div', {class: 'pr-panel'});
  if (toolbar) root.append(h('div', {class: 'pr-panel-toolbar'}, ...toolbar));
  root.append(body);
  return {root, body};
}

/** 토픽 여러 개를 구독하고, 창을 닫을 때 모두 끊는다 */
export function subscribe(ctx: PanelContext, topics: (keyof EditorTopics)[], fn: () => void): () => void {
  const offs = topics.map((t) => ctx.topics.on(t, fn));
  return () => offs.forEach((o) => o());
}
