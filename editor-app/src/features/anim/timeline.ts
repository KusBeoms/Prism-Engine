// 애니메이션 타임라인. anim.* 명령만 부른다(MCP와 같은 명령, 같은 기록).
import {fit, h, icon, subscribe, token, viewFrame, type PanelContext, type PanelView} from '@prism/editor';

interface AnimInfo {
  id: number;
  clips: {index: number; name: string; length: number; key_times: number[]; root: boolean; events: {time: number; name: string}[]}[];
  tracks: {mode: string; items: {clip: number; name: string; start: number; end: number}[]}[];
  time: number; length: number; active: number; loop: boolean; autoplay: string;
}

export function timelinePanel(ctx: PanelContext): PanelView {
  const label = h('span', {class: 'pr-badge'});
  const toStart = h('button', {class: 'pr-ibtn', title: '처음으로'});
  toStart.append(icon('step'));
  toStart.style.transform = 'scaleX(-1)';
  const setup = h('button', {textContent: '애니메이터 만들기', title: '고른 노드를 애니메이터로 (anim.setup)'});
  const key = h('button', {textContent: '키 찍기', title: '고른 관절의 지금 값으로 키 (anim.key.set)'});
  const eventName = h('input', {type: 'text', placeholder: '사건 이름', title: '게임 스크립트의 onAnimation이 받을 이름 (발소리, 타격)', maxLength: 80});
  eventName.style.width = '96px';
  const event = h('button', {textContent: '사건 두기', title: '재생 헤드에 사건을 둔다. 이미 있으면 지운다 (anim.event.set)'});
  const auto = h('select', {class: 'pr-select', title: '게임이 시작될 때 재생할 클립 (anim.set autoplay)'});
  const travel = h('input', {type: 'checkbox'});
  const travelBox = h('label', {class: 'pr-inline', title: '게임에서 이 클립의 이동량으로 캐릭터를 옮긴다 (anim.clip.set root)'}, travel, ' 이동량으로 옮기기');
  const {root, canvas, tip} = viewFrame([toStart, key, eventName, event, travelBox, auto, setup, h('span', {class: 'pr-vt-spacer'}), label]);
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
  event.onclick = () => {
    if (!info) return;
    const clip = info.clips.find((c) => c.index === info!.active);
    const here = clip?.events.find((e) => Math.abs(e.time - info!.time) <= 0.01 && (!eventName.value || e.name === eventName.value));
    call('anim.event.set', {id: info.id, ...(here ? {name: here.name, remove: true} : {name: eventName.value.trim()})});
  };
  travel.onchange = () => info && call('anim.clip.set', {id: info.id, clip: info.active, root: travel.checked});
  auto.onchange = () => info && call('anim.set', {id: info.id, autoplay: auto.value});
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
    for (const el of [eventName, event, travelBox, auto]) el.hidden = !info;
    travel.checked = !!info?.clips.find((c) => c.index === info!.active)?.root;
    auto.replaceChildren(...['', ...(info?.clips.map((c) => c.name) ?? [])].map((name) => h('option', {value: name, textContent: name ? `시작할 때: ${name}` : '시작할 때 재생 안 함'})));
    auto.value = info?.autoplay ?? '';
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
    // 사건
    if (active?.events.length) {
      const y = keyRow + ROW;
      g.fillStyle = fg2; g.fillText('사건', 8, y + ROW / 2 - 2);
      for (const ev of active.events) {
        const x = t2x(ev.time);
        g.fillStyle = accent; g.fillRect(Math.round(x), y + 3, 2, ROW - 10);
        g.fillStyle = fg2; g.fillText(ev.name, x + 5, y + ROW / 2 - 2);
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
}
