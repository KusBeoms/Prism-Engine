// 게임 스크립트가 쓰는 전역. 실제 구현은 engine/plugins/script/prelude.js (QuickJS 안에서 돈다).
// 브라우저나 Node의 API(document, fetch, require, setTimeout …)는 없다. 길이는 m, 각도는 도, 시간은 초.
import type {PrismArgs, PrismCommandName, PrismResult} from './prism-api.js';

declare global {
  /** [x, y, z]나 {x, y, z} */
  type VecLike = readonly number[] | {readonly x: number; readonly y: number; readonly z: number};

  class Vec3 {
    constructor(x?: number, y?: number, z?: number);
    static from(v: VecLike): Vec3;
    x: number; y: number; z: number;
    set(x: number, y: number, z: number): this;
    copy(v: VecLike): this;
    /** 떼어 낸 복사본. node.position은 늘 지금 값을 보므로 기억해 두려면 clone한다 */
    clone(): Vec3;
    add(v: Vec3): Vec3; sub(v: Vec3): Vec3; scale(s: number): Vec3;
    dot(v: Vec3): number; cross(v: Vec3): Vec3;
    length(): number; distance(v: Vec3): number; normalize(): Vec3; lerp(v: Vec3, t: number): Vec3;
    toArray(): [number, number, number];
  }

  /** 씬의 노드. 벡터 칸은 node.position.x += 1 처럼 바로 고치거나 [x, y, z]를 넣는다 */
  interface GameNode {
    readonly id: number;
    readonly name: string;
    /** 없앤 노드면 false */
    readonly exists: boolean;
    readonly parent: GameNode | null;
    readonly children: GameNode[];
    /** 부모 기준 자리 (m) */
    get position(): Vec3; set position(v: VecLike);
    /** 부모 기준 돌림 (도, XYZ) */
    get rotation(): Vec3; set rotation(v: VecLike);
    get scale(): Vec3; set scale(v: VecLike);
    get worldPosition(): Vec3; set worldPosition(v: VecLike);
    /** 움직이는 몸체의 빠르기 (m/s) */
    get velocity(): Vec3; set velocity(v: VecLike);
    /** 도는 빠르기 (도/s) */
    get angularVelocity(): Vec3; set angularVelocity(v: VecLike);
    visible: boolean;
    /** 노드의 -z 방향 */
    readonly forward: Vec3;
    /** 아래에서 이름으로 찾기 */
    child(name: string): GameNode | null;
    /** 움직이는 몸체에 충격 (N·s) */
    impulse(v: VecLike): boolean;
    impulse(x: number, y: number, z: number): boolean;
    /** 한 점(월드)에 주는 충격: 가운데를 벗어나면 돈다 */
    impulse(v: VecLike, at: VecLike): boolean;
    /** 힘 (N). 물리 한 단계 동안만이니 fixedUpdate마다 부른다. at은 월드 점 */
    addForce(v: VecLike, at?: VecLike): boolean;
    /** 돌림힘 (N·m). fixedUpdate마다 부른다 */
    addTorque(v: VecLike): boolean;
    /** 바로 돌리는 충격 (N·m·s) */
    addSpin(v: VecLike): boolean;
    /** 아래와 스크립트까지 복사한다. 숨겨 둔 본보기를 복사하면 보인다 */
    clone(worldPosition?: VecLike): GameNode;
    destroy(): void;
    /** 이 노드를 걷는 캡슐 캐릭터로 만든다 */
    character(options?: {radius?: number; height?: number; step?: number; gravity?: number}): Character;
    /** 이 노드나 그 아래의 애니메이터 (뼈대·동작이 든 모델). 없으면 null */
    readonly animator: Animator | null;
    /** 노드에 붙은 스크립트 (클래스나 파일 이름으로 고를 수 있다) */
    script<T extends Script = any>(which?: (new () => T) | string): T | null;
    /** 컴포넌트 값 읽기·쓰기 (light, particle_emitter …). 느리니 프레임마다 부르지 않는다 */
    get(component: string): any;
    set(component: string, values: Record<string, unknown>): void;
  }

  interface AnimationOptions {
    /** 앞 동작에서 넘어오는 시간 (초, 기본 0.2) */
    fade?: number;
    /** 기본 true. false면 한 번 하고 끝나며 onAnimation('end')가 온다 */
    loop?: boolean;
    /** 한 번 하는 동작이 끝난 뒤 되풀이할 클립 */
    then?: string;
    speed?: number;
    /** 시작할 자리 (초) */
    start?: number;
    /** 0은 온몸, 1~3은 그 위에 덮는다. 한 번 하는 위층 동작은 끝나면 스며 사라진다 */
    layer?: number;
    /** 이 관절과 그 아래만 움직인다 (layer 1~3). 예: 'Spine' */
    mask?: string;
    /** 이미 도는 같은 동작도 처음부터 (한 번 하는 동작은 기본 true) */
    restart?: boolean;
    /** 섞을 줄의 처음 값 */
    value?: number;
  }
  interface Animator {
    readonly clips: string[];
    has(clip: string): boolean;
    /** 클립 이름, 또는 값으로 섞을 줄 [[0, 'idle'], [3, 'walk'], [6, 'run']]. 프레임마다 불러도 도는 동작은 이어진다 */
    play(clip: string | [number, string][], options?: AnimationOptions): void;
    stop(options?: {layer?: number; fade?: number}): void;
    /** 섞을 줄에서의 자리 (빠르기처럼) */
    value(v: number, layer?: number): void;
    speed(v: number, layer?: number): void;
    /** 층의 세기 0~1 */
    weight(v: number, layer?: number): void;
    state(layer?: number): {clip: string; time: number; length: number; weight: number; playing: boolean} | null;
  }

  /** 계단을 오르고 벽에 막히는 캡슐 */
  interface Character {
    readonly feet: Vec3;
    readonly velocity: Vec3;
    readonly grounded: boolean;
    /** 옆으로 가는 빠르기 (m/s). 다시 부를 때까지 이어진다 */
    move(vx: number, vz: number): void;
    jump(speed?: number): void;
    teleport(feet: VecLike): void;
    teleport(x: number, y: number, z: number): void;
    /** 입력 표의 forward·back·left·right·run·jump로 카메라 기준으로 걷는다. 가는 방향(도), 멈췄으면 null */
    walk(options?: {speed?: number; run?: number; jump?: number; yaw?: number}): number | null;
  }

  interface Contact {
    point: Vec3;
    /** 상대에서 나를 보는 방향 */
    normal: Vec3;
    /** 다가오던 빠르기 (m/s) */
    speed: number;
    /** 부딪히지 않는 트리거에 닿았는가 */
    trigger: boolean;
  }

  /** 노드에 붙는 스크립트. export default class extends Script 로 만든다 */
  class Script {
    readonly node: GameNode;
    /** export const values에 노드마다 바꾼 값을 얹은 것 */
    readonly values: any;
    start?(): void | Promise<void>;
    /** 화면을 그릴 때마다 */
    update?(dt: number): void;
    /** 물리와 같이 1초에 60번 */
    fixedUpdate?(dt: number): void;
    /** 닿기 시작했다. 땅이나 건물이면 other가 null */
    onContact?(other: GameNode | null, contact: Contact): void;
    onContactEnd?(other: GameNode | null, contact: Contact): void;
    /** 클립 사건(발소리, 타격). 한 번 하는 동작이 끝나면 name이 'end' */
    onAnimation?(name: string, info: {clip: string; layer: number}): void;
    /** 노드가 없어지거나 게임이 끝날 때 */
    stop?(): void;
  }

  const scene: {
    find(name: string): GameNode | null;
    findAll(name: string): GameNode[];
    node(id: number): GameNode | null;
    readonly roots: GameNode[];
    create(options?: {name?: string; shape?: 'empty' | 'box' | 'sphere' | 'plane' | 'cylinder' | 'cone'; position?: VecLike; components?: Record<string, unknown>}): GameNode;
  };

  /** 이름은 입력 표의 동작 (forward, back, left, right, jump, run, use, fire, look-* 와 새로 넣은 것) */
  const input: {
    /** 0~1 */
    value(action: string): number;
    down(action: string): boolean;
    pressed(action: string): boolean;
    released(action: string): boolean;
    mouse: {readonly x: number; readonly y: number; readonly wheel: number; readonly locked: boolean; lock(): void; unlock(): void};
  };

  interface LookOptions {sensitivity?: number; padSpeed?: number; minPitch?: number; maxPitch?: number; height?: number}
  const camera: {
    get position(): Vec3; set position(v: VecLike);
    /** 0은 -z를 본다. 왼쪽으로 돌면 + (도) */
    yaw: number;
    /** 올려다보면 + (도) */
    pitch: number;
    fov: number;
    readonly forward: Vec3;
    lookAt(point: VecLike): void;
    /** update에서 프레임마다 부른다 */
    firstPerson(target: GameNode | Character, options?: LookOptions): void;
    thirdPerson(target: GameNode | Character, options?: LookOptions & {distance?: number}): void;
  };

  interface PhysicsHit {node: GameNode | null; point: Vec3; normal: Vec3; distance: number}
  interface QueryOptions {
    /** 볼 충돌 층의 이름 (없으면 모두) */
    layers?: string | string[];
    ignore?: GameNode | null;
    /** 트리거도 찾는다 */
    triggers?: boolean;
  }
  const physics: {
    /** 처음 맞는 몸체. 땅이나 건물이면 node가 null. 아무것도 없으면 null */
    raycast(from: VecLike, direction: VecLike, distance?: number, ignore?: GameNode | QueryOptions | null): PhysicsHit | null;
    /** 지나가며 맞는 것 모두, 가까운 차례 (64개까지) */
    raycastAll(from: VecLike, direction: VecLike, distance?: number, options?: QueryOptions): PhysicsHit[];
    /** 겹친 몸체의 노드. 땅과 건물은 빠진다 */
    overlapSphere(center: VecLike, radius: number, options?: QueryOptions): GameNode[];
    overlapBox(center: VecLike, size: VecLike | number, options?: QueryOptions & {rotation?: VecLike}): GameNode[];
    overlapCapsule(a: VecLike, b: VecLike, radius: number, options?: QueryOptions): GameNode[];
    /** motion만큼 옮기며 처음 닿는 것. distance는 간 거리 */
    sweepSphere(center: VecLike, radius: number, motion: VecLike, options?: QueryOptions): PhysicsHit | null;
    sweepBox(center: VecLike, size: VecLike | number, motion: VecLike, options?: QueryOptions & {rotation?: VecLike}): PhysicsHit | null;
    sweepCapsule(a: VecLike, b: VecLike, radius: number, motion: VecLike, options?: QueryOptions): PhysicsHit | null;
  };

  /** sound 컴포넌트가 있는 노드의 소리 */
  const audio: {play(node: GameNode): void; stop(node?: GameNode): void};

  /** 2D 화면(HTML). 화면은 prism.on('state')로 값을 받고 prism.call('script.event', {name, data})로 알린다 */
  const ui: {
    set(key: string, value: unknown): void;
    get(key: string): any;
    show(screen: string, visible?: boolean): void;
    on(name: string, fn: (data: any) => void): void;
  };

  const game: {
    /** 시작한 뒤의 시간 */
    readonly time: number;
    readonly dt: number;
    /** 다음 프레임에 처음부터. 이름을 주면 그 씬으로 */
    restart(scene?: string): void;
    /** 엔진 명령. 파일·프로젝트를 건드리는 명령은 막혀 있다 */
    call<K extends PrismCommandName>(name: K, args?: PrismArgs<K>): PrismResult<K>;
  };

  /** await wait(1) */
  function wait(seconds: number): Promise<void>;
  /** 돌려준 함수를 부르면 그만둔다 */
  function after(seconds: number, fn: () => void): () => void;
  function every(seconds: number, fn: () => void): () => void;
}
export {};
