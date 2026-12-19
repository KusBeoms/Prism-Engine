// 작은 창들: 3D 뷰, 플레이 뷰(자리), 기록·알림, 되돌리기 기록.
// 아웃라이너는 outliner.ts, 인스펙터는 inspector.ts.
import type {PanelDef} from '../dock.js';
import {h, panelFrame, subscribe, type PanelContext} from './common.js';
import {viewToolbar} from './viewtools.js';


export function scenePanel(ctx: PanelContext, canvas: HTMLCanvasElement, message: HTMLElement): PanelDef {
  return {
    component: 'scene', title: '3D 뷰',
    create() {
      const view = h('div', {class: 'pr-view'}, canvas, message);
      // 카메라 자리(셀·월드 좌표)는 상태 줄에 보인다
      const tools = viewToolbar(ctx, canvas, (s) => window.dispatchEvent(new CustomEvent('prism:camera', {detail: s})));
      const root = h('div', {class: 'pr-view-wrap'}, tools.el, view);
      canvas.addEventListener('contextmenu', (e) => e.preventDefault());
      // 뷰를 누르면 키가 엔진으로 간다(엔진은 캔버스 포커스일 때만 키를 받는다)
      canvas.addEventListener('pointerdown', () => canvas.focus());
      // 에셋 브라우저의 메시·프리팹을 3D 뷰에 놓기
      canvas.addEventListener('dragover', (e) => {if (e.dataTransfer?.types.includes('application/x-prism-asset')) e.preventDefault();});
      canvas.addEventListener('drop', (e) => {
        const id = e.dataTransfer?.getData('application/x-prism-asset');
        if (!id || e.dataTransfer?.getData('application/x-prism-asset-kind') === 'material') return;
        e.preventDefault();
        const r = ctx.engine()?.tryCall('asset.place', {id});
        if (r && !r.ok) console.warn(`asset.place: ${r.error}`);
      });
      return {element: root, dispose: tools.dispose};
    },
  };
}

export function playPanel(): PanelDef {
  return {
    component: 'play', title: '플레이 뷰',
    create: () => ({element: h('div', {class: 'pr-empty'}, '플레이 카메라 화면은 다음 단계에서 붙입니다. 지금은 3D 뷰에서 플레이하세요.')}),
  };
}

export function consolePanel(ctx: PanelContext): PanelDef {
  return {
    component: 'console', title: '기록·알림',
    create() {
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
    },
  };
}

export function historyPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'history', title: '되돌리기 기록',
    create() {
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
    },
  };
}
