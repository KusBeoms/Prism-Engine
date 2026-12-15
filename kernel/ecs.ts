// ECS: 엔티티는 정수, 컴포넌트는 저장소(sparse set) 하나씩.
// - 객체 컴포넌트: 엔티티마다 값 하나(three 객체 참조, 작은 설정 등).
// - SoA 컴포넌트: 필드마다 TypedArray. 수만 개를 도는 시스템(군중, 교통)은 이걸 쓴다.
// 저장소는 dense 배열을 빈틈없이 유지해서, 시스템은 캐시 친화적으로 0..count-1을 돈다.
// 커널은 데이터를 복사하지 않는다. 플러그인끼리 같은 저장소를 함께 읽고 쓴다.

export type Entity = number;
const INDEX_BITS = 22;
const INDEX_MASK = (1 << INDEX_BITS) - 1;
const GEN_LIMIT = 1 << (32 - INDEX_BITS);
export const entityIndex = (e: Entity) => e & INDEX_MASK;
export const entityGeneration = (e: Entity) => e >>> INDEX_BITS;
const makeEntity = (index: number, gen: number): Entity => ((gen << INDEX_BITS) | index) >>> 0;

export type FieldType = 'f32' | 'f64' | 'i32' | 'u32' | 'u8';
type ArrayOf<F extends FieldType> = F extends 'f32' ? Float32Array : F extends 'f64' ? Float64Array
  : F extends 'i32' ? Int32Array : F extends 'u32' ? Uint32Array : Uint8Array;
const ctor = {f32: Float32Array, f64: Float64Array, i32: Int32Array, u32: Uint32Array, u8: Uint8Array} as const;

export interface ComponentDef {readonly id: number; readonly name: string; readonly kind: 'object' | 'soa'}
export interface ObjectComponent<T> extends ComponentDef {readonly kind: 'object'; readonly __t?: T}
export interface SoAComponent<L extends Record<string, FieldType>> extends ComponentDef {
  readonly kind: 'soa'; readonly layout: L;
}

let nextComponentId = 0;
const componentNames = new Map<string, ComponentDef>();
function register<C extends ComponentDef>(def: C): C {
  const prev = componentNames.get(def.name);
  if (prev) {
    if (prev.kind !== def.kind) throw new Error(`컴포넌트 ${def.name}의 종류가 정의마다 다르다`);
    return prev as C;
  }
  componentNames.set(def.name, def);
  return def;
}
export function defineComponent<T>(name: string): ObjectComponent<T> {
  return register(Object.freeze({id: nextComponentId++, name, kind: 'object' as const}));
}
export function defineSoA<L extends Record<string, FieldType>>(name: string, layout: L): SoAComponent<L> {
  return register(Object.freeze({id: nextComponentId++, name, kind: 'soa' as const, layout}));
}

/** sparse set 공통 부분: entity index → dense 위치 */
class SparseSet {
  sparse = new Int32Array(64).fill(-1);
  dense = new Uint32Array(64);
  count = 0;

  indexOf(e: Entity): number {
    const i = entityIndex(e);
    if (i >= this.sparse.length) return -1;
    const d = this.sparse[i];
    return d >= 0 && d < this.count && this.dense[d] === e ? d : -1;
  }

  protected insert(e: Entity): number {
    const i = entityIndex(e);
    if (i >= this.sparse.length) {
      const next = new Int32Array(Math.max(i + 1, this.sparse.length * 2)).fill(-1);
      next.set(this.sparse);
      this.sparse = next;
    }
    if (this.count === this.dense.length) {
      const next = new Uint32Array(this.dense.length * 2);
      next.set(this.dense);
      this.dense = next;
      this.grow(next.length);
    }
    const d = this.count++;
    this.dense[d] = e;
    this.sparse[i] = d;
    return d;
  }

  /** 마지막 항목을 빈자리로 옮긴다. 옮겨진 dense 위치를 돌려준다(없으면 -1). */
  protected removeAt(d: number): number {
    const last = --this.count;
    this.sparse[entityIndex(this.dense[d])] = -1;
    if (d !== last) {
      const moved = this.dense[last];
      this.dense[d] = moved;
      this.sparse[entityIndex(moved)] = d;
      this.move(last, d);
      return d;
    }
    return -1;
  }

  protected grow(_capacity: number): void {}
  protected move(_from: number, _to: number): void {}
}

export class ObjectStore<T> extends SparseSet {
  values: T[] = [];
  constructor(readonly def: ObjectComponent<T>) {super();}

  set(e: Entity, value: T): void {
    const d = this.indexOf(e);
    if (d >= 0) this.values[d] = value;
    else this.values[this.insert(e)] = value;
  }
  get(e: Entity): T | undefined {
    const d = this.indexOf(e);
    return d >= 0 ? this.values[d] : undefined;
  }
  has(e: Entity): boolean {return this.indexOf(e) >= 0;}
  remove(e: Entity): boolean {
    const d = this.indexOf(e);
    if (d < 0) return false;
    this.removeAt(d);
    this.values.length = this.count;
    return true;
  }
  protected override move(from: number, to: number): void {this.values[to] = this.values[from];}
}

export class SoAStore<L extends Record<string, FieldType>> extends SparseSet {
  fields: {[K in keyof L]: ArrayOf<L[K]>};
  constructor(readonly def: SoAComponent<L>) {
    super();
    const f: Record<string, ArrayLike<number>> = {};
    for (const [k, t] of Object.entries(def.layout)) f[k] = new ctor[t as FieldType](64);
    this.fields = f as {[K in keyof L]: ArrayOf<L[K]>};
  }

  /** 엔티티를 넣고 dense 위치를 돌려준다. 값은 fields[이름][위치]로 바로 쓴다. */
  add(e: Entity): number {
    const d = this.indexOf(e);
    return d >= 0 ? d : this.insert(e);
  }
  has(e: Entity): boolean {return this.indexOf(e) >= 0;}
  remove(e: Entity): boolean {
    const d = this.indexOf(e);
    if (d < 0) return false;
    this.removeAt(d);
    return true;
  }
  protected override grow(capacity: number): void {
    const f = this.fields as Record<string, Float32Array>;
    for (const k of Object.keys(f)) {
      const next = new (f[k].constructor as Float32ArrayConstructor)(capacity);
      next.set(f[k]);
      f[k] = next;
    }
  }
  protected override move(from: number, to: number): void {
    const f = this.fields as Record<string, Float32Array>;
    for (const k of Object.keys(f)) f[k][to] = f[k][from];
  }
}

type AnyStore = ObjectStore<unknown> | SoAStore<Record<string, FieldType>>;

export class World {
  private generations = new Uint16Array(1024);
  private live = new Uint8Array(1024);
  private free: number[] = [];
  private nextIndex = 0;
  private alive = 0;
  private stores: AnyStore[] = [];

  create(): Entity {
    let index: number;
    if (this.free.length) index = this.free.pop()!;
    else {
      index = this.nextIndex++;
      if (index > INDEX_MASK) throw new Error('엔티티 수 한도를 넘었다');
      if (index >= this.generations.length) {
        const next = new Uint16Array(this.generations.length * 2);
        next.set(this.generations);
        this.generations = next;
        const live = new Uint8Array(next.length);
        live.set(this.live);
        this.live = live;
      }
    }
    this.live[index] = 1;
    this.alive++;
    return makeEntity(index, this.generations[index]);
  }

  isAlive(e: Entity): boolean {
    const i = entityIndex(e);
    return i < this.nextIndex && this.live[i] === 1 && this.generations[i] === entityGeneration(e);
  }

  destroy(e: Entity): void {
    const i = entityIndex(e);
    if (!this.isAlive(e)) return;
    for (const s of this.stores) if (s) s.remove(e);
    this.generations[i] = (this.generations[i] + 1) % GEN_LIMIT;
    this.live[i] = 0;
    this.free.push(i);
    this.alive--;
  }

  get entityCount(): number {return this.alive;}

  store<T>(def: ObjectComponent<T>): ObjectStore<T>;
  store<L extends Record<string, FieldType>>(def: SoAComponent<L>): SoAStore<L>;
  store(def: ComponentDef): AnyStore {
    let s = this.stores[def.id];
    if (!s) {
      s = def.kind === 'object'
        ? new ObjectStore(def as ObjectComponent<unknown>)
        : new SoAStore(def as SoAComponent<Record<string, FieldType>>);
      this.stores[def.id] = s;
    }
    return s;
  }

  /** 모든 컴포넌트를 가진 엔티티마다 fn을 부른다. 가장 작은 저장소를 돌며 나머지는 sparse로 확인한다. 할당 없음. */
  each(defs: readonly ComponentDef[], fn: (e: Entity) => void): void {
    if (defs.length === 0) return;
    let smallest: AnyStore | undefined;
    for (const d of defs) {
      const s = this.stores[d.id];
      if (!s || s.count === 0) return;
      if (!smallest || s.count < smallest.count) smallest = s;
    }
    const dense = smallest!.dense;
    // 뒤에서부터 돌아 fn 안에서 지워도 건너뛰지 않게 한다.
    outer: for (let i = smallest!.count - 1; i >= 0; i--) {
      const e = dense[i];
      for (const d of defs) {
        const s = this.stores[d.id];
        if (s !== smallest && s.indexOf(e) < 0) continue outer;
      }
      fn(e);
    }
  }

  componentStats(): {name: string; kind: string; count: number}[] {
    return this.stores.filter(Boolean).map(s => ({name: s.def.name, kind: s.def.kind, count: s.count}));
  }
}
