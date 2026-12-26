// 아웃라이너 자료: 엔진의 scene.tree 결과를 펼친 줄 목록으로 바꾼다. 화면에는 보이는 줄만 그린다(가상 목록).
export interface TreeNode {
  id: number;
  name: string;
  components: string[];
  children: TreeNode[];
  more?: number;
  hidden?: boolean;
  locked?: boolean;
  unpickable?: boolean;
}

export interface Row {
  id: number;
  name: string;
  depth: number;
  parent: number;
  hasChildren: boolean;
  expanded: boolean;
  hidden: boolean;
  locked: boolean;
  kind: string;
}

/** 도시 줄의 번호. 도시는 노드가 아니라 통째로 고르고 지우는 한 덩어리다 (엔진 노드 번호는 1부터) */
export const CITY_ROW = -1;

/** 노드 줄 앞에 도시 줄을 둔다. 찾는 중이면 이름이 맞을 때만 */
export function withCity(rows: Row[], city: boolean, query = ''): Row[] {
  if (!city || (query && !'도시'.includes(query))) return rows;
  return [{id: CITY_ROW, name: '도시', depth: 0, parent: 0, hasChildren: false, expanded: false, hidden: false, locked: false, kind: 'city'}, ...rows];
}

/** 노드 종류 표시: 컴포넌트로 고른다(아이콘 대신 한 글자) */
export function kindOf(components: string[]): string {
  if (components.includes('light')) return 'light';
  if (components.includes('camera')) return 'camera';
  if (components.includes('sound')) return 'sound';
  if (components.includes('decal')) return 'decal';
  if (components.includes('mesh')) return 'mesh';
  return components.length ? 'node' : 'folder';
}

/** 자식 → 부모 표 */
export function parentMap(nodes: TreeNode[]): Map<number, number> {
  const out = new Map<number, number>();
  const stack: [TreeNode, number][] = nodes.map((n) => [n, 0]);
  while (stack.length) {
    const [n, p] = stack.pop()!;
    out.set(n.id, p);
    for (const c of n.children) stack.push([c, n.id]);
  }
  return out;
}

/** 찾은 노드와 그 조상들(찾기 결과를 나무 모양 그대로 보이려고) */
export function withAncestors(ids: Iterable<number>, parents: Map<number, number>): Set<number> {
  const out = new Set<number>();
  for (let id of ids) {
    while (id && !out.has(id)) {
      out.add(id);
      id = parents.get(id) ?? 0;
    }
  }
  return out;
}

/**
 * 펼친 줄 목록. expanded에 있는 노드만 자식을 보인다. filter가 있으면 그 안의 노드만 보이고,
 * 찾는 중에는 조상을 모두 펼친다.
 */
export function flatten(nodes: TreeNode[], expanded: Set<number>, filter: Set<number> | null = null): Row[] {
  const rows: Row[] = [];
  const walk = (list: TreeNode[], depth: number, parent: number) => {
    for (const n of list) {
      if (filter && !filter.has(n.id)) continue;
      const hasChildren = n.children.length > 0 || (n.more ?? 0) > 0;
      const open = hasChildren && (filter ? true : expanded.has(n.id));
      rows.push({id: n.id, name: n.name, depth, parent, hasChildren, expanded: open,
        hidden: !!n.hidden, locked: !!n.locked, kind: kindOf(n.components)});
      if (open) walk(n.children, depth + 1, n.id);
    }
  };
  walk(nodes, 0, 0);
  return rows;
}

/** Shift+클릭: 앵커 줄부터 누른 줄까지의 id */
export function rangeIds(rows: Row[], anchor: number, id: number): number[] {
  const a = rows.findIndex((r) => r.id === anchor), b = rows.findIndex((r) => r.id === id);
  if (a < 0 || b < 0) return [id];
  const [lo, hi] = a < b ? [a, b] : [b, a];
  return rows.slice(lo, hi + 1).map((r) => r.id).filter((x) => x !== CITY_ROW);
}

/** 보이는 줄 범위(앞뒤로 overscan줄 더) */
export function visibleRange(scrollTop: number, height: number, rowH: number, count: number, overscan = 8): [number, number] {
  const first = Math.max(0, Math.floor(scrollTop / rowH) - overscan);
  const last = Math.min(count, Math.ceil((scrollTop + height) / rowH) + overscan);
  return [first, last];
}
