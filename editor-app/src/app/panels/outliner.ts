// 아웃라이너: 노드 나무를 가상 목록으로 그린다(보이는 줄만 DOM). 찾기(t: tag: mat: layer:), 펼치기·접기,
// 눈(숨기기)·자물쇠(잠그기), 끌어 놓아 부모 바꾸기, F2 이름 바꾸기, Delete 지우기, 화살표 이동.
// 모든 바꾸기는 명령(selection.set, node.hide, node.lock, scene.reparent, scene.rename, scene.delete)이다.
import type {PanelDef} from '../dock.js';
import {h, panelFrame, subscribe, type PanelContext} from './common.js';
import {openContextMenu} from './context-menu.js';
import {flatten, parentMap, rangeIds, visibleRange, withAncestors, type Row, type TreeNode} from './outliner-model.js';

const KIND_MARK: Record<string, string> = {light: '☀', camera: '◉', sound: '♪', decal: '▣', mesh: '■', node: '◇', folder: '▤'};

export function outlinerPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'outliner', title: '아웃라이너',
    create() {
      const search = h('input', {type: 'search', placeholder: '찾기 (이름, t:light, tag:, mat:, layer:)', className: 'pr-search'});
      const sceneName = h('span', {class: 'pr-badge'});
      const {root, body} = panelFrame([search, sceneName]);
      body.classList.add('pr-vlist');
      body.setAttribute('role', 'tree');
      const spacer = h('div', {class: 'pr-vlist-spacer'});
      body.append(spacer);

      let nodes: TreeNode[] = [];
      let parents = new Map<number, number>();
      const expanded = new Set<number>();
      let filter: Set<number> | null = null;
      let matched = new Set<number>();
      let rows: Row[] = [];
      let selected = new Set<number>();
      let anchor = 0;
      let firstLoad = true;
      const rowH = () => parseFloat(getComputedStyle(body).getPropertyValue('--pr-row-h')) || 16;
      const call = (name: string, args: unknown) => {
        const r = ctx.engine()?.tryCall(name, args);
        if (r && !r.ok) console.warn(`${name}: ${r.error}`);
        return r;
      };

      // 보이는 줄만 그린다. 줄 DOM은 재사용한다(스크롤할 때 새로 만들지 않음).
      const pool: HTMLElement[] = [];
      let drawMs = 0, reloadMs = 0;
      // 이름을 고치는 동안에는 줄을 다시 그리지 않는다 (씬이 바뀌어도 치던 글자가 남게). 끝나면 밀린 것까지 그린다
      let finishRename: ((ok: boolean) => void) | null = null;
      const draw = () => {
        if (finishRename) return;
        const t0 = performance.now();
        drawRows();
        drawMs = performance.now() - t0;
      };
      const drawRows = () => {
        const height = rowH();
        spacer.style.height = `${rows.length * height}px`;
        const [first, last] = visibleRange(body.scrollTop, body.clientHeight, height, rows.length);
        let used = 0;
        for (let i = first; i < last; ++i, ++used) {
          const r = rows[i];
          let el = pool[used];
          if (!el) {
            el = h('div', {class: 'pr-row pr-vrow', role: 'treeitem', draggable: true},
              h('span', {class: 'pr-twisty'}), h('span', {class: 'pr-kind'}), h('span', {class: 'pr-name'}),
              h('span', {class: 'pr-toggle pr-eye', title: '숨기기 (H)'}), h('span', {class: 'pr-toggle pr-lock', title: '잠그기'}));
            pool.push(el);
            body.append(el);
          }
          el.style.display = '';
          el.style.top = `${i * height}px`;
          el.style.paddingLeft = `calc(var(--pr-indent) * ${r.depth} + 2px)`;
          el.dataset.index = String(i);
          el.dataset.id = String(r.id);
          el.setAttribute('aria-selected', String(selected.has(r.id)));
          el.setAttribute('aria-expanded', String(r.expanded));
          el.classList.toggle('dim', r.hidden);
          el.classList.toggle('match', matched.has(r.id));
          const [tw, kind, name, eye, lock] = el.children as unknown as HTMLElement[];
          tw.textContent = r.hasChildren ? (r.expanded ? '▾' : '▸') : '';
          kind.textContent = KIND_MARK[r.kind] ?? '';
          name.textContent = r.name || `(이름 없음 ${r.id})`;
          eye.textContent = r.hidden ? '◌' : '●';
          eye.classList.toggle('on', r.hidden);
          lock.textContent = r.locked ? '🔒︎' : '·';
          lock.classList.toggle('on', r.locked);
        }
        for (; used < pool.length; ++used) pool[used].style.display = 'none';
      };
      const relayout = () => {rows = flatten(nodes, expanded, filter); draw();};

      const readSelection = () => {
        const r = ctx.engine()?.tryCall('selection.get');
        selected = new Set(r?.ok ? ((r.result as {ids?: number[]}).ids ?? []) : []);
      };
      const reload = () => {
        const engine = ctx.engine();
        if (!engine) return;
        const t0 = performance.now();
        const r = engine.tryCall('scene.tree', {depth: 64, flags: true});
        if (!r.ok) return;
        const tree = r.result as {scene: string; nodes: TreeNode[]};
        nodes = tree.nodes;
        parents = parentMap(nodes);
        sceneName.textContent = tree.scene;
        if (firstLoad) {firstLoad = false; nodes.forEach((n) => expanded.add(n.id));}
        readSelection();
        if (search.value.trim()) runSearch(); else relayout();
        reloadMs = performance.now() - t0;
      };
      // 노드가 바뀔 때마다(손잡이로 끌 때는 프레임마다) 나무 전체를 다시 읽지 않게, 200ms에 한 번까지만 읽는다
      let reloadTimer: ReturnType<typeof setTimeout> | null = null;
      let lastReload = 0;
      const scheduleReload = () => {
        if (reloadTimer) return;
        const wait = Math.max(0, 200 - (performance.now() - lastReload));
        reloadTimer = setTimeout(() => {reloadTimer = null; lastReload = performance.now(); reload();}, wait);
      };

      const runSearch = () => {
        const q = search.value.trim();
        if (!q) {filter = null; matched = new Set(); return relayout();}
        const r = ctx.engine()?.tryCall('scene.find', {query: q, limit: 1000000});
        const ids = r?.ok ? (r.result as {nodes?: {id: number}[]; found?: {id: number}[]}) : null;
        const list = (ids?.nodes ?? ids?.found ?? []).map((n) => n.id);
        matched = new Set(list);
        filter = withAncestors(list, parents);
        relayout();
      };
      let searchTimer: ReturnType<typeof setTimeout> | null = null;
      search.addEventListener('input', () => {
        if (searchTimer) clearTimeout(searchTimer);
        searchTimer = setTimeout(runSearch, 150);
      });

      const select = (id: number, e: MouseEvent | KeyboardEvent) => {
        if (e.shiftKey && anchor) call('selection.set', {ids: rangeIds(rows, anchor, id), mode: 'replace'});
        else if (e.ctrlKey || e.metaKey) {call('selection.set', {ids: [id], mode: 'toggle'}); anchor = id;}
        else {call('selection.set', {ids: [id], mode: 'replace'}); anchor = id;}
      };
      const rowOf = (t: EventTarget | null) => (t as HTMLElement | null)?.closest<HTMLElement>('.pr-vrow');
      body.addEventListener('scroll', () => {finishRename?.(true); draw();});
      // 오른쪽 클릭: 그 줄을 고르고(이미 골랐으면 그대로) 3D 뷰와 같은 명령 메뉴를 연다
      body.addEventListener('contextmenu', (e) => {
        e.preventDefault();
        const engine = ctx.engine();
        if (!engine) return;
        const el = rowOf(e.target);
        if (el) {
          const r = rows[Number(el.dataset.index)];
          if (!selected.has(r.id)) {call('selection.set', {ids: [r.id], mode: 'replace'}); anchor = r.id;}
        } else call('selection.clear', {});
        openContextMenu(engine, e.clientX, e.clientY);
      });
      body.addEventListener('click', (e) => {
        const el = rowOf(e.target);
        if (!el) {if (e.target === body || e.target === spacer) call('selection.clear', {}); return;}
        const r = rows[Number(el.dataset.index)];
        const t = e.target as HTMLElement;
        if (t.classList.contains('pr-twisty')) {
          if (expanded.has(r.id)) expanded.delete(r.id); else expanded.add(r.id);
          return relayout();
        }
        if (t.classList.contains('pr-eye')) return void call('node.hide', {ids: [r.id], hidden: !r.hidden});
        if (t.classList.contains('pr-lock')) return void call('node.lock', {ids: [r.id], locked: !r.locked});
        select(r.id, e);
      });
      body.addEventListener('dblclick', (e) => {
        const el = rowOf(e.target);
        if (el) rename(rows[Number(el.dataset.index)]);
      });

      const rename = (r: Row) => {
        const el = pool.find((p) => p.dataset.id === String(r.id) && p.style.display !== 'none');
        if (!el) return;
        const name = el.querySelector('.pr-name') as HTMLElement;
        const input = h('input', {value: r.name, className: 'pr-rename'});
        name.replaceChildren(input);
        input.focus();
        input.select();
        let done = false;
        const finish = (ok: boolean) => {
          if (done) return;
          done = true;
          finishRename = null;
          if (ok && input.value.trim() && input.value !== r.name) call('scene.rename', {id: r.id, name: input.value.trim()});
          draw();
          body.focus();
        };
        input.addEventListener('keydown', (ev) => {
          ev.stopPropagation();
          if (ev.key === 'Enter') finish(true);
          if (ev.key === 'Escape') finish(false);
        });
        input.addEventListener('blur', () => finish(true));
        finishRename = finish;
      };

      body.addEventListener('keydown', (e) => {
        if ((e.target as HTMLElement).tagName === 'INPUT') return;
        const cur = rows.findIndex((r) => r.id === anchor);
        if (e.key === 'Delete' || e.key === 'Backspace') {
          if (selected.size) call('scene.delete', {ids: [...selected]});
        } else if (e.key === 'F2' && cur >= 0) rename(rows[cur]);
        else if ((e.key === 'ArrowDown' || e.key === 'ArrowUp') && rows.length) {
          const next = rows[Math.max(0, Math.min(rows.length - 1, cur + (e.key === 'ArrowDown' ? 1 : -1)))];
          select(next.id, e);
          const height = rowH(), y = rows.indexOf(next) * height;
          if (y < body.scrollTop) body.scrollTop = y;
          else if (y + height > body.scrollTop + body.clientHeight) body.scrollTop = y + height - body.clientHeight;
        } else if ((e.key === 'ArrowRight' || e.key === 'ArrowLeft') && cur >= 0) {
          const r = rows[cur];
          if (e.key === 'ArrowRight' && r.hasChildren) expanded.add(r.id);
          if (e.key === 'ArrowLeft') {
            if (r.expanded) expanded.delete(r.id);
            else if (r.parent) {call('selection.set', {ids: [r.parent], mode: 'replace'}); anchor = r.parent;}
          }
          relayout();
        } else if (e.key.toLowerCase() === 'h' && !e.ctrlKey && !e.metaKey && selected.size) {
          call('node.hide', {ids: [...selected]});
        } else return;
        e.preventDefault();
      });

      // 끌어 놓기: 다른 줄 위에 놓으면 그 아래로, 빈 곳에 놓으면 맨 위로
      body.addEventListener('dragstart', (e) => {
        const el = rowOf(e.target);
        if (!el || !e.dataTransfer) return;
        const id = Number(el.dataset.id);
        const ids = selected.has(id) ? [...selected] : [id];
        e.dataTransfer.setData('application/x-prism-nodes', JSON.stringify(ids));
        e.dataTransfer.effectAllowed = 'move';
      });
      body.addEventListener('dragover', (e) => {
        const types = e.dataTransfer?.types ?? [];
        if (!types.includes('application/x-prism-nodes') && !types.includes('application/x-prism-asset')) return;
        e.preventDefault();
        body.querySelectorAll('.drop').forEach((d) => d.classList.remove('drop'));
        rowOf(e.target)?.classList.add('drop');
      });
      body.addEventListener('dragleave', () => body.querySelectorAll('.drop').forEach((d) => d.classList.remove('drop')));
      body.addEventListener('drop', (e) => {
        // 에셋 브라우저에서 온 것: 재질은 그 노드에 입히고, 메시·프리팹은 그 노드 아래(빈 곳이면 맨 위)에 놓는다
        const asset = e.dataTransfer?.getData('application/x-prism-asset');
        if (asset) {
          e.preventDefault();
          body.querySelectorAll('.drop').forEach((d) => d.classList.remove('drop'));
          const t = rowOf(e.target);
          const id = t ? Number(t.dataset.id) : 0;
          if (e.dataTransfer?.getData('application/x-prism-asset-kind') === 'material') {
            if (id) call('material.assign', {ids: [id], material: asset});
          } else call('asset.place', {id: asset, ...(id ? {parent: id} : {})});
          return;
        }
        const data = e.dataTransfer?.getData('application/x-prism-nodes');
        body.querySelectorAll('.drop').forEach((d) => d.classList.remove('drop'));
        if (!data) return;
        e.preventDefault();
        const ids = JSON.parse(data) as number[];
        const target = rowOf(e.target);
        const parent = target ? Number(target.dataset.id) : 0;
        if (ids.includes(parent)) return;
        call('scene.reparent', {ids, parent, keep_world: true});
        if (parent) expanded.add(parent);
      });

      new ResizeObserver(draw).observe(body);
      const offs = [
        subscribe(ctx, ['nodes'], scheduleReload),
        subscribe(ctx, ['engine'], reload),
        subscribe(ctx, ['selection'], () => {readSelection(); draw();}),
      ];
      reload();
      // 검사가 쓰는 것: 그린 줄 수, 펼친 줄 수
      (root as HTMLElement & {prismOutliner?: unknown}).prismOutliner = {rows: () => rows.length,
        drawn: () => pool.filter((p) => p.style.display !== 'none').length, reload, drawMs: () => drawMs, reloadMs: () => reloadMs};
      return {element: root, dispose: () => offs.forEach((o) => o())};
    },
  };
}
