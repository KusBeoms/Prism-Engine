// 월드 셀 지도. world.* 명령만 부른다.
import {fit, fmtBytes, fmtNum, h, subscribe, token, viewFrame, type PanelContext, type PanelView} from '@prism/editor';

interface Cell {key: string; cell: [number, number]; state: string; lod: number; distance: number; triangles: number; nodes: number; bytes: number;
  over_budget: boolean; user_unloaded: boolean; focus: boolean}
interface Cells {origin: {key: string; cell: [number, number]}; streaming: boolean; total: number; loaded: number; loaded_triangles: number;
  loaded_bytes: number; focus: string[]; cells: Cell[]}

export function cellMapPanel(ctx: PanelContext): PanelView {
  const stats = h('span', {class: 'pr-badge'});
  const clear = h('button', {textContent: '일하는 셀 풀기', title: '카메라 둘레 반경 규칙으로 돌아간다 (world.focus.clear)'});
  const hlod = h('button', {textContent: '합친 메시 만들기', title: '멀리 보이는 셀의 합친 메시 (world.hlod.build)'});
  const legend = h('div', {class: 'pr-legend'},
    ...[['--pr-accent', '올림 · 가까움'], ['--pr-accent-soft', '올림 · 멀리'], ['--pr-warn', '올리는 중'], ['--pr-bg-4', '내림'], ['--pr-danger', '예산 넘음']]
      .map(([c, t]) => h('span', {}, h('i', {style: `background: var(${c})`} as never), t)));
  const {root, canvas, tip} = viewFrame([clear, hlod, h('span', {class: 'pr-vt-spacer'}), stats], legend);
  let data: Cells | null = null;
  let hover: Cell | null = null;
  let layout = {x0: 0, z0: 0, size: 16, ox: 0, oy: 0};
  const call = (name: string, args: Record<string, unknown> = {}) => {
    const r = ctx.engine()?.tryCall(name, args);
    if (r && !r.ok) {tip.hidden = false; tip.textContent = r.error; setTimeout(() => {tip.hidden = true;}, 2500);}
    load();
  };
  clear.onclick = () => call('world.focus.clear');
  hlod.onclick = () => call('world.hlod.build');
  const load = () => {
    const r = ctx.engine()?.tryCall('world.cells', {});
    data = r?.ok ? r.result as Cells : null;
    stats.textContent = data ? `셀 ${fmtNum(data.loaded)}/${fmtNum(data.total)} 올림 · 삼각형 ${fmtNum(data.loaded_triangles)} · ${fmtBytes(data.loaded_bytes)}${data.streaming ? '' : ' · 스트리밍 꺼짐'}` : '';
    clear.disabled = !data?.focus.length;
    draw();
  };
  const draw = () => {
    const {w, h: hh, g} = fit(canvas);
    if (!data || !data.cells.length) {
      g.fillStyle = token('--pr-fg-3'); g.textAlign = 'center';
      g.fillText('월드 셀이 없습니다', w / 2, hh / 2);
      return;
    }
    const xs = data.cells.map((c) => c.cell[0]), zs = data.cells.map((c) => c.cell[1]);
    const x0 = Math.min(...xs), x1 = Math.max(...xs), z0 = Math.min(...zs), z1 = Math.max(...zs);
    const nx = x1 - x0 + 1, nz = z1 - z0 + 1;
    const size = Math.max(6, Math.min(48, Math.floor(Math.min((w - 24) / nx, (hh - 24) / nz))));
    const ox = Math.round((w - nx * size) / 2), oy = Math.round((hh - nz * size) / 2);
    layout = {x0, z0, size, ox, oy};
    const color = (c: Cell) => c.over_budget ? token('--pr-danger') : c.state === 'queued' ? token('--pr-warn')
      : c.state !== 'loaded' ? token('--pr-bg-4') : c.lod === 0 ? token('--pr-accent') : c.lod === 1 ? 'rgba(123,147,255,.55)' : 'rgba(123,147,255,.28)';
    for (const c of data.cells) {
      const x = ox + (c.cell[0] - x0) * size, y = oy + (c.cell[1] - z0) * size;
      g.fillStyle = color(c);
      g.fillRect(x + 1, y + 1, size - 2, size - 2);
      if (c.focus || c.user_unloaded || c === hover) {
        g.strokeStyle = c === hover ? token('--pr-fg') : c.focus ? token('--pr-ok') : token('--pr-fg-3');
        g.lineWidth = c === hover ? 2 : 1.5;
        g.strokeRect(x + 1.5, y + 1.5, size - 3, size - 3);
        g.lineWidth = 1;
      }
    }
    // 카메라(원점 셀)
    const oc = data.origin.cell;
    const cx = ox + (oc[0] - x0 + 0.5) * size, cy = oy + (oc[1] - z0 + 0.5) * size;
    g.fillStyle = token('--pr-fg');
    g.beginPath(); g.arc(cx, cy, Math.max(3, size * 0.18), 0, Math.PI * 2); g.fill();
  };
  const cellAt = (e: MouseEvent): Cell | null => {
    if (!data) return null;
    const r = canvas.getBoundingClientRect();
    const cx = Math.floor((e.clientX - r.left - layout.ox) / layout.size) + layout.x0;
    const cz = Math.floor((e.clientY - r.top - layout.oy) / layout.size) + layout.z0;
    return data.cells.find((c) => c.cell[0] === cx && c.cell[1] === cz) ?? null;
  };
  canvas.addEventListener('pointermove', (e) => {
    const c = cellAt(e);
    if (c !== hover) {hover = c; draw();}
    tip.hidden = !c;
    if (c) {
      const lod = ['가까움', '중간', '멀리'][c.lod] ?? String(c.lod);
      tip.textContent = `셀 ${c.key} · ${c.state === 'loaded' ? `올림(${lod})` : c.state === 'queued' ? '올리는 중' : '내림'} · 거리 ${Math.round(c.distance)} m · 삼각형 ${fmtNum(c.triangles)} · 노드 ${c.nodes} · ${fmtBytes(c.bytes)}${c.over_budget ? ' · 예산 넘음' : ''}\n누르면 올리기·내리기, Shift+누르면 이 셀만 일하기`;
      const r = canvas.getBoundingClientRect();
      tip.style.left = `${Math.min(e.clientX - r.left + 12, r.width - 260)}px`;
      tip.style.top = `${e.clientY - r.top + 12}px`;
    }
  });
  canvas.addEventListener('pointerleave', () => {hover = null; tip.hidden = true; draw();});
  canvas.addEventListener('click', (e) => {
    const c = cellAt(e);
    if (!c) return;
    if (e.shiftKey) call('world.focus', {cells: [c.key]});
    else call(c.state === 'unloaded' ? 'world.cell.load' : 'world.cell.unload', {cells: [c.key]});
  });
  const ro = new ResizeObserver(draw);
  ro.observe(canvas);
  const off = subscribe(ctx, ['nodes', 'history', 'engine', 'document'], load);
  const timer = setInterval(() => {if (root.isConnected && root.offsetParent) load();}, 1000);  // 카메라를 옮기면 셀이 바뀐다
  load();
  return {element: root, dispose: () => {off(); ro.disconnect(); clearInterval(timer);}};
}
