// 에셋 브라우저(Unity Project 창 자리): 왼쪽 폴더, 오른쪽 타일(메시·프리팹·재질). 찾기·종류 거르기·타일 크기.
// 두 번 누르면 씬에 놓고(asset.place), 타일을 폴더에 끌어 놓으면 옮기고(asset.move), 재질 타일을 아웃라이너 줄에
// 놓으면 그 노드에 입힌다(material.assign). F2 이름 바꾸기(asset.rename), 쓰는 곳 고르기(asset.usages).
import type {PanelDef} from '../dock.js';
import {askText, h, panelFrame, subscribe, type PanelContext} from './common.js';

export interface AssetItem {id: string; kind: 'mesh' | 'prefab' | 'material'; name: string; folder: string; path: string;
  triangles?: number; nodes?: number; color?: number[]}
interface AssetList {root: string; items: AssetItem[]; folders: string[]}

const KIND_TEXT: Record<string, string> = {mesh: '메시', prefab: '프리팹', material: '재질'};
export const ASSET_MIME = 'application/x-prism-asset';

/** 폴더 목록 → 들여쓰기 나무 줄([경로, 깊이, 이름]) */
export function folderRows(folders: string[]): [string, number, string][] {
  return [...new Set(folders)].sort((a, b) => a.localeCompare(b)).map((f) => {
    const parts = f ? f.split('/') : [];
    return [f, parts.length, parts.at(-1) ?? '전체'];
  });
}

export function assetsPanel(ctx: PanelContext): PanelDef {
  return {
    component: 'project', title: '에셋',
    create() {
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
      const call = (name: string, args: unknown) => {
        const r = ctx.engine()?.tryCall(name, args);
        if (r && !r.ok) console.warn(`${name}: ${r.error}`);
        return r;
      };

      const load = () => {
        const r = call('asset.list', {kind: kind.value, query: search.value, ...(folder ? {folder} : {})});
        const all = call('asset.list', {});
        if (!r?.ok || !all?.ok) {grid.replaceChildren(h('div', {class: 'pr-empty'}, '에셋을 읽지 못함')); return;}
        items = (r.result as AssetList).items;
        const folders = (all.result as AssetList).folders;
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
        grid.replaceChildren(...items.map((it) => {
          const swatch = h('div', {class: `pr-asset-thumb ${it.kind}`}, it.kind === 'material' ? '' : it.kind === 'prefab' ? '◇' : '■');
          if (it.kind === 'material' && it.color) swatch.style.background = `rgb(${it.color.slice(0, 3).map((c) => Math.round(Math.min(1, c) * 255)).join(',')})`;
          const tile = h('div', {class: 'pr-asset-tile', draggable: true, title: `${KIND_TEXT[it.kind]} · ${it.path}`},
            swatch, h('div', {class: 'pr-asset-name'}, it.name));
          tile.dataset.id = it.id;
          tile.setAttribute('aria-selected', String(it.id === selected));
          tile.addEventListener('click', () => {selected = it.id; grid.querySelectorAll('.pr-asset-tile').forEach((t) =>
            t.setAttribute('aria-selected', String((t as HTMLElement).dataset.id === selected)));});
          tile.addEventListener('dblclick', () => {if (it.kind !== 'material') call('asset.place', {id: it.id});});
          tile.addEventListener('dragstart', (e) => {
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
      // 에셋은 프리팹·재질 만들기, 가져오기 같은 명령 뒤에 바뀐다(되돌리기 기록이 움직인다)
      const off = subscribe(ctx, ['history', 'engine'], load);
      load();
      return {element: root, dispose: off};
    },
  };
}
