// 디버거 칸: 멈춘 자리, 부른 차례, 변수, 중단점 목록과 옮기는 단추. 값은 모두 script.debug.* 명령에서 온다
import {h} from '@prism/editor';

export interface DebugState {
  breakpoints: {path: string; line: number; at: number}[];
  running: boolean;
  armed: boolean;
  stopped: null | {
    file: string; line: number; hit: boolean; step: number; steps: number; cut: boolean;
    stack: {name: string; file: string; line: number}[];
    vars: {name: string; kind: 'this' | 'arg' | 'local' | 'outer'; value: string}[];
  };
}
type Call = (name: string, args?: unknown) => unknown;

const STEPS = [['continue', '계속', 'F8'], ['over', '다음 줄', 'F10'], ['into', '안으로', 'F11'], ['out', '밖으로', 'Shift+F11'], ['back', '앞 줄', 'Shift+F10']] as const;
const KINDS = {this: '이 스크립트', arg: '인자', local: '지역', outer: '바깥'};

/** 누른 키가 옮기는 키면 그 이름 */
export function stepOf(e: {key: string; shiftKey: boolean; ctrlKey?: boolean; metaKey?: boolean; altKey?: boolean}): string | null {
  if (e.ctrlKey || e.metaKey || e.altKey) return null;
  const key = (e.shiftKey ? 'Shift+' : '') + e.key;
  return STEPS.find(([, , k]) => k === key)?.[0] ?? null;
}

/** 멈춘 자리 한 줄 */
export function whereText(s: DebugState): string {
  const p = s.stopped;
  if (p) return `${p.file}:${p.line}에서 멈춤 (이 프레임의 ${p.steps}줄 가운데 ${p.step}번째${p.cut ? ', 너무 길어 뒤는 적지 못함' : ''})`;
  if (s.running && s.breakpoints.length && !s.armed) return '중단점은 게임을 다시 시작하면 걸립니다';
  return s.running ? '중단점을 기다리는 중' : '플레이하면 중단점에서 멈춥니다';
}

export interface DebugView {element: HTMLElement; update(): void; toggle(path: string, line: number): void; points(path: string): number[]; readonly state: DebugState}

/** go: 그 자리를 열어 보인다. changed: 표시를 다시 그릴 때 */
export function debugView(call: Call, go: (path: string, line: number) => void, changed: () => void): DebugView {
  let state: DebugState = {breakpoints: [], running: false, armed: false, stopped: null};
  let text = '';
  let place = '';
  const where = h('span', {class: 'pr-ui-dim', role: 'status'});
  const take = (r: unknown) => {
    if (!r) return;
    state = r as DebugState;
    const now = JSON.stringify(r);
    if (now === text) return;
    text = now;
    draw();
    const p = state.stopped;
    const at = p ? `${p.file}:${p.line}:${p.step}` : '';
    changed();
    if (p && at !== place) go(p.file, p.line);
    place = at;
  };
  const step = (kind: string) => take(call('script.debug.step', {kind}));
  const buttons = STEPS.map(([kind, name, key]) => {
    const b = h('button', {class: 'pr-btn', textContent: name, title: `${key} (script.debug.step)`});
    b.dataset.step = kind;
    b.onclick = () => step(kind);
    return b;
  });
  const clear = h('button', {class: 'pr-btn', textContent: '중단점 모두 빼기', title: 'script.debug.clear'});
  clear.onclick = () => take(call('script.debug.clear'));
  const stack = h('div', {class: 'pr-debug-list', role: 'list', ariaLabel: '부른 차례'});
  const vars = h('div', {class: 'pr-debug-list pr-debug-vars', role: 'list', ariaLabel: '변수'});
  const points = h('div', {class: 'pr-debug-list', role: 'list', ariaLabel: '중단점'});
  const element = h('div', {class: 'pr-debug', hidden: true},
    h('div', {class: 'pr-debug-bar'}, ...buttons, clear, where), h('div', {class: 'pr-debug-body'}, vars, stack, points));
  const link = (label: string, path: string, line: number) => {
    const b = h('button', {class: 'pr-debug-row', role: 'listitem'}, h('span', {}, label), h('span', {class: 'pr-ui-dim'}, `${path}:${line}`));
    b.onclick = () => go(path, line);
    return b;
  };
  const draw = () => {
    const p = state.stopped;
    element.hidden = !p && !state.breakpoints.length;
    where.textContent = whereText(state);
    buttons.forEach((b) => {b.disabled = !p;});
    vars.replaceChildren(...(p?.vars ?? []).map((v) => h('div', {class: 'pr-debug-row', role: 'listitem', title: KINDS[v.kind]}, h('span', {}, v.name), h('code', {}, v.value))));
    stack.replaceChildren(...(p?.stack ?? []).map((c) => link(c.name, c.file, c.line)));
    points.replaceChildren(...state.breakpoints.map((b) => link('중단점', b.path, b.at || b.line)));
  };
  return {
    element,
    get state() {return state;},
    update: () => take(call('script.debug.state')),
    points: (path) => state.breakpoints.filter((b) => b.path === path).map((b) => b.at || b.line),
    toggle(path, line) {
      const old = state.breakpoints.find((b) => b.path === path && (b.line === line || b.at === line));
      take(call('script.debug.break', {path, line: old?.line ?? line, on: !old}));
    },
  };
}
