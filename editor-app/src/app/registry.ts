// 기능들이 선언한 창·작업 공간·메뉴를 모은다. 잘못된 기능은 그 기능만 빼고 까닭을 남긴다(나머지 에디터는 그대로 뜬다).
import {commandPanel} from '../api/command-panel.js';
import {EDITOR_API, type EditorFeature, type MenuEntry, type PanelPlace, type PanelSpec, type WorkspaceSpec} from '../api/feature.js';
import type {MenuItem} from './shell.js';

/** 작업 공간과 거기 탭으로 들어갈 창들(앞 것이 보인다) */
export interface WorkspaceDef extends WorkspaceSpec, Record<PanelPlace['side'], string[]> {}

export interface Registry {
  features: EditorFeature[];
  panels: PanelSpec[];
  workspaces: WorkspaceDef[];
  menus: MenuEntry[];
  /** 붙이지 못한 기능과 까닭 */
  problems: string[];
}

const byOrder = <T extends {order?: number}>(fallback: number) => (a: T, b: T) => (a.order ?? fallback) - (b.order ?? fallback);

export function collect(list: EditorFeature[]): Registry {
  const features: EditorFeature[] = [];
  const problems: string[] = [];
  const panels = new Map<string, PanelSpec>();
  const spaces = new Map<string, WorkspaceSpec>([['edit', {id: 'edit', title: '편집', order: 0}]]);
  for (const f of list) {
    const bad = f.api !== EDITOR_API ? `UI API ${f.api}판용이라 지금 판(${EDITOR_API})에 붙지 않음`
      : features.some((x) => x.id === f.id) ? '같은 이름의 기능이 이미 있음'
      : [...(f.panels ?? [])].map((p) => panels.has(p.id) ? `창 ${p.id}이(가) 이미 있음` : '').find(Boolean)
        ?? (f.workspaces ?? []).map((w) => spaces.has(w.id) ? `작업 공간 ${w.id}이(가) 이미 있음` : '').find(Boolean);
    if (bad) {
      problems.push(`기능 ${f.id}: ${bad}`);
      continue;
    }
    features.push(f);
    for (const p of f.panels ?? []) panels.set(p.id, p);
    for (const w of f.workspaces ?? []) spaces.set(w.id, w);
  }
  const all = [...panels.values()].sort(byOrder(1000));
  const at = (workspace: string, side: PanelPlace['side']) => all
    .flatMap((p) => (p.places ?? []).filter((x) => x.workspace === workspace && x.side === side).map((x) => ({id: p.id, order: x.order})))
    .sort(byOrder(1000)).map((x) => x.id);
  for (const p of all) for (const x of p.places ?? [])
    if (!spaces.has(x.workspace)) problems.push(`창 ${p.id}: 작업 공간 ${x.workspace}이(가) 없음`);
  return {
    features, problems, panels: all, menus: features.flatMap((f) => f.menus ?? []),
    workspaces: [...spaces.values()].sort(byOrder(1000)).map((w) => ({...w, right: at(w.id, 'right'), bottom: at(w.id, 'bottom'), center: at(w.id, 'center')})),
  };
}

const AUTO = 'auto:';

/** 화면 코드가 없는 플러그인의 명령: 이름 맨 앞부분마다 창 하나. id에 앞부분이 들어 있어 저장된 배치에서도 그대로 만든다 */
export function autoPanel(id: string, title = id.slice(AUTO.length)): PanelSpec | undefined {
  if (!id.startsWith(AUTO)) return undefined;
  return commandPanel({id, title, order: 2000, prefixes: [`${id.slice(AUTO.length)}.`], status: []});
}

/** 스키마에 x-panel이 있는데 어느 기능도 다루지 않는 명령들의 창 */
export function autoPanels(commands: {name: string; schema: object}[], panels: PanelSpec[]): PanelSpec[] {
  const groups = new Map<string, string>();
  for (const c of commands) {
    const head = c.name.split('.')[0];
    const title = (c.schema as {'x-panel'?: string | boolean})['x-panel'];
    if (!title || panels.some((p) => p.prefixes?.some((x) => x.startsWith(`${head}.`)))) continue;
    if (!groups.has(head)) groups.set(head, typeof title === 'string' ? title : head);
  }
  return [...groups].map(([head, title]) => autoPanel(AUTO + head, title)!);
}

/** 차례대로 늘어놓고, 백의 자리가 바뀌는 곳에 줄을 긋는다 */
export function menuItems(entries: MenuEntry[], toItem: (e: MenuEntry) => MenuItem): MenuItem[] {
  const out: MenuItem[] = [];
  let group = -1;
  for (const e of [...entries].sort(byOrder(900))) {
    const g = Math.floor((e.order ?? 900) / 100);
    if (group >= 0 && g !== group) out.push({sep: true, label: ''});
    group = g;
    out.push(toItem(e));
  }
  return out;
}
