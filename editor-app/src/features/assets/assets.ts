// 에셋 브라우저(Unity Project 창 자리): 왼쪽 폴더, 오른쪽 타일(메시·프리팹·재질). 찾기·종류 거르기·타일 크기.
// 두 번 누르면 씬에 놓고(asset.place), 타일을 폴더에 끌어 놓으면 옮기고(asset.move), 재질 타일을 아웃라이너 줄에
// 놓으면 그 노드에 입힌다(material.assign). F2 이름 바꾸기(asset.rename), 쓰는 곳 고르기(asset.usages).
import {askText, h, panelFrame, subscribe, type EditorApp, type PanelContext, type PanelView} from '@prism/editor';
import {libraryView} from './library.js';
import {ASSET_MIME} from './mime.js';
import {cssColor, Thumbs} from './thumbs.js';

export {ASSET_MIME};

export interface AssetItem {id: string; kind: 'mesh' | 'prefab' | 'material'; name: string; folder: string; path: string;
  triangles?: number; nodes?: number; color?: number[]; base_map?: string; version?: number}
interface AssetList {root: string; items: AssetItem[]; folders: string[]}

const RELOAD_MS = 120;
const KIND_TEXT: Record<string, string> = {mesh: '메시', prefab: '프리팹', material: '재질'};

/** 폴더 목록 → 들여쓰기 나무 줄([경로, 깊이, 이름]) */
export function folderRows(folders: string[]): [string, number, string][] {
  return [...new Set(folders)].sort((a, b) => a.localeCompare(b)).map((f) => {
    const parts = f ? f.split('/') : [];
    return [f, parts.length, parts.at(-1) ?? '전체'];
  });
}

/** 에셋 창: 내 에셋과 온라인 재질 라이브러리를 위쪽 단추로 오간다. 라이브러리는 처음 누를 때 만든다(그 전에는 인터넷을 쓰지 않는다) */
export function assetsPanel(ctx: EditorApp): PanelView {
  const mine = myAssets(ctx);
  let library: PanelView | null = null;
  const root = h('div', {class: 'pr-assets'});
  const tabs = h('div', {class: 'pr-seg pr-asset-source', role: 'tablist'});
  const show = (which: 'mine' | 'library') => {
    if (which === 'library' && !library) {
      library = libraryView(ctx, (id) => {show('mine'); mine.reveal(id);});
      root.append(library.element);
    }
    mine.element.hidden = which !== 'mine';
    if (library) library.element.hidden = which !== 'library';
    (which === 'mine' ? mine : library!).element.querySelector('.pr-panel-toolbar')!.prepend(tabs);  // 낮은 창에서 줄을 아낀다
    tabs.querySelectorAll('button').forEach((b) => b.setAttribute('aria-pressed', String(b.dataset.source === which)));
  };
  for (const [id, title, tip] of [['mine', '내 에셋', '이 작업의 메시·프리팹·재질'],
    ['library', '재질 라이브러리', '온라인 CC0 재질을 찾아 받기 (인터넷 사용)']] as const) {
    const b = h('button', {textContent: title, title: tip, role: 'tab'});
    b.dataset.source = id;
    b.addEventListener('click', () => show(id));
    tabs.append(b);
  }
  root.append(mine.element);
  show('mine');
  return {element: root, dispose: () => {mine.dispose?.(); library?.dispose?.();}};
}

function myAssets(ctx: PanelContext): PanelView & {reveal(id: string): void} {
  const search = h('input', {type: 'search', className: 'pr-search', placeholder: '에셋 찾기'});
  const kind = h('select', {className: 'pr-input'});
  for (const [v, t] of [['all', '모두'], ['mesh', '메시'], ['prefab', '프리팹'], ['material', '재질']])
    kind.append(h('option', {value: v, textContent: t}));
  const size = h('input', {type: 'range', min: '48', max: '128', value: '72', title: '타일 크기'});
  const newFolder = h('button', {textContent: '새 폴더', title: '지금 폴더 아래에 새 폴더'});
  const {root, body} = panelFrame([search, kind, newFolder, size]);
  const tree = h('div', {class: 'pr-asset-folders', role: 'tree'});
  const grid = h('div', {class: 'pr-asset-grid', tabIndex: 0});
  body.classList.add('pr-asset-body');
  body.append(tree, grid);
  let folder = '';
  let selected = '';
  let items: AssetItem[] = [];
  let late: ReturnType<typeof setTimeout> | null = null;
  let shown = true, stale = false, dragging = false;
  let drawn = '';  // 지금 그려 둔 목록
  const thumbs = new Thumbs((ids) => ctx.engine()?.tryCall('asset.preview', {ids}), grid);
  const call = (name: string, args: unknown) => {
    const r = ctx.engine()?.tryCall(name, args);
    if (r && !r.ok) console.warn(`${name}: ${r.error}`);
    return r;
  };

  const load = () => {
    if (late) clearTimeout(late);
    late = null;
    dragging = stale = false;
    const r = call('asset.list', {kind: kind.value, query: search.value, ...(folder ? {folder} : {})});
    if (!r?.ok) {drawn = ''; grid.replaceChildren(h('div', {class: 'pr-empty'}, '에셋을 읽지 못함')); return;}
    // 목록이 그대로면 줄과 타일을 갈아 끼우지 않는다: 누르고 있거나 막 끌기 시작한 타일이 사라지지 않게
    const now = JSON.stringify([folder, selected, r.result]);
    if (now === drawn) return;
    drawn = now;
    let folders: string[];
    ({items, folders} = r.result as AssetList);
    tree.replaceChildren(...folderRows(folders).map(([path, depth, name]) => {
      const row = h('div', {class: 'pr-row', role: 'treeitem'}, `▤ ${name}`);
      row.style.paddingLeft = `calc(var(--pr-indent) * ${depth} + 4px)`;
      row.dataset.folder = path;
      row.setAttribute('aria-selected', String(path === folder));
      row.addEventListener('click', () => {folder = path; load();});
      row.addEventListener('dragover', (e) => {if (e.dataTransfer?.types.includes(ASSET_MIME)) e.preventDefault();});
      row.addEventListener('drop', (e) => {
        const id = e.dataTransfer?.getData(ASSET_MIME);
        if (!id) return;
        e.preventDefault();
        call('asset.move', {id, folder: path});
        load();
      });
      return row;
    }));
    thumbs.reset();
    grid.replaceChildren(...items.map((it) => {
      const swatch = h('div', {class: `pr-asset-thumb ${it.kind}`}, it.kind === 'material' ? '' : it.kind === 'prefab' ? '◇' : '■');
      if (it.kind === 'material' && it.color) {
        swatch.style.backgroundColor = cssColor(it.color);
        // 바탕색 그림이 있으면 색은 대개 흰색(그림에 곱하는 값)이라 색만으로는 흰 네모가 된다. 보이는 타일만 그림을 만들어 온다
        if (it.base_map) thumbs.show(swatch, it.id, `${it.id}@${it.version ?? 0}`);
      }
      const tile = h('div', {class: 'pr-asset-tile', draggable: true, title: `${KIND_TEXT[it.kind]} · ${it.path}`},
        swatch, h('div', {class: 'pr-asset-name'}, it.name));
      tile.dataset.id = it.id;
      tile.setAttribute('aria-selected', String(it.id === selected));
      tile.addEventListener('click', () => {selected = it.id; grid.querySelectorAll('.pr-asset-tile').forEach((t) =>
        t.setAttribute('aria-selected', String((t as HTMLElement).dataset.id === selected)));});
      tile.addEventListener('dblclick', () => {if (it.kind !== 'material') call('asset.place', {id: it.id});});
      tile.addEventListener('dragstart', (e) => {
        dragging = true;
        e.dataTransfer?.setData(ASSET_MIME, it.id);
        e.dataTransfer?.setData('application/x-prism-asset-kind', it.kind);
      });
      return tile;
    }));
    if (!items.length) grid.append(h('div', {class: 'pr-empty'}, '에셋이 없습니다. 가져오기나 프리팹 만들기로 생깁니다.'));
  };

  grid.addEventListener('keydown', (e) => {
    const it = items.find((i) => i.id === selected);
    if (!it) return;
    if (e.key === 'F2') {
      const label = grid.querySelector<HTMLElement>(`.pr-asset-tile[data-id="${it.id}"] .pr-asset-name`);
      if (label) void askText(label, it.name).then((name) => {if (name) {call('asset.rename', {id: it.id, name}); load();}});
    } else if (e.key === 'Enter') {
      if (it.kind !== 'material') call('asset.place', {id: it.id});
    } else if (e.key.toLowerCase() === 'u' && e.shiftKey) {
      // 쓰는 곳: 지금 씬에서 그 에셋을 쓰는 노드를 고른다
      const r = call('asset.usages', {id: it.id});
      const ids = r?.ok ? ((r.result as {nodes?: {id: number; scene?: string}[]}).nodes ?? []).map((n) => n.id) : [];
      if (ids.length) call('selection.set', {ids, mode: 'replace'});
    } else return;
    e.preventDefault();
    e.stopPropagation();
  });
  newFolder.addEventListener('click', () => {
    const slot = h('div', {class: 'pr-row'});
    tree.append(slot);
    void askText(slot, '새 폴더').then((name) => {
      slot.remove();
      if (name) {call('asset.folder.create', {path: folder ? `${folder}/${name}` : name}); load();}
    });
  });
  let timer: ReturnType<typeof setTimeout> | null = null;
  search.addEventListener('input', () => {if (timer) clearTimeout(timer); timer = setTimeout(load, 150);});
  kind.addEventListener('change', load);
  size.addEventListener('input', () => grid.style.setProperty('--pr-tile', `${size.value}px`));
  // 엔진이 에셋이 달라졌다고 할 때만 다시 읽는다(노드 편집마다 읽으면 에셋이 많은 작업에서 편집이 끊긴다).
  // 재질 값을 끄는 동안처럼 잇달아 오면 멈춘 뒤 한 번, 창이 가려져 있거나 타일을 끄는 동안이면 끝난 뒤에 읽는다
  const refresh = () => {
    if (late) clearTimeout(late);
    late = null;
    if (!shown || dragging) {stale = true; return;}
    late = setTimeout(() => {if (dragging) stale = true; else load();}, RELOAD_MS);
  };
  grid.addEventListener('dragend', () => {
    dragging = false;
    if (stale && shown) load();
  });
  const eye = typeof IntersectionObserver === 'undefined' ? null : new IntersectionObserver((list) => {
    shown = list.at(-1)!.isIntersecting;
    if (shown && stale && !dragging) load();
  });
  eye?.observe(root);
  const offs = [subscribe(ctx, ['assets'], refresh), subscribe(ctx, ['engine'], load)];
  load();
  // 다른 화면에서 온 에셋 하나를 보여 준다: 거르기를 풀고 그 타일로 간다
  const reveal = (id: string) => {
    folder = ''; search.value = ''; kind.value = 'material'; selected = id;
    load();
    grid.querySelector(`.pr-asset-tile[data-id="${CSS.escape(id)}"]`)?.scrollIntoView({block: 'nearest'});
  };
  return {element: root, reveal, dispose: () => {offs.forEach((off) => off()); eye?.disconnect(); if (late) clearTimeout(late); thumbs.dispose();}};
}
