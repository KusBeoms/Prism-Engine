// 기록·알림, 되돌리기 기록
import {h, panelFrame, subscribe, type PanelContext, type PanelView} from '@prism/editor';

export function consolePanel(ctx: PanelContext): PanelView {
  const {root, body} = panelFrame();
  const render = () => {
    const engine = ctx.engine();
    if (!engine) return;
    const r = engine.tryCall('log.list', {limit: 200});
    if (!r.ok) return;
    const entries = (r.result as {entries: {seq: number; level: string; message: string; source: string; node?: number; scene?: string}[]}).entries;
    body.replaceChildren(...entries.map((e) => {
      const row = h('div', {class: 'pr-row'},
        h('span', {class: e.level}, `${e.level === 'info' ? '·' : e.level === 'warn' ? '!' : '×'} ${e.message}`));
      row.title = e.source;
      // 원인 노드가 있는 알림은 누르면 그 노드를 고른다(다른 씬이면 그 씬을 연다)
      if (e.node) row.addEventListener('click', () => {
        const engine = ctx.engine();
        if (e.scene) engine?.tryCall('scene.open', {name: e.scene});
        engine?.tryCall('selection.set', {ids: [e.node], mode: 'replace'});
      });
      return row;
    }));
    body.scrollTop = body.scrollHeight;
  };
  const off = subscribe(ctx, ['log', 'engine'], render);
  render();
  return {element: root, dispose: off};
}

export function historyPanel(ctx: PanelContext): PanelView {
  const {root, body} = panelFrame();
  const render = () => {
    const engine = ctx.engine();
    if (!engine) return;
    const r = engine.tryCall('edit.history', {limit: 200});
    if (!r.ok) return;
    const hist = r.result as {position: number; entries: {index: number; label: string; origin: string; applied: boolean}[]};
    body.replaceChildren(...hist.entries.map((e) => {
      // AI(MCP)가 한 것은 ImGui 기록처럼 보라색으로 (사람과 AI가 같은 기록을 쓴다)
      const row = h('div', {class: `pr-row${e.applied ? '' : ' undone'}${e.origin === 'mcp' ? ' ai' : ''}`}, `${e.origin === 'mcp' ? 'AI · ' : ''}${e.label}`);
      if (e.origin === 'mcp') row.title = 'AI(MCP)가 한 일';
      row.addEventListener('click', () => ctx.engine()?.tryCall('edit.jump', {index: e.index}));
      return row;
    }));
    if (!hist.entries.length) body.append(h('div', {class: 'pr-empty'}, '기록이 없습니다'));
  };
  const off = subscribe(ctx, ['history', 'engine'], render);
  render();
  return {element: root, dispose: off};
}
