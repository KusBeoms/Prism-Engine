// 도킹: 창(패널)을 탭으로 묶고 끌어 옮긴다. 배치는 바뀔 때마다 Platform에 저장하고 다시 켜면 그대로 연다.
// 도킹 라이브러리는 dockview-core(MIT, https://github.com/mathuo/dockview)를 쓴다.
import {createDockview, type DockviewApi, type IContentRenderer} from 'dockview-core';
import {h} from '../api/dom.js';
import type {EditorApp, PanelSpec, PanelView} from '../api/feature.js';
import type {Platform} from './platform.js';
import {autoPanel, type WorkspaceDef} from './registry.js';

/** 배치 형식 판. 기본 배치나 창 이름이 바뀌면 올려서 예전 배치를 버린다. 2: 작업 공간마다 배치 */
export const LAYOUT_VERSION = 2;

export interface SavedLayout {
  version: number;
  /** 지금 작업 공간 */
  active: string;
  /** 작업 공간 이름 → dockview 배치 */
  workspaces: Record<string, unknown>;
}

/** 기본 배치: 사진 3(Unity 2022.3)에서 잰 비율. 왼쪽 23%, 오른쪽 28%(위에서 아래까지), 아래 26%(왼쪽+가운데 밑) */
export const DEFAULT_RATIO = {left: 0.23, right: 0.28, bottom: 0.26};

export function defaultSizes(width: number, height: number) {
  return {
    left: Math.max(220, Math.round(width * DEFAULT_RATIO.left)),
    right: Math.max(300, Math.round(width * DEFAULT_RATIO.right)),
    bottom: Math.max(160, Math.round(height * DEFAULT_RATIO.bottom)),
  };
}

/** 창을 오른쪽 묶음(인스펙터 옆)의 탭으로 연다. 그 묶음이 없으면 오른쪽 끝에 새 칸으로 */
export function dockRight(api: DockviewApi, {id, title}: Pick<PanelSpec, 'id' | 'title'>, inactive = false): void {
  const beside = api.getPanel('inspector');
  api.addPanel({id, component: id, title, inactive, ...(beside
    ? {position: {referencePanel: beside, direction: 'within' as const}}
    : {position: {direction: 'right' as const}, initialWidth: defaultSizes(api.width, api.height).right})});
}

export function applyDefaultLayout(api: DockviewApi, width: number, height: number, ws?: WorkspaceDef,
  titles: Map<string, string> = new Map(), right: Pick<PanelSpec, 'id' | 'title'>[] = []): void {
  api.clear();
  api.layout(width, height, true);
  const s = defaultSizes(width, height);
  api.addPanel({id: 'scene', component: 'scene', title: '3D 뷰'});
  api.addPanel({id: 'play', component: 'play', title: '플레이 뷰', position: {referencePanel: 'scene', direction: 'within'}, inactive: true});
  api.addPanel({id: 'inspector', component: 'inspector', title: '인스펙터',
    position: {referencePanel: 'scene', direction: 'right'}, initialWidth: s.right});
  api.addPanel({id: 'project', component: 'project', title: '에셋',
    position: {referencePanel: 'scene', direction: 'below'}, initialHeight: s.bottom});
  api.addPanel({id: 'console', component: 'console', title: '기록·알림', position: {referencePanel: 'project', direction: 'within'}, inactive: true});
  api.addPanel({id: 'history', component: 'history', title: '되돌리기 기록', position: {referencePanel: 'project', direction: 'within'}, inactive: true});
  api.addPanel({id: 'outliner', component: 'outliner', title: '아웃라이너',
    position: {referencePanel: 'scene', direction: 'left'}, initialWidth: s.left});
  // 크기는 다 붙인 뒤에 정한다(붙이는 동안은 나중 칸이 앞 칸을 나눠 가져 비율이 틀어진다)
  api.getPanel('inspector')?.group.api.setSize({width: s.right});
  api.getPanel('outliner')?.group.api.setSize({width: s.left});
  api.getPanel('project')?.group.api.setSize({height: s.bottom});
  const add = (ids: string[] | undefined, ref: string) => ids?.forEach((id, i) => {
    if (!titles.has(id)) return;
    api.addPanel({id, component: id, title: titles.get(id)!, position: {referencePanel: ref, direction: 'within'}, inactive: i > 0});
  });
  add(ws?.right, 'inspector');
  add(ws?.bottom, 'project');
  for (const p of right) dockRight(api, p, true);
  for (const id of ws?.hide ?? []) {
    const p = api.getPanel(id);
    if (p) api.removePanel(p);
  }
  const center = (ws?.center ?? []).filter((id) => titles.has(id));
  if (center.length) {
    const first = center[0];
    api.addPanel({id: first, component: first, title: titles.get(first)!, position: {referencePanel: 'scene', direction: 'left'}});
    add(center.slice(1), first);
    api.getPanel(first)?.group.api.setSize({width: Math.round((width - s.right) * (ws?.centerRatio ?? 0.74))});
    api.getPanel(first)?.api.setActive();
  }
  api.getPanel('scene')?.api.setActive();
}

export interface Dock {
  api: DockviewApi;
  resetLayout(): void;
  /** 지금 작업 공간 */
  workspace(): string;
  /** 작업 공간을 바꾼다: 지금 배치를 남기고, 그 공간의 남긴 배치(없으면 기본 배치)를 연다 */
  switchWorkspace(id: string): void;
  /** 작업 공간이 바뀔 때마다(탭을 누르든 코드로 부르든) 알린다 */
  onWorkspace(fn: (id: string) => void): void;
  /** 저장 대기 중인 배치를 바로 쓴다 */
  flush(): Promise<void>;
}

/** 창 하나를 만든다. 실패하면 그 창에만 까닭을 보이고 나머지 에디터는 그대로 돈다 */
export function createPanel(spec: PanelSpec | undefined, name: string, app: EditorApp): PanelView {
  if (!spec) return {element: h('div', {class: 'pr-empty'}, `알 수 없는 창: ${name}`)};
  try {
    return spec.create(app);
  } catch (e) {
    console.error(`창 ${spec.id}을(를) 만들지 못함`, e);
    return {element: h('div', {class: 'pr-empty'}, `이 창을 열지 못했습니다: ${(e as Error).message}`)};
  }
}

export async function createDock(root: HTMLElement, panels: PanelSpec[], workspaces: WorkspaceDef[], app: EditorApp, platform: Platform): Promise<Dock> {
  const byName = new Map(panels.map((p) => [p.id, p]));
  const find = (id: string) => byName.get(id) ?? autoPanel(id);
  const api = createDockview(root, {
    theme: {name: 'prism', className: 'dockview-theme-prism'},
    disableFloatingGroups: false,
    createComponent: (opts): IContentRenderer => {
      const made = createPanel(find(opts.name), opts.name, app);
      return {element: made.element, init() {}, dispose: () => made.dispose?.()};
    },
  });
  const size = () => ({w: root.clientWidth || 1280, h: root.clientHeight || 720});
  api.layout(size().w, size().h, true);

  const titles = new Map(panels.map((p) => [p.id, p.title]));
  const right = panels.filter((p) => p.dock === 'right');
  const saved = (await platform.loadLayout()) as SavedLayout | null;
  const store: Record<string, unknown> = saved?.version === LAYOUT_VERSION && saved.workspaces ? {...saved.workspaces} : {};
  let active = saved?.version === LAYOUT_VERSION && workspaces.some((w) => w.id === saved.active) ? saved.active : workspaces[0].id;
  const wsOf = (id: string) => workspaces.find((w) => w.id === id) ?? workspaces[0];
  const open = (id: string) => {
    let restored = false;
    const json = store[id];
    if (json) {
      try {
        api.fromJSON(json as Parameters<DockviewApi['fromJSON']>[0]);
        // 모르는 창 이름이 있거나 꼭 있어야 할 3D 뷰가 없으면 기본 배치로
        restored = !!api.getPanel('scene') && api.panels.every((p) => !!find(p.api.component));
      } catch (e) {
        console.warn('저장된 배치를 읽지 못해 기본 배치로 엶', e);
      }
    }
    if (!restored) applyDefaultLayout(api, size().w, size().h, wsOf(id), titles, right);
  };
  open(active);

  const watchers: ((id: string) => void)[] = [];
  let timer: ReturnType<typeof setTimeout> | null = null;
  const write = () => {
    store[active] = api.toJSON();
    return platform.saveLayout({version: LAYOUT_VERSION, active, workspaces: store} satisfies SavedLayout);
  };
  api.onDidLayoutChange(() => {
    if (timer) clearTimeout(timer);
    timer = setTimeout(() => {timer = null; void write();}, 300);
  });
  new ResizeObserver(() => api.layout(root.clientWidth, root.clientHeight)).observe(root);

  return {
    api,
    resetLayout() {applyDefaultLayout(api, size().w, size().h, wsOf(active), titles, right);},
    workspace: () => active,
    switchWorkspace(id) {
      if (id === active) return;
      if (timer) {clearTimeout(timer); timer = null;}
      store[active] = api.toJSON();
      active = id;
      open(id);
      void write();
      for (const fn of watchers) fn(id);
    },
    onWorkspace(fn) {watchers.push(fn);},
    async flush() {
      if (timer) {clearTimeout(timer); timer = null;}
      await write();
    },
  };
}
