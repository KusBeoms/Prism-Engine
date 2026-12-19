// 1단계 창들. 핵심 창(아웃라이너·인스펙터·에셋)의 제대로 된 판은 2단계에서 채운다.
// 여기서는 변경 토픽이 창까지 오는지, 명령 다리로 고르기·되돌리기가 되는지 보일 만큼만 그린다.
import type {PanelDef} from '../dock.js';
import {h, panelFrame, subscribe, type PanelContext} from './common.js';

interface TreeNode {id: number; name: string; components: string[]; children: TreeNode[]; more?: number}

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

export function outlinerPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'outliner', title: '아웃라이너',
    create() {
      const {root, body} = panelFrame([h('span', {class: 'pr-badge', textContent: ''})]);
      const sceneName = root.querySelector('.pr-badge') as HTMLElement;
      let selected = new Set<number>();
      const render = () => {
        const engine = ctx.engine();
        body.replaceChildren();
        if (!engine) return body.append(h('div', {class: 'pr-empty'}, '엔진을 준비하는 중…'));
        const r = engine.tryCall('scene.tree', {depth: 64});
        if (!r.ok) return body.append(h('div', {class: 'pr-empty'}, r.error));
        const tree = r.result as {scene: string; nodes: TreeNode[]};
        sceneName.textContent = tree.scene;
        selected = new Set((engine.tryCall('selection.get') as {ok: boolean; result?: {ids?: number[]}}).result?.ids ?? []);
        const rows: HTMLElement[] = [];
        const walk = (n: TreeNode, depth: number) => {
          const row = h('div', {class: 'pr-row', role: 'treeitem'}, n.name || `(이름 없음 ${n.id})`);
          row.style.paddingLeft = `calc(var(--pr-indent) * ${depth} + 4px)`;
          row.dataset.id = String(n.id);
          row.setAttribute('aria-selected', String(selected.has(n.id)));
          row.addEventListener('click', (e) => {
            const mode = e.ctrlKey || e.metaKey ? 'toggle' : e.shiftKey ? 'add' : 'replace';
            ctx.engine()?.tryCall('selection.set', {ids: [n.id], mode});
          });
          rows.push(row);
          n.children.forEach((c) => walk(c, depth + 1));
        };
        tree.nodes.forEach((n) => walk(n, 0));
        if (!rows.length) body.append(h('div', {class: 'pr-empty'}, '노드가 없습니다'));
        body.append(...rows);
      };
      const markSelection = () => {
        const engine = ctx.engine();
        if (!engine) return;
        selected = new Set((engine.tryCall('selection.get') as {ok: boolean; result?: {ids?: number[]}}).result?.ids ?? []);
        body.querySelectorAll<HTMLElement>('.pr-row').forEach((row) =>
          row.setAttribute('aria-selected', String(selected.has(Number(row.dataset.id)))));
      };
      const offs = [subscribe(ctx, ['nodes', 'engine'], render), subscribe(ctx, ['selection'], markSelection)];
      render();
      return {element: root, dispose: () => offs.forEach((o) => o())};
    },
  };
}

export function inspectorPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'inspector', title: '인스펙터',
    create() {
      const {root, body} = panelFrame();
      const render = () => {
        body.replaceChildren();
        const engine = ctx.engine();
        if (!engine) return;
        const ids = ((engine.tryCall('selection.get') as {result?: {ids?: number[]}}).result?.ids) ?? [];
        if (ids.length !== 1) {
          body.append(h('div', {class: 'pr-empty'}, ids.length ? `${ids.length}개 고름` : '고른 노드가 없습니다'));
          return;
        }
        const r = engine.tryCall('scene.node', {id: ids[0]});
        if (!r.ok) return body.append(h('div', {class: 'pr-empty'}, r.error));
        const node = r.result as {name?: string; components?: Record<string, unknown>};
        body.append(h('div', {class: 'pr-field-row'}, h('span', {}, '이름'), h('span', {class: 'pr-field'}, node.name ?? '')));
        for (const [name, value] of Object.entries(node.components ?? {})) {
          const block = h('div', {class: 'pr-component'}, h('div', {class: 'pr-component-header'}, name));
          if (value && typeof value === 'object')
            for (const [k, v] of Object.entries(value as Record<string, unknown>))
              block.append(h('div', {class: 'pr-field-row'}, h('span', {}, k), h('span', {class: 'pr-field'}, JSON.stringify(v))));
          body.append(block);
        }
        body.append(h('div', {class: 'pr-empty'}, '값 고치기 칸은 다음 단계에서 명령 스키마로 만듭니다.'));
      };
      const off = subscribe(ctx, ['selection', 'nodes', 'engine'], render);
      render();
      return {element: root, dispose: off};
    },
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
