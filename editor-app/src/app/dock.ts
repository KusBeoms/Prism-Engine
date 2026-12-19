// 도킹: 창(패널)을 탭으로 묶고 끌어 옮긴다. 배치는 바뀔 때마다 Platform에 저장하고 다시 켜면 그대로 연다.
// 도킹 라이브러리는 dockview-core(MIT, https://github.com/mathuo/dockview)를 쓴다.
import {createDockview, type DockviewApi, type IContentRenderer} from 'dockview-core';
import type {Platform} from './platform.js';

/** 창 하나: 이름(component)으로 만들고, 탭 제목은 title */
export interface PanelDef {
  component: string;
  title: string;
  create(): {element: HTMLElement; dispose?(): void};
}

/** 배치 형식 판. 기본 배치나 창 이름이 바뀌면 올려서 예전 배치를 버린다. */
export const LAYOUT_VERSION = 1;

export interface SavedLayout {
  version: number;
  dock: unknown;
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

export function applyDefaultLayout(api: DockviewApi, width: number, height: number): void {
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
  api.getPanel('scene')?.api.setActive();
}

export interface Dock {
  api: DockviewApi;
  resetLayout(): void;
  /** 저장 대기 중인 배치를 바로 쓴다 */
  flush(): Promise<void>;
}

export async function createDock(root: HTMLElement, panels: PanelDef[], platform: Platform): Promise<Dock> {
  const byName = new Map(panels.map((p) => [p.component, p]));
  const api = createDockview(root, {
    theme: {name: 'prism', className: 'dockview-theme-prism'},
    disableFloatingGroups: false,
    createComponent: (opts): IContentRenderer => {
      const def = byName.get(opts.name);
      const made = def ? def.create() : {element: Object.assign(document.createElement('div'), {className: 'pr-empty', textContent: `알 수 없는 창: ${opts.name}`})};
      return {element: made.element, init() {}, dispose: made.dispose};
    },
  });
  const size = () => ({w: root.clientWidth || 1280, h: root.clientHeight || 720});
  api.layout(size().w, size().h, true);

  const saved = (await platform.loadLayout()) as SavedLayout | null;
  let restored = false;
  if (saved && saved.version === LAYOUT_VERSION && saved.dock) {
    try {
      api.fromJSON(saved.dock as Parameters<DockviewApi['fromJSON']>[0]);
      // 모르는 창 이름이 있거나 꼭 있어야 할 3D 뷰가 없으면 기본 배치로
      restored = !!api.getPanel('scene') && api.panels.every((p) => byName.has(p.api.component));
    } catch (e) {
      console.warn('저장된 배치를 읽지 못해 기본 배치로 엶', e);
    }
  }
  if (!restored) applyDefaultLayout(api, size().w, size().h);

  let timer: ReturnType<typeof setTimeout> | null = null;
  const write = () => platform.saveLayout({version: LAYOUT_VERSION, dock: api.toJSON()} satisfies SavedLayout);
  api.onDidLayoutChange(() => {
    if (timer) clearTimeout(timer);
    timer = setTimeout(() => {timer = null; void write();}, 300);
  });
  new ResizeObserver(() => api.layout(root.clientWidth, root.clientHeight)).observe(root);

  return {
    api,
    resetLayout() {applyDefaultLayout(api, size().w, size().h);},
    async flush() {
      if (timer) {clearTimeout(timer); timer = null;}
      await write();
    },
  };
}
