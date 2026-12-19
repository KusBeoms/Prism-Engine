// 작은 창들: 3D 뷰, 플레이 뷰(자리), 에셋(자리), 기록·알림, 되돌리기 기록.
// 아웃라이너는 outliner.ts, 인스펙터는 inspector.ts.
import type {PanelDef} from '../dock.js';
import {h, panelFrame, subscribe, type PanelContext} from './common.js';


export function scenePanel(ctx: PanelContext, canvas: HTMLCanvasElement, message: HTMLElement): PanelDef {
  return {
    component: 'scene', title: '3D 뷰',
    create() {
      const root = h('div', {class: 'pr-view'}, canvas, message);
      canvas.addEventListener('contextmenu', (e) => e.preventDefault());
      // 뷰를 누르면 키가 엔진으로 간다(엔진은 캔버스 포커스일 때만 키를 받는다)
      canvas.addEventListener('pointerdown', () => canvas.focus());
      void ctx;
      return {element: root};
    },
  };
}

export function playPanel(): PanelDef {
  return {
    component: 'play', title: '플레이 뷰',
    create: () => ({element: h('div', {class: 'pr-empty'}, '플레이 카메라 화면은 다음 단계에서 붙입니다. 지금은 3D 뷰에서 플레이하세요.')}),
  };
}

export function projectPanel(): PanelDef {
  return {
    component: 'project', title: '에셋',
    create: () => ({element: h('div', {class: 'pr-empty'}, '에셋 브라우저는 다음 단계에서 붙입니다.')}),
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
        const entries = (r.result as {entries: {seq: number; level: string; message: string; source: string}[]}).entries;
        body.replaceChildren(...entries.map((e) => h('div', {class: 'pr-row'},
          h('span', {class: e.level}, `${e.level === 'info' ? '·' : e.level === 'warn' ? '!' : '×'} ${e.message}`))));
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
          const row = h('div', {class: `pr-row${e.applied ? '' : ' undone'}`}, `${e.origin === 'mcp' ? 'AI · ' : ''}${e.label}`);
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
