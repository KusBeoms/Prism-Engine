// 재질 라이브러리(온라인): 에셋 창 안에서 찾고, 미리 보고, 크기를 보고 받아서 바로 입힌다.
// 목록·미리보기·받기는 모두 엔진의 texlib.* 명령이다(MCP 도구와 같은 길). 이 화면을 열기 전에는 인터넷에 아무것도 묻지 않는다.
import {fmtBytes, h, subscribe, type EditorApp, type PanelView} from '@prism/editor';
import {ASSET_MIME} from './mime.js';

export interface LibraryItem {id: string; name: string; category: string; tags: string[]; source: string;
  cached: boolean; fetching: boolean; material: string; bytes?: number}
interface Catalog {state: 'none' | 'loading' | 'ready' | 'error'; error?: string; total?: number; items?: LibraryItem[];
  sizes_pending?: boolean; categories?: {name: string; count: number}[]}

const PAGE = 60;
const POLL_MS = 300;

/** 단추에 쓸 글: 받기 전에는 받을 크기를 보인다 */
export function fetchLabel(it: Pick<LibraryItem, 'cached' | 'bytes' | 'fetching' | 'material'>): string {
  if (it.fetching) return '받는 중…';
  if (it.cached) return '재질 만들기 (받아 둠)';
  return it.bytes === undefined ? '받기 (크기 모름)' : `받기 (${fmtBytes(it.bytes)})`;
}

export function libraryView(app: EditorApp, showMaterial: (id: string) => void): PanelView {
  const search = h('input', {type: 'search', className: 'pr-search', placeholder: '재질 찾기 (영어: brick, wood, asphalt …)'});
  const count = h('span', {class: 'pr-badge'});
  const cats = h('div', {class: 'pr-asset-folders', role: 'tree'});
  const grid = h('div', {class: 'pr-asset-grid', tabIndex: 0});
  const detail = h('div', {class: 'pr-lib-detail'});
  const body = h('div', {class: 'pr-panel-body pr-asset-body pr-lib-body'}, cats, grid, detail);
  const root = h('div', {class: 'pr-lib'}, h('div', {class: 'pr-panel-toolbar'}, search, count), body);

  let category = '', limit = PAGE, selected = '';
  let cat: Catalog = {state: 'none'};
  const urls = new Map<string, string>();
  const failed = new Set<string>();
  let timer: ReturnType<typeof setTimeout> | null = null;
  const call = <T>(name: string, args: unknown = {}): T | null => {
    const r = app.engine()?.tryCall(name, args);
    if (r && !r.ok) app.notify('warn', r.error);
    return r?.ok ? r.result as T : null;
  };

  const apply = (it: LibraryItem) => {
    const r = app.engine()?.tryCall('material.assign', {material: it.material});
    if (r) app.notify(r.ok ? 'info' : 'warn', r.ok ? `재질 입힘: ${it.name}` : r.error);
  };
  const fetchIt = (it: LibraryItem) => {
    if (call('texlib.fetch', {id: it.id})) refresh();
  };

  const drawDetail = () => {
    const it = cat.items?.find((x) => x.id === selected);
    if (!it) return detail.replaceChildren(h('div', {class: 'pr-empty'}, '재질을 고르면 크기와 받기 단추가 나옵니다.'));
    const img = h('div', {class: 'pr-lib-preview'});
    const url = urls.get(it.id);
    if (url) img.style.backgroundImage = `url("${url}")`;
    const act = h('button', {class: 'primary', textContent: it.material ? '고른 노드에 입히기' : fetchLabel(it), disabled: it.fetching});
    act.addEventListener('click', () => it.material ? apply(it) : fetchIt(it));
    const rows: Node[] = [img, h('div', {class: 'pr-lib-name'}, it.name), h('div', {class: 'pr-lib-sub'}, it.category), act];
    if (it.material) {
      const go = h('button', {textContent: '내 에셋에서 보기'});
      go.addEventListener('click', () => showMaterial(it.material));
      rows.push(go);
    }
    rows.push(h('div', {class: 'pr-lib-sub'}, it.tags.join(', ')), h('div', {class: 'pr-lib-sub'}, `CC0 · ${it.source}`));
    detail.replaceChildren(...rows);
  };

  const tile = (it: LibraryItem) => {
    const swatch = h('div', {class: 'pr-asset-thumb'});
    const url = urls.get(it.id);
    if (url) {swatch.classList.add('map'); swatch.style.backgroundImage = `url("${url}")`;}
    else if (failed.has(it.id)) {swatch.classList.add('none'); swatch.textContent = '그림 없음';}
    const mark = it.fetching ? '받는 중' : it.material ? '받음' : '';
    const el = h('div', {class: 'pr-asset-tile', draggable: !!it.material, title: `${it.name}\n${it.category}${it.material || it.bytes === undefined ? '' : `\n${fmtBytes(it.bytes)}`}`},
      swatch, h('div', {class: 'pr-asset-name'}, it.name));
    if (mark) swatch.append(h('span', {class: 'pr-lib-mark'}, mark));
    el.dataset.id = it.id;
    el.setAttribute('aria-selected', String(it.id === selected));
    el.addEventListener('click', () => {
      selected = it.id;
      grid.querySelectorAll('.pr-asset-tile').forEach((t) => t.setAttribute('aria-selected', String((t as HTMLElement).dataset.id === selected)));
      drawDetail();
    });
    el.addEventListener('dragstart', (e) => {
      e.dataTransfer?.setData(ASSET_MIME, it.material);
      e.dataTransfer?.setData('application/x-prism-asset-kind', 'material');
    });
    return el;
  };

  let drawn = '';
  const draw = () => {
    if (cat.state !== 'ready') {
      drawn = '';
      count.textContent = '';
      cats.replaceChildren();
      detail.replaceChildren();
      const box = h('div', {class: 'pr-empty'}, cat.state === 'error' ? cat.error ?? '목록을 받지 못함' : '재질 목록을 받는 중…');
      if (cat.state === 'error') {
        const again = h('button', {textContent: '다시 시도'});
        again.addEventListener('click', () => {
          const s = call<{base_url: string}>('texlib.status');
          failed.clear();
          if (s && call('texlib.configure', {base_url: s.base_url})) refresh();
        });
        box.append(h('br'), again);
      }
      grid.replaceChildren(box);
      return;
    }
    // 묻는 동안 바뀐 것이 없으면 그대로 둔다(누르는 중인 타일이 바뀌지 않게)
    const items = cat.items ?? [];
    const now = JSON.stringify([category, cat.total, items, items.map((i) => urls.has(i.id) || failed.has(i.id))]);
    if (now === drawn) return;
    drawn = now;
    count.textContent = `${cat.total ?? 0}개 · CC0`;
    const all = (cat.categories ?? []).reduce((n, c) => n + c.count, 0);
    cats.replaceChildren(...[{name: '', count: all}, ...(cat.categories ?? [])].map((c) => {
      const row = h('div', {class: 'pr-row', role: 'treeitem', title: c.name || '모두'}, h('span', {class: 'pr-name'}, c.name || '모두'), h('span', {class: 'pr-lib-count'}, String(c.count)));
      row.setAttribute('aria-selected', String(c.name === category));
      row.addEventListener('click', () => {category = c.name; limit = PAGE; grid.scrollTop = 0; refresh();});
      return row;
    }));
    grid.replaceChildren(...items.map(tile));
    if (!items.length) grid.append(h('div', {class: 'pr-empty'}, '맞는 재질이 없습니다. 이름과 태그는 영어입니다.'));
    if ((cat.total ?? 0) > items.length) {
      const more = h('button', {class: 'pr-lib-more', textContent: `더 보기 (${(cat.total ?? 0) - items.length}개 남음)`});
      more.addEventListener('click', () => {limit += PAGE; refresh();});
      grid.append(more);
    }
    drawDetail();
  };

  const refresh = () => {
    if (timer) {clearTimeout(timer); timer = null;}
    if (!root.offsetParent) return;  // 가려져 있으면 묻지 않는다. 보이게 되면 다시 부른다
    const c = call<Catalog>('texlib.catalog', {query: search.value.trim(), category, limit});
    if (!c) return;
    cat = c;
    let waiting = c.state === 'loading';
    if (c.state === 'ready') {
      const items = c.items ?? [];
      const want = items.filter((i) => !urls.has(i.id) && !failed.has(i.id)).map((i) => i.id);
      if (want.length) {
        const p = call<{ready: Record<string, string>; failed?: string[]}>('texlib.preview', {ids: want.slice(0, 200), data: true});
        for (const [id, url] of Object.entries(p?.ready ?? {})) urls.set(id, url);
        for (const id of p?.failed ?? []) failed.add(id);
      }
      waiting = items.some((i) => i.fetching || (!urls.has(i.id) && !failed.has(i.id))) || !!c.sizes_pending;
    }
    draw();
    if (waiting) timer = setTimeout(refresh, POLL_MS);
  };

  let typing: ReturnType<typeof setTimeout> | null = null;
  search.addEventListener('input', () => {
    if (typing) clearTimeout(typing);
    typing = setTimeout(() => {limit = PAGE; refresh();}, 200);
  });
  const off = subscribe(app, ['engine', 'assets'], refresh);
  const seen = new ResizeObserver(refresh);  // 탭이 앞으로 올 때
  seen.observe(root);
  return {element: root, dispose: () => {off(); seen.disconnect(); if (timer) clearTimeout(timer); if (typing) clearTimeout(typing);}};
}
