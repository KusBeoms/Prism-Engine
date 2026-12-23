// 성능 그래프. perf.* 명령만 부른다.
import {fit, h, subscribe, token, viewFrame, type PanelContext, type PanelView} from '@prism/editor';

interface Frames {frames: number[]; budget_ms: number; avg_ms: number; max_ms: number; p95_ms: number; over: number; fps: number}

export function perfGraphPanel(ctx: PanelContext): PanelView {
  const tiles = h('div', {class: 'pr-tiles'});
  const gpu = h('div', {class: 'pr-bars'});
  const {root, canvas} = viewFrame([h('span', {class: 'pr-section-title'}, '프레임 시간 (최근 240)')], tiles);
  root.append(h('div', {class: 'pr-section-title'}, 'GPU 패스'), gpu);
  const tile = (label: string, value: string, tone = '') => h('div', {class: `pr-tile ${tone}`}, h('b', {}, value), h('span', {}, label));
  let f: Frames | null = null;
  const draw = () => {
    const {w, h: hh, g} = fit(canvas);
    if (!f || !f.frames.length) return;
    const top = Math.max(f.budget_ms * 2, f.max_ms * 1.1, 1);
    const y = (ms: number) => hh - 6 - (ms / top) * (hh - 12);
    // 예산 선
    g.strokeStyle = token('--pr-warn'); g.setLineDash([4, 4]);
    g.beginPath(); g.moveTo(0, Math.round(y(f.budget_ms)) + 0.5); g.lineTo(w, Math.round(y(f.budget_ms)) + 0.5); g.stroke();
    g.setLineDash([]);
    g.fillStyle = token('--pr-fg-3'); g.textAlign = 'right';
    g.fillText(`예산 ${f.budget_ms} ms`, w - 4, y(f.budget_ms) - 8);
    // 막대
    const n = f.frames.length, bw = w / 240;
    for (let i = 0; i < n; i++) {
      const ms = f.frames[i];
      const x = w - (n - i) * bw;
      g.fillStyle = ms > f.budget_ms ? token('--pr-danger') : 'rgba(123,147,255,.7)';
      g.fillRect(x, y(ms), Math.max(1, bw - 1), hh - 6 - y(ms));
    }
  };
  const load = () => {
    const engine = ctx.engine();
    if (!engine) return;
    const r = engine.tryCall('perf.frames', {count: 240});
    f = r.ok ? r.result as Frames : null;
    if (f) tiles.replaceChildren(tile('평균', `${f.avg_ms} ms`), tile('95%', `${f.p95_ms} ms`), tile('최대', `${f.max_ms} ms`, f.max_ms > f.budget_ms ? 'bad' : ''),
      tile('FPS', String(f.fps)), tile('예산 넘음', String(f.over), f.over ? 'bad' : 'ok'));
    const gr = engine.tryCall('perf.gpu', {});
    const passes = gr.ok ? (gr.result as {supported?: boolean; passes?: {name: string; ms: number}[]}) : null;
    if (!passes?.supported || !passes.passes?.length) gpu.replaceChildren(h('div', {class: 'pr-empty'}, '이 장치는 GPU 시간을 잴 수 없습니다'));
    else {
      const mx = Math.max(...passes.passes.map((p) => p.ms), 0.01);
      gpu.replaceChildren(...passes.passes.map((p) => h('div', {class: 'pr-bar'}, h('span', {}, p.name),
        h('i', {style: `width:${Math.round((p.ms / mx) * 100)}%`} as never), h('b', {}, `${p.ms.toFixed(2)} ms`))));
    }
    draw();
  };
  const ro = new ResizeObserver(draw);
  ro.observe(canvas);
  // 열려 있고 보일 때만 1초에 네 번 읽는다(엔진의 매 프레임 일이 아니다)
  const timer = setInterval(() => {if (root.isConnected && root.offsetParent) load();}, 250);
  const off = subscribe(ctx, ['engine'], load);
  load();
  return {element: root, dispose: () => {off(); ro.disconnect(); clearInterval(timer);}};
}
