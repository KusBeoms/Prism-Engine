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
    hasTag(tag: string): boolean;
    addTag(tag: string): void;
    removeTag(tag: string): void;
    /** 풀에서 꺼낸 노드면 풀에 돌려놓고, 아니면 없앤다 */
    release(): void;
    /** 길을 찾아 걷는 캐릭터로 만든다. 적지 않은 값은 agent 컴포넌트에서 온다 */
    agent(options?: AgentOptions & CharacterShape): Agent;
    /** 천(cloth 컴포넌트). 아니면 null */
    readonly cloth: Cloth | null;
    /** 밧줄(rope 컴포넌트). 아니면 null */
    readonly rope: Rope | null;
    /** 탈것(vehicle 컴포넌트가 있는 움직이는 몸체). 아니면 null */
    readonly vehicle: Vehicle | null;
    /** 이 노드의 관절. 없으면 null */
    readonly joint: Joint | null;
    /** 쓰러뜨린다: 이 노드나 그 아래 애니메이터의 뼈가 몸체가 된다. 이미 쓰러져 있으면 그대로 */
    ragdoll(options?: {/** 온몸에 더할 처음 빠르기 (m/s). 캐릭터는 걷던 빠르기를 이어 받는다 */ velocity?: VecLike}): Ragdoll;
    readonly isRagdoll: boolean;
    /** 여기서 target이 보이는가 (충돌체가 가린다) */
    sees(target: GameNode | Character | VecLike, options?: {/** 거리 (m, 기본 30) */ range?: number; /** 앞쪽 각도 (도, 기본 360) */ angle?: number; /** 눈 높이 (노드 원점에서 m, 기본 0.5) */ height?: number; /** 가리는 것으로 볼 충돌 층 */ layers?: string | string[]}): boolean;
    /** 이 노드를 걷는 캡슐 캐릭터로 만든다 */
    character(options?: {radius?: number; height?: number; step?: number; gravity?: number}): Character;
    /** 이 노드나 그 아래의 애니메이터 (뼈대·동작이 든 모델). 없으면 null */
    readonly animator: Animator | null;
    /** 이 노드나 그 아래 메시에 든 표정(모프) 이름 */
    readonly morphs: string[];
    /** 표정의 무게를 읽거나(값 없이) 정한다. 0이면 그대로, 1이면 다 바뀐 모양 */
    morph(name: string, value?: number): number;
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

    /** 상태 기계(animgraph)의 값을 넣는다. 켜기는 참·거짓, 방아쇠는 trigger */
    set(name: string, value?: number | boolean): void;
    get(name: string): number;
    /** 방아쇠를 당긴다. 0.25초 안에 쓰이지 않으면 저절로 꺼진다 */
    trigger(name: string): void;
    /** 상태 기계의 지금 상태 이름. 상태 기계가 없으면 빈 글 */
    current(layer?: number): string;
    /** 조건을 보지 않고 그 상태로 간다 */
    go(state: string, options?: {layer?: number; fade?: number}): void;

    /** 손끝 관절을 목표에 댄다 (부모와 그 부모, 두 뼈를 굽힌다). 노드를 주면 따라간다. null이면 놓는다 */
    reach(joint: string, target: GameNode | Character | VecLike | null, options?: {/** 0~1 */ weight?: number; /** 스며드는 시간 (초, 기본 0.2) */ fade?: number}): void;
    /** 고개를 목표로 돌린다. 관절은 animik 컴포넌트의 head나 options.joint. null이면 놓는다 */
    look(target: GameNode | Character | VecLike | null, options?: {joint?: string; weight?: number; fade?: number; /** 가장 크게 돌리는 각 (도, 기본 70) */ limit?: number; /** 몸의 앞쪽 (기본 [0, 0, -1]) */ forward?: [number, number, number]}): void;
    /** 두 발을 땅의 높이와 기울기에 맞춘다. 발목 관절들, 또는 animik에 정해 둔 발을 켜고 끄기 */
    feet(joints: string[] | boolean, options?: {/** 골반 관절: 한 발이 낮으면 함께 내려간다 */ hips?: string; /** 발이 오르내리는 가장 큰 높이 (m, 기본 0.4) */ lift?: number; /** 발바닥을 기울기에 맞추기 (기본 true) */ align?: boolean; weight?: number; fade?: number}): void;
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
    walk(options?: {speed?: number; run?: number; jump?: number; yaw?: number; /** 이 플레이어의 입력만 */ player?: 1 | 2 | 3 | 4}): number | null;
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
    /** 풀에서 꺼내졌다 (start는 만들 때 한 번뿐이다) */
    onTake?(): void;
    /** 풀로 돌아간다. 걸어 둔 after·every·tween은 저절로 멈춘다 */
    onGive?(): void;
    /** 노드가 없어지거나 게임이 끝날 때 */
    stop?(): void;
  }

  const scene: {
    find(name: string): GameNode | null;
    findAll(name: string): GameNode[];
    /** 태그가 붙은 노드 (id 차례). 노드가 많아도 느려지지 않는다. 풀에 든 것은 빠진다 */
    withTag(tag: string): GameNode[];
    /** 총알처럼 자주 나고 없어지는 것: template(보통 숨겨 둔 노드)의 복사본을 size개 만들어 두고 되풀이해 쓴다 */
    pool(template: GameNode, options?: {size?: number; max?: number}): Pool;
    node(id: number): GameNode | null;
    readonly roots: GameNode[];
    create(options?: {name?: string; shape?: 'empty' | 'box' | 'sphere' | 'plane' | 'cylinder' | 'cone'; position?: VecLike; components?: Record<string, unknown>}): GameNode;
  };

  interface Pool {
    /** 만든 수, 나와 있는 수 */
    readonly size: number;
    readonly active: number;
    /** 하나 꺼낸다 (월드 자리, 돌림). max개가 모두 나와 있으면 null */
    take(at?: VecLike, rotation?: VecLike): GameNode | null;
    /** 돌려놓는다: 숨고, 몸체가 빠지고, 스크립트가 쉰다 */
    give(node: GameNode): boolean;
    giveAll(): void;
  }

  interface CharacterShape {radius?: number; height?: number; step?: number; gravity?: number}
  interface AgentOptions {
    /** m/s (기본 3.5) */
    speed?: number;
    /** 빨라지는 정도 (m/s², 기본 20) */
    accel?: number;
    /** 가는 쪽으로 도는 빠르기 (도/s, 기본 540, 0이면 안 돌린다) */
    turn?: number;
    /** 닿은 것으로 볼 거리 (m, 기본 0.3) */
    reach?: number;
    /** 서로 피하기 (기본 true) */
    avoid?: boolean;
  }
  interface Agent extends Character {
    /** 자리나 노드로 간다. 닿으면 true, 못 가거나 그새 다른 곳으로 보내면 false. 이어진 길이 없으면 갈 수 있는 데까지 간다 */
    goTo(target: VecLike | GameNode | Character, options?: {reach?: number}): Promise<boolean>;
    /** stop이나 goTo를 부를 때까지 따라간다 */
    follow(target: GameNode | Character, options?: {reach?: number}): boolean;
    stop(): void;
    set(options: AgentOptions): void;
    readonly state: 'idle' | 'searching' | 'moving' | 'arrived' | 'failed';
    readonly moving: boolean;
    readonly goal: Vec3 | null;
    /** 남은 길 (m) */
    readonly remaining: number;
    readonly path: Vec3[];
  }

  /** 상태 하나. 함수만 쓰면 update다. update가 다른 상태의 이름을 돌려주면 그리로 간다 */
  type MachineState = ((dt: number) => string | void) | {enter?(from: string | null): void; update?(dt: number): string | void; exit?(to: string | null): void};
  interface Machine {
    readonly state: string | null;
    /** 이 상태에 든 뒤 지난 시간 (초) */
    readonly time: number;
    go(state: string): void;
    stop(): void;
  }
  /** 행동 트리의 마디: true나 아무것도 안 돌려주면 됐다, false면 안 됐다, 'running'이면 아직. async 함수도 된다 */
  type BtLeaf = (dt: number) => boolean | 'running' | void | Promise<boolean | void>;
  interface BtNode {tick(self: unknown, dt: number): boolean | 'running'; reset(): void}
  type Bt = BtLeaf | BtNode;

  interface PlayerInput {
    value(action: string): number;
    down(action: string): boolean;
    pressed(action: string): boolean;
    released(action: string): boolean;
    /** 이 자리에 패드가 꽂혀 있다 */
    readonly connected: boolean;
    /** 이 플레이어의 패드만 떤다 */
    rumble(strong?: number, seconds?: number, weak?: number): void;
  }

  /** 이름은 입력 표의 동작 (forward, back, left, right, jump, run, use, fire, look-* 와 새로 넣은 것) */
  const input: {
    /** 0~1 */
    value(action: string): number;
    down(action: string): boolean;
    pressed(action: string): boolean;
    released(action: string): boolean;
    /** 플레이어 한 사람의 입력. 1~4번 패드이고, 키보드·마우스는 1번의 것이다 (input.keyboard로 바꾼다) */
    player(index: 1 | 2 | 3 | 4): PlayerInput;
    /** 패드가 꽂힌 플레이어 */
    readonly pads: number[];
    /** 패드가 꽂히거나 빠졌다 */
    onPad(fn: (player: number, connected: boolean) => void): void;
    /** 패드를 떤다 (모두). 세기 0~1, 초(5초까지), 여린 모터의 세기. 휴대폰에서는 기기가 떨고, 못 하는 기기에서는 아무 일도 없다 */
    rumble(strong?: number, seconds?: number, weak?: number): void;
    /** 키보드·마우스를 쓰는 플레이어. 0이면 아무도 아님 (input.value 같은 합친 값에는 늘 들어간다) */
    keyboard(player: 0 | 1 | 2 | 3 | 4): void;
    /** 동작의 지금 키 이름 */
    keys(action: string): string[];
    /** 게임 중에 키를 바꾼다. 설정에 저장되어 다음에도 남는다. null이면 처음 키로 */
    bind(action: string, keys: string[] | null): void;
    /** 다음에 누르는 키의 이름. Esc면 null */
    capture(): Promise<string | null>;
    /** 다음에 누르는 키로 바꾼다. 패드 단추를 누르면 패드 쪽만 바뀐다 */
    rebind(action: string): Promise<string | null>;
    mouse: {readonly x: number; readonly y: number; readonly wheel: number; readonly locked: boolean; lock(): void; unlock(): void};
  };

  interface LookOptions {sensitivity?: number; padSpeed?: number; minPitch?: number; maxPitch?: number; height?: number; /** 이 플레이어의 스틱만 */ player?: 1 | 2 | 3 | 4; /** false면 마우스로는 안 돈다 */ mouse?: boolean}
  interface WallOptions {/** 벽에 막히면 당긴다 (기본 true) */ wall?: boolean; wallRadius?: number; /** 벽으로 볼 충돌 층 */ layers?: string | string[]}
  interface Camera {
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
    thirdPerson(target: GameNode | Character, options?: LookOptions & WallOptions & {distance?: number; /** 뒤따르는 시간 (초, 기본 0) */ smooth?: number}): void;
    /** 한 번 부르면 알아서 따라간다. 여럿을 주면 모두 보이게 물러난다. null이면 그만둔다. 카메라를 직접 두어도 풀린다 */
    follow(target: GameNode | Character | (GameNode | Character)[] | null, options?: WallOptions & {
      /** 대상에서 카메라까지 (기본 [0, 6, 9]) */ offset?: VecLike;
      /** 볼 높이 (m, 기본 1) */ height?: number;
      /** 뒤따르는 시간 (초, 기본 0.15) */ smooth?: number;
      /** 대상이 보는 쪽 뒤에서 (하나일 때만) */ turn?: boolean;
      /** 빠르기만큼 앞을 본다 (초) */ lead?: number;
      /** 여럿일 때 벌어진 만큼 물러나는 배율 (기본 1.2) */ zoom?: number;
      fov?: number;
    }): void;
    /** 지금 보이는 데서 앞으로 정할 시점으로 부드럽게 넘어간다. 부른 뒤 새 시점을 정한다 */
    blend(seconds?: number, ease?: Ease): void;
    /** 흔들림: 세기(m), 시간(초), 빠르기 */
    shake(amount?: number, seconds?: number, speed?: number): void;
  }
  const camera: Camera & {
    /** 화면을 1~4개로 나눈다. 둘은 양옆(rows면 위아래), 셋은 위 하나와 아래 둘, 넷은 바둑판. rects로 자리를 직접 정한다: [x, y, 너비, 높이] (전체가 1, 왼쪽 위가 0) */
    split(count: 1 | 2 | 3 | 4, options?: {rows?: boolean; rects?: [number, number, number, number][]}): void;
    /** 1~4번 화면의 카메라. 1번은 camera와 같다 */
    view(view: number): Camera;
    readonly views: number;
  };

  interface Rope {
    readonly node: GameNode;
    /** 점 수 (마디 수 + 1). 점 0이 첫 끝이다 */
    readonly count: number;
    point(index: number): Vec3;
    velocity(index: number): Vec3;
    /** 마지막 점의 자리 */
    readonly end: Vec3;
    /** 점을 맨다. 노드에 매면 따라간다(offset은 노드 안 자리, 없으면 지금 떨어진 만큼). 자리를 주면 그 자리에, 비우면 지금 자리에 */
    pin(index: number, to?: GameNode | VecLike, offset?: VecLike): void;
    /** 푼다. 비우면 모두 */
    free(index?: number): void;
    /** 모든 점의 빠르기를 바꾼다 (m/s) */
    push(velocity: VecLike): void;
  }
  interface Cloth extends Rope {
    /** 한 줄과 한 칸의 점 수 (칸 수 + 1) */
    readonly columns: number;
    readonly rows: number;
    /** 가로·세로(왼쪽 위가 0,0)의 점 번호 */
    at(column: number, row: number): number;
  }

  interface Vehicle {
    readonly node: GameNode;
    /** 다시 부를 때까지 이어진다. throttle -1~1 (음수는 먼저 멈추고 뒤로), steer -1(왼쪽)~1(오른쪽), 나머지는 0~1 */
    drive(input?: {throttle?: number; steer?: number; brake?: number; handbrake?: number}): void;
    /** 입력 표의 forward·back·left·right와 jump(손 브레이크)로 몬다. update에서 부른다 */
    control(options?: {player?: 1 | 2 | 3 | 4}): void;
    /** 앞으로 가는 빠르기 (m/s) */
    readonly speed: number;
    /** 바퀴가 하나라도 땅에 닿았다 */
    readonly grounded: boolean;
    /** ground는 밟은 노드(땅이면 null), load는 누르는 힘(N), slip은 미끄러지는 빠르기(m/s), rate는 도는 빠르기(도/s) */
    readonly wheels: {node: GameNode; ground: GameNode | null; grounded: boolean; load: number; slip: number; rate: number}[];
  }

  interface Ragdoll {
    readonly node: GameNode;
    /** 아직 쓰러져 있다 */
    readonly active: boolean;
    /** 몸체가 된 뼈. 하나만 밀려면 그 노드의 impulse */
    readonly bones: GameNode[];
    /** 온몸의 가운데와 빠르기 */
    readonly position: Vec3;
    readonly velocity: Vec3;
    /** 움직임이 멈췄다 */
    readonly still: boolean;
    /** 온몸의 빠르기를 바꾼다 (m/s) */
    push(velocity: VecLike): void;
    /** fade초(기본 0.4) 동안 애니메이션으로 돌아간다. 캐릭터는 쓰러진 자리로 옮겨진다 */
    stop(options?: {fade?: number}): boolean;
  }

  interface JointOptions {
    /** 기본 hinge */
    type?: 'hinge' | 'ball' | 'fixed' | 'slider' | 'spring';
    /** 노드 안에서 (기본 [0, 1, 0]) */
    axis?: VecLike;
    /** 관절 자리 (노드 안) */
    anchor?: VecLike;
    /** 스프링의 다른 끝 (상대 노드 안) */
    toAnchor?: VecLike;
    /** 한계: 경첩은 도, 미끄럼·스프링은 m, 공은 max만 (벌어지는 각) */
    min?: number;
    max?: number;
    /** 공이 축 둘레로 도는 한계 (도) */
    twist?: number;
    /** 모터 빠르기 (도/s, m/s)와 가장 센 힘 (N·m, N) */
    motor?: number;
    force?: number;
    /** 처음 모습으로 되돌리는 힘 (N·m/rad) */
    hold?: number;
    /** 스프링의 길이(m), 세기(N/m), 출렁임 줄이기 */
    rest?: number;
    stiffness?: number;
    damping?: number;
    /** 이만한 힘(N)을 받으면 끊어진다 */
    breakForce?: number;
    /** 이은 둘이 서로 부딪힌다 (기본 false) */
    collide?: boolean;
  }
  interface Joint {
    readonly node: GameNode;
    /** 경첩은 도, 미끄럼은 m, 스프링은 길이(m), 공은 벌어진 각(도) */
    readonly value: number;
    readonly speed: number;
    /** 붙드는 데 드는 힘 (N) */
    readonly force: number;
    readonly broken: boolean;
    motor(speed: number, force?: number): void;
    limit(min: number, max: number): void;
    /** 한계를 없앤다 */
    free(): void;
    spring(stiffness: number, damping?: number): void;
    rest(length: number): void;
    break(): void;
    remove(): void;
  }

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
    /** node를 target에 잇는다. null이면 그 자리에 매단다. 노드 하나에 관절 하나 (더 필요하면 빈 자식 노드에). 둘 가운데 하나는 움직이는 몸체여야 한다 */
    join(node: GameNode, target: GameNode | null, options?: JointOptions): Joint;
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

  /** 저장. 값은 JSON이 되는 것만. 쓴 값은 0.5초 안에, 그리고 게임이 끝날 때 파일로 간다 */
  const save: {
    get<T = any>(key: string, fallback?: T): T;
    /** undefined면 지운다 */
    set(key: string, value: unknown): void;
    /** 지금 고른 칸 (기본 'main') */
    readonly slot: string;
    /** 칸을 고른다 (소문자·숫자·-). 저장된 것이 있으면 true */
    open(slot: string): boolean;
    slots(): {slot: string; version: number; time: number}[];
    clear(slot?: string): boolean;
    /** 바로 파일로. 못 썼으면 false */
    flush(): boolean;
    /** 저장 꼴의 판. 옛 판의 저장을 읽으면 upgrade가 고친다. 저장을 읽기 전에 부른다 */
    version(version: number, upgrade?: (data: any, from: number) => any): void;
    /** 칸과 상관없는 설정 (소리 크기, 바꾼 키) */
    settings: {get<T = any>(key: string, fallback?: T): T; set(key: string, value: unknown): void};
  };

  /** 길 찾기. 범위와 칸은 길 찾기 노드(nav.set)가 정하고, 없으면 처음 쓴 자리 둘레 128 m */
  const nav: {
    /** 걷는 길의 꺾이는 점. 없으면 null. 프레임마다 나눠 찾으므로 먼 길은 늦게 온다 */
    path(from: VecLike, to: VecLike, options?: {/** 차도를 피한다 (기본 true) */ avoidRoad?: boolean; /** 이어지지 않으면 갈 수 있는 데까지 */ partial?: boolean}): Promise<Vec3[] | null>;
    /** 가장 가까운 걸을 수 있는 자리 */
    nearest(at: VecLike, radius?: number): Vec3 | null;
    /** 둘레에서 걸어서 닿는 아무 자리 */
    random(at: VecLike, radius?: number): Vec3 | null;
    /** 곧게 걸어갈 수 있는가 */
    clear(from: VecLike, to: VecLike): boolean;
  };
  /** 상태 기계. 만든 스크립트가 this이고 프레임마다 update 앞에서 저절로 돈다 */
  function machine(states: Record<string, MachineState>, first?: string): Machine;
  /** 행동 트리 */
  const bt: {
    /** 차례로 모두 */
    all(...list: Bt[]): BtNode;
    /** 차례로, 하나가 될 때까지 */
    any(...list: Bt[]): BtNode;
    /** any와 같지만 프레임마다 앞에서부터 다시 본다: 급한 일을 앞에 둔다 */
    first(...list: Bt[]): BtNode;
    when(test: () => boolean, then: Bt): BtNode;
    not(node: Bt): BtNode;
    wait(seconds: number): BtNode;
    cooldown(seconds: number, node: Bt): BtNode;
    /** 프레임마다 돌린다. 마디의 this는 부른 스크립트 */
    run(tree: Bt): {stop(): void};
  };

  type EaseName = 'sine' | 'quad' | 'cubic' | 'expo' | 'back' | 'elastic' | 'bounce';
  /** 완급. 이름만 쓰면 in-out과 같다 */
  type Ease = 'linear' | EaseName | `${EaseName}-${'in' | 'out' | 'in-out'}` | ((t: number) => number);
  interface TweenOptions {
    /** 기본 quad-out */
    ease?: Ease;
    delay?: number;
    /** 더 되풀이할 수. true면 끝없이 */
    repeat?: number | true;
    /** 되풀이할 때마다 거꾸로 */
    yoyo?: boolean;
  }
  interface Tween {
    /** 다 갔으면 true, 그만두었거나 다른 tween이 대신했으면 false */
    readonly done: Promise<boolean>;
    readonly playing: boolean;
    stop(): void;
  }
  type TweenValue = number | Vec3 | readonly number[] | string;
  /** 값을 시간에 걸쳐 옮긴다: tween(node, {position: [0, 2, 0]}, 0.5). 수, Vec3, 배열, '#rrggbb' */
  const tween: {
    <T extends object>(target: T, to: {[K in keyof T]?: T[K] extends Vec3 ? VecLike : T[K]}, seconds: number, options?: TweenOptions): Tween;
    /** 바뀌는 값을 함수로 받는다 */
    value<T extends TweenValue>(from: T, to: T, seconds: number, fn: (value: T) => void, options?: TweenOptions): Tween;
    readonly eases: readonly string[];
  };

  /** 여럿이 함께 보는 노드 */
  interface NetNode<T extends object = Record<string, any>> {
    readonly node: GameNode;
    /** 주인의 번호. 씬에 있던 노드는 null */
    readonly player: number | null;
    /** 내 것인가 */
    readonly mine: boolean;
    /** 방장이 고치면 모두에게 간다 (JSON으로 쓸 수 있는 값). 손님은 읽기만 한다 */
    readonly values: T;
    /** 손님: 이어서 보여 주는 빠르기 (m/s, 부모 기준). 걷기 동작을 고를 때 쓴다 */
    readonly velocity: Vec3;
  }
  interface NetControl<I, S extends object> {
    /** 고정 단계(1/60초)마다 이 컴퓨터의 입력. 늘 같은 모양이어야 한다 (수, 참거짓, 짧은 글) */
    input(): I;
    /** 한 걸음. 입력과 state만 보고 움직인다: 방장도 같은 걸음을 밟고, 어긋나면 지난 입력을 다시 밟는다. 손님이 보낸 입력이니 크기를 믿지 않는다 */
    step(input: I, dt: number, state: S): void;
    /** 자리와 돌림 말고 걸음에 필요한 값 (남은 시간, 기운) */
    state?: S;
  }
  /** 온라인. 방장의 컴퓨터가 게임을 정하고 손님은 따라간다. 서버는 에디터의 온라인 창에서 정한다 */
  const net: {
    readonly state: 'off' | 'opening' | 'host' | 'guest';
    readonly online: boolean;
    /** 게임을 정하는 쪽인가. 혼자 할 때도 true */
    readonly isHost: boolean;
    /** 내 번호. 방장과 혼자 할 때는 0 */
    readonly me: number;
    /** 나를 포함한 모두의 번호 */
    readonly players: number[];
    readonly room: string;
    /** 손님: 남의 노드를 늦춰 보여 주는 시간 (초). 연결이 들쭉날쭉하면 늘어난다 */
    readonly delay: number;
    /** step이 지난 입력을 다시 밟는 중인가. 이때는 소리나 불꽃을 내지 않는다 */
    readonly replaying: boolean;
    /** 방을 만들고 방 번호를 준다 */
    host(options?: {/** 나를 포함해 2~64명 (기본 8) */ players?: number}): Promise<string>;
    join(room: string): Promise<void>;
    leave(): void;
    onJoin(fn: (player: number) => void): void;
    onLeave(fn: (player: number) => void): void;
    /** 방이 끝났다 (내가 나감, 방장이 나감, 끊김) */
    onEnd(fn: (reason: string) => void): void;
    /** 글 보내기: 방장은 모두에게(또는 to에게), 손님은 방장에게 */
    send(name: string, data?: unknown, options?: {to?: number}): void;
    /** from이 손님이면 믿을 수 없는 값이다 */
    on(name: string, fn: (data: any, from: number) => void): void;
    /** 씬에 있던 노드를 나눈다. 모든 컴퓨터가 start에서 부른다 */
    sync<T extends object = Record<string, any>>(node: GameNode, values?: T): NetNode<T>;
    /** 방장만: 씬에 있던 노드를 본떠 모두에게 만든다. 없애면 모두에게서 없어진다 */
    spawn<T extends object = Record<string, any>>(template: GameNode, options?: {at?: VecLike; rotation?: VecLike; player?: number; values?: T}): NetNode<T>;
    of(node: GameNode): NetNode | null;
    /** 입력으로 움직이는 노드. 주인의 화면에서는 바로 움직인다. 모든 컴퓨터가 부른다 */
    control<I, S extends object = Record<string, never>>(node: GameNode, control: NetControl<I, S>): void;
    /** 방장과 어긋나 되돌린 수 (디버그) */
    corrections(node: GameNode): number;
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
