// 그림 창의 틀: 툴바·캔버스·설명 풍선. 색은 tokens.css 변수를 읽어 쓴다.
import {h} from './dom.js';

/** tokens.css 변수 값 */
export function token(name: string): string {
  return getComputedStyle(document.documentElement).getPropertyValue(name).trim() || '#888';
}

/** 캔버스를 부모 크기·화면 배율에 맞춘다. 그릴 논리 크기를 돌려준다 */
export function fit(canvas: HTMLCanvasElement): {w: number; h: number; g: CanvasRenderingContext2D} {
  const r = canvas.getBoundingClientRect();
  const k = window.devicePixelRatio || 1;
  const w = Math.max(1, Math.round(r.width)), hh = Math.max(1, Math.round(r.height));
  if (canvas.width !== Math.round(w * k) || canvas.height !== Math.round(hh * k)) {
    canvas.width = Math.round(w * k);
    canvas.height = Math.round(hh * k);
  }
  const g = canvas.getContext('2d')!;
  g.setTransform(k, 0, 0, k, 0, 0);
  g.clearRect(0, 0, w, hh);
  g.font = `11px ${token('--pr-font')}`;
  g.textBaseline = 'middle';
  return {w, h: hh, g};
}

export function viewFrame(toolbar: (Node | string)[], ...rest: HTMLElement[]) {
  const canvas = h('canvas', {class: 'pr-graph'});
  const tip = h('div', {class: 'pr-graph-tip', hidden: true});
  const stage = h('div', {class: 'pr-graph-stage'}, canvas, tip);
  const root = h('div', {class: 'pr-panel'}, h('div', {class: 'pr-panel-toolbar'}, ...toolbar), ...rest, stage);
  return {root, canvas, tip, stage};
}

/** 바이트를 GB·MB·KB로 */
export const fmtBytes = (b: number) => b >= 1 << 30 ? `${(b / (1 << 30)).toFixed(1)} GB` : b >= 1 << 20 ? `${(b / (1 << 20)).toFixed(1)} MB` : `${Math.round(b / 1024)} KB`;
export const fmtNum = (n: number) => n.toLocaleString('ko-KR');
