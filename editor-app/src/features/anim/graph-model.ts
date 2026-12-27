// 상태 기계 자료(animgraph 컴포넌트)와 고치기. 모두 새 것을 돌려주고, 이름을 바꾸거나 지우면 그 이름을 쓰는 곳도 함께 고친다.
export type ParamType = 'number' | 'flag' | 'trigger';
export interface Param {name: string; type?: ParamType; value?: number | boolean}
export interface Cond {param: string; op?: string; value?: number; is?: boolean}
export interface State {
  name: string; clip?: string; blend?: {at: number; clip: string}[]; by?: string; speed?: number; speed_by?: string; loop?: boolean; x?: number; y?: number;
}
export interface Transition {from?: string; to: string; when?: Cond[]; exit?: number; fade?: number}
export interface Layer {name?: string; mask?: string; start?: string; states: State[]; transitions?: Transition[]}
export interface Graph {params?: Param[]; layers: Layer[]}

/** 그림에서 상자의 크기 */
export const BOX = {w: 132, h: 40};

export const clone = (g: Graph): Graph => structuredClone(g);

/** 겹치지 않는 이름: "상태", "상태 2", … */
export function freeName(base: string, used: string[]): string {
  if (!used.includes(base)) return base;
  for (let i = 2; ; ++i) if (!used.includes(`${base} ${i}`)) return `${base} ${i}`;
}

/** 상자의 자리. 정하지 않은 것은 넉 줄로 늘어놓는다 */
export const placeOf = (s: State, i: number): [number, number] => [s.x ?? 40 + (i % 4) * 190, s.y ?? 70 + Math.floor(i / 4) * 90];

export function renameState(g: Graph, layer: number, from: string, to: string): Graph {
  const out = clone(g), l = out.layers[layer]!;
  for (const s of l.states) if (s.name === from) s.name = to;
  if (l.start === from) l.start = to;
  for (const t of l.transitions ?? []) {
    if (t.from === from) t.from = to;
    if (t.to === from) t.to = to;
  }
  return out;
}

export function removeState(g: Graph, layer: number, name: string): Graph {
  const out = clone(g), l = out.layers[layer]!;
  l.states = l.states.filter((s) => s.name !== name);
  if (l.start === name) delete l.start;
  l.transitions = (l.transitions ?? []).filter((t) => t.from !== name && t.to !== name);
  return out;
}

export function renameParam(g: Graph, from: string, to: string): Graph {
  const out = clone(g);
  for (const p of out.params ?? []) if (p.name === from) p.name = to;
  for (const l of out.layers) {
    for (const s of l.states) {
      if (s.by === from) s.by = to;
      if (s.speed_by === from) s.speed_by = to;
    }
    for (const t of l.transitions ?? []) for (const c of t.when ?? []) if (c.param === from) c.param = to;
  }
  return out;
}

/** 값을 쓰는 곳 (지우기 전에 알린다) */
export function usesOf(g: Graph, param: string): number {
  let n = 0;
  for (const l of g.layers) {
    for (const s of l.states) n += Number(s.by === param) + Number(s.speed_by === param);
    for (const t of l.transitions ?? []) n += (t.when ?? []).filter((c) => c.param === param).length;
  }
  return n;
}

export const typeOf = (g: Graph, param: string): ParamType => g.params?.find((p) => p.name === param)?.type ?? 'number';

/** 조건 한 줄을 사람 말로 */
export function condText(g: Graph, c: Cond): string {
  const type = typeOf(g, c.param);
  if (type === 'trigger') return c.param;
  if (type === 'flag') return c.is === false ? `${c.param} 꺼짐` : `${c.param} 켜짐`;
  return `${c.param} ${c.op ?? '>'} ${c.value ?? 0}`;
}

export function transitionText(g: Graph, t: Transition): string {
  const parts = (t.when ?? []).map((c) => condText(g, c));
  if (t.exit !== undefined) parts.push(t.exit >= 1 ? '클립이 끝나면' : `클립의 ${Math.round(t.exit * 100)}% 뒤`);
  return parts.join(', ') || '바로';
}

/** 두 상자 사이 화살표의 양 끝. 오가는 두 전환이 겹치지 않게 옆으로 비킨다 */
export function arrow(a: [number, number], b: [number, number], shift = 9): [number, number, number, number] {
  const ax = a[0] + BOX.w / 2, ay = a[1] + BOX.h / 2, bx = b[0] + BOX.w / 2, by = b[1] + BOX.h / 2;
  const dx = bx - ax, dy = by - ay, len = Math.hypot(dx, dy) || 1, ux = dx / len, uy = dy / len;
  const ox = -uy * shift, oy = ux * shift;
  // 상자 테두리까지의 거리
  const edge = Math.min(ux ? BOX.w / 2 / Math.abs(ux) : Infinity, uy ? BOX.h / 2 / Math.abs(uy) : Infinity);
  const cut = Math.min(edge + 3, len / 2);
  return [ax + ux * cut + ox, ay + uy * cut + oy, bx - ux * cut + ox, by - uy * cut + oy];
}
