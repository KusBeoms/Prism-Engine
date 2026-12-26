// 작은 토픽 버스. 엔진의 변경 토픽(프레임마다 한 번 묶어 온 것)을 창들이 구독한다.
export type Listener<T> = (value: T) => void;

export class Topics<M extends Record<string, unknown>> {
  private subs = new Map<keyof M, Set<Listener<never>>>();

  on<K extends keyof M>(topic: K, fn: Listener<M[K]>): () => void {
    let set = this.subs.get(topic);
    if (!set) this.subs.set(topic, (set = new Set()));
    set.add(fn as Listener<never>);
    return () => set!.delete(fn as Listener<never>);
  }

  emit<K extends keyof M>(topic: K, value: M[K]): void {
    for (const fn of [...(this.subs.get(topic) ?? [])]) {
      try {(fn as Listener<M[K]>)(value);} catch (e) {console.error(`토픽 ${String(topic)} 구독자 오류`, e);}
    }
  }
}

/** 엔진의 prism_changes()가 낸 한 묶음 */
export interface ChangeStamp {
  revision: number;
  active: string;
  scenes: number;
  selection: number[];
  /** 도시를 통째로 고름 */
  city?: boolean;
  history: {position: number; size: number};
  log: number;
  dirty: boolean;
  /** 기록에 안 남는 에셋 바꾸기(재질 만들기 등)의 번호 */
  assets?: number;
}

/** 창들이 구독하는 토픽들 */
export interface EditorTopics extends Record<string, unknown> {
  /** 노드·컴포넌트가 바뀜(씬 고침 번호가 오름) 또는 다른 씬을 염 */
  nodes: ChangeStamp;
  selection: ChangeStamp;
  history: ChangeStamp;
  log: ChangeStamp;
  /** 되돌리기 기록에 안 남는 에셋 바꾸기(재질 만들기, 새 폴더). 기록에 남는 것은 history로 온다 */
  assets: ChangeStamp;
  /** 저장 안 함 표시나 연 씬 이름이 바뀜 */
  document: ChangeStamp;
  /** 엔진이 준비됨, 또는 준비하지 못함(error) */
  engine: {ready: boolean; error?: string};
}

/** 앞 묶음과 비교해 바뀐 토픽 이름들. 첫 묶음(prev 없음)은 모두 바뀐 것으로 본다. */
export function changedTopics(prev: ChangeStamp | null, next: ChangeStamp): (keyof EditorTopics)[] {
  if (!prev) return ['nodes', 'selection', 'history', 'log', 'document', 'assets'];
  const out: (keyof EditorTopics)[] = [];
  if (prev.revision !== next.revision || prev.active !== next.active || prev.scenes !== next.scenes) out.push('nodes');
  if (prev.selection.length !== next.selection.length || prev.selection.some((v, i) => v !== next.selection[i]) || !!prev.city !== !!next.city)
    out.push('selection');
  if (prev.history.position !== next.history.position || prev.history.size !== next.history.size) out.push('history');
  if (prev.log !== next.log) out.push('log');
  if (prev.dirty !== next.dirty || prev.active !== next.active) out.push('document');
  if (prev.assets !== next.assets) out.push('assets');
  return out;
}
