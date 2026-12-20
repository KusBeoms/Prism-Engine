// 3단계 전용 창: 애니메이션 타임라인, 월드 셀 지도, 성능 그래프.
// 엔진 명령만 부른다(anim.*, world.*, perf.*). 같은 명령이 MCP 도구이므로 AI도 같은 일을 같은 기록으로 한다.
// 그림은 캔버스 하나에 그리고, 색은 tokens.css 변수를 읽어 쓴다.
import type {PanelDef} from '../dock.js';
import {icon} from '../icons.js';
import {h, subscribe, type PanelContext} from './common.js';

/** tokens.css 변수 값 */
export function token(name: string): string {
  return getComputedStyle(document.documentElement).getPropertyValue(name).trim() || '#888';
}

/** 캔버스를 부모 크기·화면 배율에 맞춘다. 그릴 논리 크기를 돌려준다 */
function fit(canvas: HTMLCanvasElement): {w: number; h: number; g: CanvasRenderingContext2D} {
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

function viewFrame(toolbar: (Node | string)[], ...rest: HTMLElement[]) {
  const canvas = h('canvas', {class: 'pr-graph'});
  const tip = h('div', {class: 'pr-graph-tip', hidden: true});
  const stage = h('div', {class: 'pr-graph-stage'}, canvas, tip);
  const root = h('div', {class: 'pr-panel'}, h('div', {class: 'pr-panel-toolbar'}, ...toolbar), ...rest, stage);
  return {root, canvas, tip, stage};
}

const fmtBytes = (b: number) => b >= 1 << 30 ? `${(b / (1 << 30)).toFixed(1)} GB` : b >= 1 << 20 ? `${(b / (1 << 20)).toFixed(1)} MB` : `${Math.round(b / 1024)} KB`;
const fmtNum = (n: number) => n.toLocaleString('ko-KR');

// ------------------------------------------------------------------ 타임라인

interface AnimInfo {
  id: number;
  clips: {index: number; name: string; length: number; key_times: number[]}[];
  tracks: {mode: string; items: {clip: number; name: string; start: number; end: number}[]}[];
  time: number; length: number; active: number; loop: boolean;
}

export function timelinePanel(ctx: PanelContext): PanelDef {
  return {
    component: 'v-timeline', title: '타임라인',
    create() {
      const label = h('span', {class: 'pr-badge'});
      const toStart = h('button', {class: 'pr-ibtn', title: '처음으로'});
      toStart.append(icon('step'));
      toStart.style.transform = 'scaleX(-1)';
      const setup = h('button', {textContent: '애니메이터 만들기', title: '고른 노드를 애니메이터로 (anim.setup)'});
      const key = h('button', {textContent: '키 찍기', title: '고른 관절의 지금 값으로 키 (anim.key.set)'});
      const {root, canvas, tip} = viewFrame([toStart, key, setup, h('span', {class: 'pr-vt-spacer'}), label]);
      let info: AnimInfo | null = null;
      // 그림 배치
      const RULER = 24, ROW = 26, LEFT = 72, PAD = 12;
      let scale = 80;  // 1초에 몇 픽셀
      const x2t = (x: number) => Math.max(0, (x - LEFT) / scale);
      const t2x = (t: number) => LEFT + t * scale;
      const call = (name: string, args: Record<string, unknown> = {}) => {
        const r = ctx.engine()?.tryCall(name, args);
        if (r && !r.ok) {tip.hidden = false; tip.textContent = r.error; setTimeout(() => {tip.hidden = true;}, 2500);}
        load();
        return r;
      };
      toStart.onclick = () => info && call('anim.time.set', {id: info.id, time: 0});
      key.onclick = () => info && call('anim.key.set', {id: info.id});
      setup.onclick = () => {
        const sel = ctx.engine()?.tryCall('selection.get');
        const id = sel?.ok ? (sel.result as {ids?: number[]}).ids?.[0] : undefined;
        if (id) call('anim.setup', {id});
      };
      const load = () => {
        const r = ctx.engine()?.tryCall('anim.info', {});
        info = r?.ok ? r.result as AnimInfo : null;
        setup.hidden = !!info;
        key.disabled = !info;
        toStart.disabled = !info;
        label.textContent = info ? `${info.time.toFixed(2)}초 / ${info.length.toFixed(2)}초 · 클립 ${info.clips.length} · 트랙 ${info.tracks.length}` : '';
        draw();
      };
      const draw = () => {
        const {w, h: hh, g} = fit(canvas);
        const fg2 = token('--pr-fg-2'), fg3 = token('--pr-fg-3'), line = token('--pr-line'), accent = token('--pr-accent');
        if (!info) {
          g.fillStyle = fg3;
          g.textAlign = 'center';
          g.fillText('고른 노드에 애니메이터가 없습니다. 노드를 고르고 "애니메이터 만들기"를 누르세요.', w / 2, hh / 2);
          return;
        }
        const total = Math.max(info.length, 1, ...info.tracks.flatMap((t) => t.items.map((i) => i.end)));
        scale = Math.max(20, (w - LEFT - PAD) / (total * 1.1));
        // 눈금
        g.fillStyle = token('--pr-bg-1');
        g.fillRect(0, 0, w, RULER);
        const step = scale > 120 ? 0.25 : scale > 60 ? 0.5 : scale > 30 ? 1 : 2;
        g.textAlign = 'left';
        for (let t = 0; t2x(t) < w; t += step) {
          const x = Math.round(t2x(t)) + 0.5;
          const major = Math.abs(t - Math.round(t)) < 1e-6;
          g.strokeStyle = major ? line : token('--pr-bg-3');
          g.beginPath(); g.moveTo(x, major ? 8 : 16); g.lineTo(x, hh); g.stroke();
          if (major) {g.fillStyle = fg3; g.fillText(`${t}s`, x + 3, 10);}
        }
        // 트랙
        const rows: {name: string; y: number}[] = [];
        info.tracks.forEach((t, i) => rows.push({name: `트랙 ${i + 1}${t.mode !== 'mix' ? ` · ${t.mode}` : ''}`, y: RULER + 6 + i * ROW}));
        const keyRow = RULER + 6 + info.tracks.length * ROW;
        for (const [i, t] of info.tracks.entries()) {
          const y = rows[i].y;
          g.fillStyle = fg2; g.textAlign = 'left';
          g.fillText(rows[i].name, 8, y + ROW / 2 - 2);
          for (const it of t.items) {
            const x0 = t2x(it.start), x1 = t2x(it.end);
            g.fillStyle = it.clip === info.active ? 'rgba(123,147,255,.35)' : token('--pr-bg-4');
            g.strokeStyle = it.clip === info.active ? accent : token('--pr-line-strong');
            g.beginPath(); g.roundRect(x0, y + 2, Math.max(4, x1 - x0), ROW - 8, 4); g.fill(); g.stroke();
            g.fillStyle = token('--pr-fg');
            g.save(); g.beginPath(); g.rect(x0, y, x1 - x0, ROW); g.clip();
            g.fillText(it.name || `클립 ${it.clip}`, x0 + 6, y + ROW / 2 - 2);
            g.restore();
          }
        }
        // 키를 찍는 클립의 키
        const active = info.clips.find((c) => c.index === info!.active);
        if (active) {
          g.fillStyle = fg2; g.fillText(`키: ${active.name}`, 8, keyRow + ROW / 2 - 2);
          g.fillStyle = token('--pr-warn');
          for (const kt of active.key_times) {
            const x = t2x(kt), y = keyRow + ROW / 2 - 2;
            g.beginPath(); g.moveTo(x, y - 5); g.lineTo(x + 5, y); g.lineTo(x, y + 5); g.lineTo(x - 5, y); g.closePath(); g.fill();
          }
        }
        // 재생 헤드
        const px = Math.round(t2x(info.time)) + 0.5;
        g.strokeStyle = accent; g.lineWidth = 1.5;
        g.beginPath(); g.moveTo(px, 0); g.lineTo(px, hh); g.stroke();
        g.fillStyle = accent; g.beginPath(); g.moveTo(px - 5, 0); g.lineTo(px + 5, 0); g.lineTo(px, 7); g.closePath(); g.fill();
        g.lineWidth = 1;
      };
      // 눈금을 끌면 시각, 클립을 끌면 옮기기
      let drag: {kind: 'time'} | {kind: 'clip'; track: number; index: number; dx: number; start: number} | null = null;
      const hitClip = (x: number, y: number) => {
        if (!info) return null;
        for (const [ti, t] of info.tracks.entries()) {
          const ry = RULER + 6 + ti * ROW;
          if (y < ry || y > ry + ROW) continue;
          for (const [ii, it] of t.items.entries()) if (x >= t2x(it.start) && x <= t2x(it.end)) return {track: ti, index: ii, start: it.start};
        }
        return null;
      };
      canvas.addEventListener('pointerdown', (e) => {
        if (!info) return;
        const r = canvas.getBoundingClientRect();
        const x = e.clientX - r.left, y = e.clientY - r.top;
        const c = y > RULER ? hitClip(x, y) : null;
        canvas.setPointerCapture(e.pointerId);
        if (c) drag = {kind: 'clip', ...c, dx: x - t2x(c.start)};
        else {drag = {kind: 'time'}; call('anim.time.set', {id: info.id, time: Math.min(x2t(x), 100000)});}
      });
      canvas.addEventListener('pointermove', (e) => {
        if (!drag || !info) return;
        const x = e.clientX - canvas.getBoundingClientRect().left;
        if (drag.kind === 'time') ctx.engine()?.tryCall('anim.time.set', {id: info.id, time: x2t(x)}), load();
      });
      canvas.addEventListener('pointerup', (e) => {
        if (drag?.kind === 'clip' && info) {
          const x = e.clientX - canvas.getBoundingClientRect().left;
          const start = Math.max(0, Math.round(x2t(x - drag.dx) * 100) / 100);
          if (Math.abs(start - drag.start) > 1e-3) call('anim.clip.move', {id: info.id, track: drag.track, index: drag.index, start});
        }
        drag = null;
      });
      const ro = new ResizeObserver(draw);
      ro.observe(canvas);
      const off = subscribe(ctx, ['selection', 'history', 'engine'], load);
      load();
      return {element: root, dispose: () => {off(); ro.disconnect();}};
    },
  };
}

// ------------------------------------------------------------------ 셀 지도

interface Cell {key: string; cell: [number, number]; state: string; lod: number; distance: number; triangles: number; nodes: number; bytes: number;
  over_budget: boolean; user_unloaded: boolean; focus: boolean}
interface Cells {origin: {key: string; cell: [number, number]}; streaming: boolean; total: number; loaded: number; loaded_triangles: number;
  loaded_bytes: number; focus: string[]; cells: Cell[]}

export function cellMapPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'v-cells', title: '셀 지도',
    create() {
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
    },
  };
}

// ------------------------------------------------------------------ 성능 그래프

interface Frames {frames: number[]; budget_ms: number; avg_ms: number; max_ms: number; p95_ms: number; over: number; fps: number}

export function perfGraphPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'v-perf', title: '성능 그래프',
    create() {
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
    },
  };
}
