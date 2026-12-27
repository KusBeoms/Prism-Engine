// 스크립트가 보는 전역(Script, Vec3, scene, input …). 엔진이 시작할 때 QuickJS 안에서 먼저 돈다(파일 이름 prism:core).
// __n은 C++ 함수 표(runner.cpp)이고, 숫자는 공유 배열 b로만 주고받는다. 스크립트에는 __n이 보이지 않는다.
// 타입은 engine/bindings/ts/prism-game.d.ts와 같이 고친다.
(function (n, b, contacts) {
  'use strict';
  const RAD = Math.PI / 180;
  const POSITION = 0, ROTATION = 1, SCALE = 2, WORLD = 3, VELOCITY = 4, ANGULAR = 5;
  const num = (v, d) => (typeof v === 'number' && isFinite(v) ? v : d);

  class Vec3 {
    constructor(x = 0, y = 0, z = 0) { this.x = x; this.y = y; this.z = z; }
    static from(v) { return Array.isArray(v) ? new Vec3(v[0], v[1], v[2]) : new Vec3(v.x, v.y, v.z); }
    set(x, y, z) { this.x = x; this.y = y; this.z = z; return this; }
    copy(v) { return this.set(v.x, v.y, v.z); }
    clone() { return new Vec3(this.x, this.y, this.z); }
    add(v) { return new Vec3(this.x + v.x, this.y + v.y, this.z + v.z); }
    sub(v) { return new Vec3(this.x - v.x, this.y - v.y, this.z - v.z); }
    scale(s) { return new Vec3(this.x * s, this.y * s, this.z * s); }
    dot(v) { return this.x * v.x + this.y * v.y + this.z * v.z; }
    cross(v) { return new Vec3(this.y * v.z - this.z * v.y, this.z * v.x - this.x * v.z, this.x * v.y - this.y * v.x); }
    length() { return Math.hypot(this.x, this.y, this.z); }
    distance(v) { return Math.hypot(this.x - v.x, this.y - v.y, this.z - v.z); }
    normalize() { const l = this.length(); return l > 1e-12 ? this.scale(1 / l) : new Vec3(); }
    lerp(v, t) { return new Vec3(this.x + (v.x - this.x) * t, this.y + (v.y - this.y) * t, this.z + (v.z - this.z) * t); }
    toArray() { return [this.x, this.y, this.z]; }
    toJSON() { return this.toArray(); }
    toString() { return `(${this.x}, ${this.y}, ${this.z})`; }
  }
  const put = (v, y, z) => {
    if (typeof v === 'number') { b[0] = v; b[1] = y; b[2] = z; }
    else if (Array.isArray(v)) { b[0] = v[0]; b[1] = v[1]; b[2] = v[2]; }
    else { const x = v.x, vy = v.y, vz = v.z; b[0] = x; b[1] = vy; b[2] = vz; }
  };
  const shove = (id, what, v, at) => {
    if (at !== undefined) { put(at); b[3] = b[0]; b[4] = b[1]; b[5] = b[2]; }
    put(v);
    return n.push(id, what, at !== undefined ? 1 : 0) === 1;
  };
  const gone = (id) => { throw new Error(`없어진 노드 (id ${id})`); };  // n.get과 n.set은 스스로 오류를 던진다

  // 노드의 값을 바로 읽고 쓰는 Vec3: node.position.x += 1
  const ID = Symbol('id'), WHAT = Symbol('what');
  class LiveVec extends Vec3 {
    constructor(id, what) { super(); this[ID] = id; this[WHAT] = what; }
    get x() { n.get(this[ID], this[WHAT]); return b[0]; }
    get y() { n.get(this[ID], this[WHAT]); return b[1]; }
    get z() { n.get(this[ID], this[WHAT]); return b[2]; }
    set x(v) { if (this[ID] === undefined) return; n.get(this[ID], this[WHAT]); b[0] = v; n.set(this[ID], this[WHAT]); }
    set y(v) { if (this[ID] === undefined) return; n.get(this[ID], this[WHAT]); b[1] = v; n.set(this[ID], this[WHAT]); }
    set z(v) { if (this[ID] === undefined) return; n.get(this[ID], this[WHAT]); b[2] = v; n.set(this[ID], this[WHAT]); }
    set(x, y, z) { put(x, y, z); n.set(this[ID], this[WHAT]); return this; }
    copy(v) { return this.set(v); }
    clone() { n.get(this[ID], this[WHAT]); return new Vec3(b[0], b[1], b[2]); }
  }

  const nodes = new Map();  // id → Node
  const wrap = (id) => {
    if (!id) return null;
    let v = nodes.get(id);
    if (!v && n.node(id) !== null) nodes.set(id, v = new Node(id));
    return v ?? null;
  };
  const VECS = ['position', 'rotation', 'scale', 'worldPosition', 'velocity', 'angularVelocity'];
  class Node {
    constructor(id) { this.id = id; Object.freeze(this); }
    get exists() { return n.node(this.id) !== null; }
    get name() { return n.node(this.id) ?? gone(this.id); }
    get parent() { return wrap(n.parent(this.id)); }
    get children() { return n.children(this.id).map(wrap); }
    get visible() { return n.visible(this.id, -1) === 1; }
    set visible(on) { n.visible(this.id, on ? 1 : 0); }
    get forward() {  // -z가 앞. rotation은 XYZ 차례의 도
      const r = this.rotation.clone(), x = r.x * RAD, y = r.y * RAD;
      return new Vec3(-Math.sin(y), Math.sin(x) * Math.cos(y), -Math.cos(x) * Math.cos(y));
    }
    child(name) {
      for (const c of this.children) {
        if (c.name === name) return c;
        const d = c.child(name);
        if (d) return d;
      }
      return null;
    }
    // 둘째 값이 벡터면 그 점(월드)에 준다
    impulse(x, y, z) {
      if (y !== undefined && typeof x !== 'number') return shove(this.id, 2, x, y);
      put(x, y, z);
      return n.impulse(this.id) === 1;
    }
    addForce(v, at) { return shove(this.id, 0, v, at); }
    addTorque(v) { return shove(this.id, 1, v); }
    addSpin(v) { return shove(this.id, 3, v); }
    clone(at) {
      if (at !== undefined) put(at);
      const id = n.spawn(this.id, at !== undefined ? 1 : 0);
      if (!id) gone(this.id);
      made.add(id);
      adopt(id);
      return wrap(id);
    }
    destroy() { remove(this.id); }
    hasTag(tag) { return n.tag(this.id, String(tag), -1); }
    addTag(tag) { n.tag(this.id, String(tag), 1); }
    removeTag(tag) { n.tag(this.id, String(tag), 0); }
    // 풀에서 꺼낸 노드면 돌려놓고, 아니면 없앤다
    release() { const p = pooled.get(this.id); if (p) p.give(this); else remove(this.id); }
    get animator() {  // 이 노드나 그 아래의 애니메이터. 없으면 null
      let a = animators.get(this.id);
      if (!a && n.animClip(this.id, '') !== -2) animators.set(this.id, a = new Animator(this.id));
      return a ?? null;
    }
    character(options) { return new Character(this.id, options ?? {}); }
    agent(options) { return new Agent(this.id, options ?? {}); }
    // 볼 수 있는가: 거리, 앞쪽 각도(도, 기본 360), 가리는 것
    sees(target, o = {}) { return sees(this, target, o); }
    get cloth() { const count = n.soft(this.id); return count && b[0] > 1 ? new Soft(this.id, count, b[0]) : null; }
    get rope() { const count = n.soft(this.id); return count && b[0] === 1 ? new Soft(this.id, count, 1) : null; }
    get vehicle() { return n.vehicleState(this.id, -1) < 0 ? null : new Vehicle(this.id); }
    // 쓰러뜨린다: 애니메이터의 뼈가 몸체가 된다. {velocity: 처음 속도}. 이미 쓰러져 있으면 그대로
    ragdoll(o = {}) {
      const r = n.ragdoll(this.id);
      if (typeof r === 'string') throw new Error('쓰러뜨리지 못함: ' + r);
      const doll = new RagdollBody(this.id);
      if (o.velocity) doll.push(o.velocity);
      return doll;
    }
    get isRagdoll() { return n.ragdollState(this.id, false) !== null; }
    get joint() { return n.jointState(this.id) < 0 ? null : new Joint(this.id); }
    script(cls) {
      for (const s of byNode.get(this.id) ?? []) if (!cls || (typeof cls === 'string' ? s.file === cls : s.self instanceof cls)) return s.self;
      return null;
    }
    get(component) { return call('scene.node', {id: this.id}).components[component] ?? null; }
    set(component, values) {
      for (const k of Object.keys(values)) call('scene.set', {ids: [this.id], component, key: k, value: values[k]});
    }
    // 표정 (이 노드나 그 아래에서 표정이 있는 첫 메시)
    get morphs() { return face(this.id)?.names.slice() ?? []; }
    morph(name, v) {
      const f = face(this.id), i = f ? f.names.indexOf(name) : -1;
      if (i < 0) throw new Error(`없는 표정: ${name} (있는 것: ${f ? f.names.join(', ') : '없음'})`);
      return n.morph(f.id, i, v === undefined ? 0 : num(v, 0), v === undefined ? 0 : 1);
    }
    toString() { return `Node(${this.id})`; }
  }
  const faces = new Map();
  const face = (id) => {
    let f = faces.get(id);
    if (!f) {
      const got = n.morphs(id);
      if (!got) return null;
      faces.set(id, f = {id: got[0], names: got.slice(1)});
    }
    return f;
  };
  const lives = new Map();
  VECS.forEach((name, what) => Object.defineProperty(Node.prototype, name, {
    get() {
      let l = lives.get(this.id);
      if (!l) lives.set(this.id, l = []);
      return l[what] ??= new LiveVec(this.id, what);
    },
    set(v) { put(v); n.set(this.id, what); },
  }));

  // 게임 중 애니메이션
  const animators = new Map();
  class Animator {
    constructor(id) { this.id = id; this.known = new Map(); this.params = new Map(); this.parts = new Map(); Object.freeze(this); }
    clip(name) {
      let i = this.known.get(name);
      if (i === undefined) {
        i = n.animClip(this.id, String(name));
        if (i < 0) throw new Error(`없는 클립: ${name} (있는 것: ${this.clips.join(', ') || '없음'})`);
        this.known.set(name, i);
      }
      return i;
    }
    get clips() { return n.animClips(this.id); }
    has(name) { return n.animClip(this.id, String(name)) >= 0; }
    // what: 클립 이름, 또는 섞을 줄 [[0, 'idle'], [3, 'walk'], [6, 'run']] (value로 고른다, 여섯까지)
    play(what, o = {}) {
      const row = Array.isArray(what) ? what.slice().sort((x, y) => x[0] - y[0]) : [[0, what]];
      if (!row.length || row.length > 6) throw new Error('섞을 클립은 1~6개');
      const ids = row.map((r) => this.clip(r[1]));
      const layer = num(o.layer, 0), loop = o.loop ?? true;
      const then = o.then === undefined ? -1 : this.clip(o.then);
      let mask = -1;
      if (o.mask !== undefined) {
        mask = n.animJoint(this.id, String(o.mask));
        if (mask < 0) throw new Error(`없는 관절: ${o.mask}`);
      }
      b[0] = num(o.speed, 1); b[1] = num(o.fade, 0.2); b[2] = num(o.start, 0);
      for (let i = 0; i < ids.length; ++i) { b[3 + i * 2] = ids[i]; b[4 + i * 2] = num(row[i][0], 0); }
      // 되풀이하지 않는 동작은 다시 부르면 처음부터
      if (!n.animPlay(this.id, ids.length, layer, loop ? 1 : 0, then, mask, (o.restart ?? !loop) ? 1 : 0)) throw new Error(`재생할 수 없음 (layer는 0~3): ${layer}`);
      if (o.value !== undefined) this.value(o.value, layer);
    }
    stop(o = {}) { n.animStop(this.id, num(o.layer, 0), num(o.fade, 0.2)); }
    value(v, layer = 0) { n.animSet(this.id, layer, 0, v); }
    speed(v, layer = 0) { n.animSet(this.id, layer, 1, v); }
    weight(v, layer = 0) { n.animSet(this.id, layer, 2, v); }
    state(layer = 0) {
      const i = n.animState(this.id, layer);
      return i < 0 ? null : {clip: this.clips[i], time: b[0], length: b[1], weight: b[2], playing: b[3] === 1};
    }
    // 상태 기계의 값
    param(name) {
      let i = this.params.get(name);
      if (i === undefined) {
        i = n.animParam(this.id, String(name));
        if (i === -2) throw new Error('상태 기계가 없음 (애니메이터에 animgraph를 만든다)');
        if (i < 0) throw new Error(`상태 기계에 없는 값: ${name}`);
        this.params.set(name, i);
      }
      return i;
    }
    set(name, v = true) { n.animParamSet(this.id, this.param(name), v === true ? 1 : v === false ? 0 : num(v, 0)); }
    get(name) { return n.animParamGet(this.id, this.param(name)); }
    trigger(name) { this.set(name, true); }
    current(layer = 0) { return n.animCurrent(this.id, layer); }
    go(state, o = {}) {
      if (!n.animGo(this.id, num(o.layer, 0), String(state), num(o.fade, 0.2))) throw new Error(`없는 상태: ${state}`);
    }
    // 실행 중 IK
    part(name) {
      let i = this.parts.get(name);
      if (i === undefined) {
        i = n.animPart(this.id, String(name));
        if (!i) throw new Error(`없는 관절: ${name}`);
        this.parts.set(name, i);
      }
      return i;
    }
    aim(kind, end, target, o) {
      const on = target !== null && target !== undefined && target !== false;
      const node = target instanceof Node || target instanceof Character ? target.id : 0;
      b[0] = b[1] = b[2] = 0;
      if (on && !node && target !== true) put(target);
      const f = o.forward ?? [0, 0, 0];
      b[3] = f[0]; b[4] = f[1]; b[5] = f[2];
      b[6] = num(o.weight, 1); b[7] = num(o.fade, 0.2); b[8] = num(o.limit, NaN); b[9] = num(o.lift, NaN);
      return n.animIk(this.id, kind, on ? 1 : 0, end, node, o.align === false ? 0 : 1) === 1;
    }
    // 손끝(어깨-팔꿈치-손의 손)을 목표로. null이면 놓는다
    reach(joint, target, o = {}) { if (!this.aim(0, this.part(joint), target, o)) throw new Error(`뻗을 수 없음: ${joint}`); }
    // 고개를 목표로. null이면 놓는다
    look(target, o = {}) {
      if (!this.aim(1, o.joint ? this.part(o.joint) : 0, target, o)) throw new Error('고개 관절을 모름 (look(목표, {joint: "Head"})이나 animik의 head)');
    }
    // 발을 땅에 맞춘다. [왼발, 오른발], 또는 정해 둔 발을 켜고 끄기
    feet(joints, o = {}) {
      if (joints && o.hips) this.aim(3, this.part(o.hips), true, o);
      if (Array.isArray(joints)) for (const j of joints) this.aim(2, this.part(j), true, o);
      else this.aim(2, 0, joints ? true : null, o);  // animik에 정해 둔 발을 켜고 끈다
    }
  }

  // 캡슐 캐릭터
  class Character {
    constructor(id, o) {
      this.id = id;
      this.radius = num(o.radius, 0.35);
      this.height = num(o.height, 1.75);
      this.step = num(o.step, 0.35);
      this.gravity = num(o.gravity, 1);
      if (!n.character(id, this.radius, this.height, this.step, this.gravity)) gone(id);
      chars.add(id);
    }
    get feet() { n.characterState(this.id); return new Vec3(b[0], b[1], b[2]); }
    get velocity() { n.characterState(this.id); return new Vec3(b[3], b[4], b[5]); }
    get grounded() { return n.characterState(this.id) === 1; }
    move(vx, vz) { n.characterMove(this.id, vx, vz); }
    jump(speed = 5) { n.characterJump(this.id, speed); }
    teleport(x, y, z) { put(x, y, z); n.characterTeleport(this.id); }
    // 동작 표의 left·right·forward·back·run·jump로 카메라 기준으로 걷는다. 방향(도)을 돌려주고, 안 움직이면 null
    walk(o = {}) {
      const p = num(o.player, 0);
      let x = soft('right', p) - soft('left', p), z = soft('back', p) - soft('forward', p);
      const l = Math.hypot(x, z), speed = soft('run', p) > 0.5 ? num(o.run, 6) : num(o.speed, 3.5);
      if (l > 1) { x /= l; z /= l; }
      const yaw = num(o.yaw, camera.yaw) * RAD, c = Math.cos(yaw), s = Math.sin(yaw);
      const vx = (x * c + z * s) * speed, vz = (-x * s + z * c) * speed;
      this.move(vx, vz);
      if (soft('jump', p) > 0 && b[1] === 1 && this.grounded) this.jump(num(o.jump, 5));
      return l > 0.05 ? Math.atan2(-vx, -vz) / RAD : null;
    }
  }

  // 길을 찾아 걷는 캐릭터. 갈 곳만 정하면 엔진이 벽을 돌고 서로 비킨다
  const agents = new Map();  // id → Agent (기다리는 것이 있는 동안)
  const STATES = ['idle', 'searching', 'moving', 'arrived', 'failed'];
  class Agent extends Character {
    constructor(id, o) {
      super(id, {radius: agentValue(id, 'radius', o.radius), height: agentValue(id, 'height', o.height), step: o.step, gravity: o.gravity});
      this.waits = [];
      this.set(o);
    }
    // {speed, accel, turn, reach, avoid}
    set(o) {
      b[0] = num(o.speed, NaN); b[1] = num(o.accel, NaN); b[2] = num(o.turn, NaN); b[3] = num(o.reach, NaN);
      b[4] = num(o.radius, NaN); b[5] = num(o.height, NaN);
      if (!n.agent(this.id, o.avoid === undefined ? -1 : o.avoid ? 1 : 0)) gone(this.id);
    }
    // 점이나 노드로 간다. 닿으면 true, 못 가거나 다른 곳으로 보내면 false
    goTo(target, o = {}) {
      const ticket = this.send(target, o, false);
      return new Promise((done) => {
        if (!ticket) return done(false);
        this.waits.push({ticket, done, owner: cur});
        agents.set(this.id, this);
      });
    }
    // 멈추라고 할 때까지 따라간다
    follow(node, o = {}) { return this.send(node, o, true) !== 0; }
    send(target, o, keep) {
      const id = target instanceof Node || target instanceof Character ? target.id : 0;
      if (!id) { put(target); if (!isFinite(b[0]) || !isFinite(b[1]) || !isFinite(b[2])) throw new Error('갈 곳은 자리 [x, y, z]나 노드'); }
      return n.agentGo(this.id, id, num(o.reach, NaN), keep ? 1 : 0);
    }
    stop() { n.agentStop(this.id); }
    get state() { return STATES[n.agentState(this.id)] ?? 'idle'; }
    get moving() { const s = n.agentState(this.id); return s === 1 || s === 2; }
    get goal() { return n.agentState(this.id) > 0 ? new Vec3(b[1], b[2], b[3]) : null; }
    get remaining() { return n.agentState(this.id) > 0 ? b[4] : 0; }
    get path() { return points(n.agentPath(this.id)); }
  }
  const agentValue = (id, key, v) => num(v, num(call('scene.node', {id}).components.agent?.[key], undefined));
  const points = (a) => { const out = []; for (let i = 0; i < a.length; i += 3) out.push(new Vec3(a[i], a[i + 1], a[i + 2])); return out; };
  const settle = (owner, done, v) => {
    if (owner?.dead) return;
    done(v);
    cur = owner;
    n.jobs();
    cur = null;
  };
  let asks = [];  // 길을 기다리는 nav.path
  const navTick = () => {
    for (const [id, a] of agents) {
      const s = n.agentState(id), ticket = b[0], waits = a.waits;
      a.waits = waits.filter((w) => s > 0 && s < 3 && w.ticket === ticket);
      if (!a.waits.length) agents.delete(id);
      for (const w of waits) if (!a.waits.includes(w)) settle(w.owner, w.done, s === 3 && w.ticket === ticket);
    }
    if (!asks.length) return;
    const list = asks;
    asks = [];
    for (const q of list) {
      const r = n.navAnswer(q.id);
      if (r === undefined) asks.push(q);
      else settle(q.owner, q.done, r && points(r));
    }
  };
  const nav = Object.freeze({
    // 걷는 길 (꺾이는 점). 길이 없으면 null. partial이면 갈 수 있는 데까지
    path(from, to, o = {}) {
      put(to); b[3] = b[0]; b[4] = b[1]; b[5] = b[2]; put(from);
      const id = n.navAsk(o.avoidRoad === false ? 0 : 1, o.partial ? 1 : 0);
      return new Promise((done) => { if (id) asks.push({id, done, owner: cur}); else done(null); });
    },
    nearest(at, radius = 3) { put(at); return n.navPoint(0, radius) ? new Vec3(b[0], b[1], b[2]) : null; },
    random(at, radius = 10) { put(at); return n.navPoint(1, radius) ? new Vec3(b[0], b[1], b[2]) : null; },
    clear(from, to) { put(to); b[3] = b[0]; b[4] = b[1]; b[5] = b[2]; put(from); return n.navPoint(2, 0); },
  });

  const sees = (self, target, o) => {
    const eye = self.worldPosition.clone(), at = target instanceof Character ? target.feet.add(new Vec3(0, target.height * 0.6, 0)) : target instanceof Node ? target.worldPosition.clone() : Vec3.from(target);
    eye.y += num(o.height, 0.5);
    const d = at.sub(eye), far = d.length();
    if (far > num(o.range, 30)) return false;
    const angle = num(o.angle, 360);
    if (angle < 360 && Math.hypot(d.x, d.z) > 1e-6) {
      const f = self.forward, dot = (f.x * d.x + f.z * d.z) / Math.max(1e-9, Math.hypot(f.x, f.z) * Math.hypot(d.x, d.z));
      if (Math.acos(Math.max(-1, Math.min(1, dot))) / RAD > angle / 2) return false;
    }
    if (far < 1e-6) return true;
    const id = target.id ?? 0;
    for (const h of query(RAY, eye, null, 0, d, {ignore: self, layers: o.layers}, true)) {
      let i = h.node?.id ?? 0;
      while (i && i !== id) i = n.parent(i);
      return i !== 0 && i === id;  // 처음 맞은 것이 대상이면 보인다
    }
    return true;
  };

  // 상태 기계: {이름: {enter(지난 상태), update(dt), exit(다음 상태)}} 또는 {이름: update}. 다른 이름을 돌려주면 그리로 간다
  let machines = [];
  class Machine {
    constructor(states, first, owner) {
      this.states = states; this.owner = owner; this.state = null; this.time = 0; this.on = true;
      if (first !== undefined) this.go(first);
    }
    call(name, x) {
      const s = this.states[this.state], fn = typeof s === 'function' ? (name === 'update' ? s : undefined) : s?.[name];
      return typeof fn === 'function' ? fn.call(this.owner?.self ?? undefined, x) : undefined;
    }
    go(name) {
      if (!Object.hasOwn(this.states, name)) throw new Error(`없는 상태: ${name} (있는 것: ${Object.keys(this.states).join(', ')})`);
      const before = this.state;
      if (before !== null) this.call('exit', name);
      this.state = name;
      this.time = 0;
      this.call('enter', before);
    }
    step(dt) {
      this.time += dt;
      const now = this.state, next = now === null ? undefined : this.call('update', dt);
      if (typeof next === 'string' && this.state === now && next !== now) this.go(next);
    }
    stop() { if (this.on && this.state !== null) this.call('exit', null); this.on = false; this.state = null; }
  }
  const machine = (states, first) => { const m = new Machine(states, first, cur); machines.push(m); return m; };
  const stepMachine = function (m, dt) { m.step(dt); };

  // 행동 트리. 마디는 (dt) → true(됐다) | false(안 됐다) | 'running', 또는 async 함수
  const leaf = (t) => {
    if (t && typeof t.tick === 'function') return t;
    if (typeof t !== 'function') throw new Error('행동 트리의 마디는 함수이거나 bt.…가 만든 것');
    let wait = null;
    return {
      tick(self, dt) {
        if (!wait) {
          const r = t.call(self, dt);
          if (r === null || typeof r !== 'object' || typeof r.then !== 'function') return r === 'running' ? r : r !== false;
          const w = wait = {end: undefined};
          r.then((v) => { w.end = v !== false; }, (e) => { w.end = false; w.error = e; });
          return 'running';
        }
        if (wait.end === undefined) return 'running';
        const w = wait;
        wait = null;
        if (w.error) throw w.error;
        return w.end;
      },
      reset() { wait = null; },
    };
  };
  const row = (list, stop) => {  // stop을 만나면 그 답으로 끝
    const kids = list.map(leaf);
    let at = 0;
    return {
      tick(self, dt) {
        while (at < kids.length) {
          const r = kids[at].tick(self, dt);
          if (r === 'running') return r;
          if (r === stop) { at = 0; return r; }
          ++at;
        }
        at = 0;
        return !stop;
      },
      reset() { at = 0; for (const k of kids) k.reset(); },
    };
  };
  const bt = Object.freeze({
    all: (...list) => row(list, false),   // 차례로, 하나라도 안 되면 그만
    any: (...list) => row(list, true),    // 차례로, 하나라도 되면 그만
    // 프레임마다 앞에서부터 다시 본다: 앞의 것이 되기 시작하면 하던 뒤의 것을 그만둔다
    first(...list) {
      const kids = list.map(leaf);
      let on = -1;
      return {
        tick(self, dt) {
          for (let i = 0; i < kids.length; ++i) {
            const r = kids[i].tick(self, dt);
            if (r === false) continue;
            if (on !== i && on >= 0) kids[on].reset();
            on = r === 'running' ? i : -1;
            return r;
          }
          on = -1;
          return false;
        },
        reset() { on = -1; for (const k of kids) k.reset(); },
      };
    },
    // 조건이 맞는 동안만
    when(test, then) {
      const k = leaf(then);
      return {tick(self, dt) { if (test.call(self)) return k.tick(self, dt); k.reset(); return false; }, reset() { k.reset(); }};
    },
    not(t) { const k = leaf(t); return {tick(self, dt) { const r = k.tick(self, dt); return r === 'running' ? r : !r; }, reset() { k.reset(); }}; },
    wait(seconds) { let end = null; return {tick() { end ??= time + seconds; if (time < end) return 'running'; end = null; return true; }, reset() { end = null; }}; },
    // 끝난 뒤 그만큼은 다시 하지 않는다
    cooldown(seconds, t) {
      const k = leaf(t);
      let next = -Infinity;
      return {tick(self, dt) { if (time < next) return false; const r = k.tick(self, dt); if (r === true) next = time + seconds; return r; }, reset() { k.reset(); }};
    },
    // 프레임마다 저절로 돈다
    run(t) {
      const k = leaf(t), m = {owner: cur, on: true, step(dt) { k.tick(m.owner?.self, dt); }, stop() { m.on = false; k.reset(); }};
      machines.push(m);
      return m;
    },
  });

  const scene = Object.freeze({
    find: (name) => wrap(n.find(String(name))[0] ?? 0),
    findAll: (name) => n.find(String(name)).map(wrap),
    withTag: (tag) => n.tagged(String(tag)).map(wrap),
    pool: (template, options) => new Pool(template, options ?? {}),
    node: (id) => wrap(id),
    get roots() { return n.children(0).map(wrap); },
    create(options = {}) {
      const id = call('scene.create', {select: false, ...options, ...(options.position ? {position: Vec3.from(options.position).toArray()} : {})}).id;
      made.add(id);
      return wrap(id);
    },
  });

  // 되풀이해 쓰는 노드: 없애지 않고 숨겨 두었다가 다시 꺼낸다
  const pooled = new Map();  // 노드 id → 풀
  class Pool {
    constructor(template, o) {
      this.template = template;
      this.max = num(o.max, 10000);
      this.free = [];
      this.rows = new Map();
      this.active = 0;
      for (let i = Math.min(num(o.size, 0), this.max); i > 0; --i) this.grow();
    }
    get size() { return this.rows.size; }
    grow() {
      const node = this.template.clone(), scripts = [];
      const walk = (id) => { for (const s of byNode.get(id) ?? []) scripts.push(s); for (const c of n.children(id)) walk(c); };
      walk(node.id);
      this.rows.set(node.id, {node, scripts, on: false});
      pooled.set(node.id, this);
      this.park(node.id, scripts);
      this.free.push(node.id);
    }
    park(id, scripts) {
      n.enable(id, 0);
      for (const s of scripts) s.paused = true;
      for (const t of timers) if (t.fn && scripts.includes(t.owner)) t.fn = null;
      for (const t of tweens) if (scripts.includes(t.owner) || t.target?.id === id) t.on = false;
    }
    // 자리(월드)를 주면 거기 놓는다. 더 만들 수 없으면 null
    take(at, rotation) {
      if (!this.free.length) {
        if (this.rows.size >= this.max) return null;
        this.grow();
      }
      const row = this.rows.get(this.free.pop()), node = row.node;
      if (at !== undefined) node.worldPosition = at;
      if (rotation !== undefined) node.rotation = rotation;
      n.enable(node.id, 1);
      row.on = true;
      ++this.active;
      for (const s of row.scripts) s.paused = false;
      for (const s of row.scripts) if (!s.dead && typeof s.self.onTake === 'function') run(s, s.self.onTake);
      return node;
    }
    give(node) {
      const row = this.rows.get(node.id);
      if (!row?.on) return false;
      row.on = false;
      for (const s of row.scripts) if (!s.dead && typeof s.self.onGive === 'function') run(s, s.self.onGive);
      if (!this.rows.has(node.id)) return true;  // onGive가 없앴다
      --this.active;
      this.park(node.id, row.scripts);
      this.free.push(node.id);
      return true;
    }
    giveAll() { for (const r of this.rows.values()) if (r.on) this.give(r.node); }
    forget(id) {
      const row = this.rows.get(id);
      if (!row) return;
      this.rows.delete(id);
      if (row.on) --this.active;
      else { const i = this.free.indexOf(id); if (i >= 0) this.free.splice(i, 1); }
    }
  }

  const actions = new Map();
  const actionId = (name) => {
    let id = actions.get(name);
    if (id === undefined) {
      id = n.action(String(name));
      if (id < 0) throw new Error(`입력 표에 없는 동작: ${name}`);
      actions.set(name, id);
    }
    return id;
  };
  // 없는 동작이면 0
  const soft = (name, player = 0) => { const id = n.action(name); if (id < 0) return 0; n.inputOf(player, id); return b[0]; };
  const players = [];
  const player = (i) => {
    if (!(i >= 1 && i <= 4 && Number.isInteger(i))) throw new Error(`플레이어는 1~4: ${i}`);
    return players[i] ??= Object.freeze({
      value: (name) => { n.inputOf(i, actionId(name)); return b[0]; },
      down: (name) => { n.inputOf(i, actionId(name)); return b[0] > 0.5; },
      pressed: (name) => { n.inputOf(i, actionId(name)); return b[1] === 1; },
      released: (name) => { n.inputOf(i, actionId(name)); return b[2] === 1; },
      get connected() { return (n.pads() >> (i - 1) & 1) === 1; },
      rumble: (strong = 1, seconds = 0.2, weak = strong) => { n.rumble(i, num(strong, 1), num(weak, 1), num(seconds, 0.2)); },
    });
  };
  let padSeen = 0;
  const padHandlers = [];
  const padWatch = () => {
    const now = n.pads();
    if (now === padSeen) return;
    const changed = now ^ padSeen;
    padSeen = now;
    for (let i = 0; i < 4; ++i)
      if (changed >> i & 1) for (const h of padHandlers) if (!h.owner?.dead) run(h.owner, h.fn, i + 1, (now >> i & 1) === 1);
  };
  let captures = [];
  const listen = () => {  // input.capture를 기다리는 것
    if (!captures.length) return;
    const key = n.lastKey();
    if (!key) return;
    const list = captures;
    captures = [];
    for (const c of list) {
      c.done(key === 'Escape' ? null : key);
      cur = c.owner;
      n.jobs();
      cur = null;
    }
  };
  const firstKeys = new Map();  // 바꾸기 전의 키 (프로젝트의 입력 표)
  const keysOf = (name) => JSON.parse(n.keys(actionId(name)));
  const bindKeys = (name, keys) => {
    const id = actionId(name);
    if (!firstKeys.has(name)) firstKeys.set(name, keysOf(name));
    if (!n.bind(id, JSON.stringify(keys ?? firstKeys.get(name)))) throw new Error(`키는 이름 16개까지의 배열: ${name}`);
  };
  const bind = (name, keys) => {
    bindKeys(name, keys);
    const all = settings.get('input', {});
    if (keys) all[name] = [...keys]; else delete all[name];
    settings.set('input', all);
  };
  const mouse = Object.freeze({
    get x() { n.mouse(); return b[0]; },
    get y() { n.mouse(); return b[1]; },
    get wheel() { n.mouse(); return b[2]; },
    get locked() { return n.mouseLock(-1) === 1; },
    lock: () => { n.mouseLock(1); },
    unlock: () => { n.mouseLock(0); },
  });
  const input = Object.freeze({
    value: (name) => { n.input(actionId(name)); return b[0]; },
    down: (name) => { n.input(actionId(name)); return b[0] > 0.5; },
    pressed: (name) => { n.input(actionId(name)); return b[1] === 1; },
    released: (name) => { n.input(actionId(name)); return b[2] === 1; },
    mouse,
    player,
    get pads() { const bits = n.pads(); return [1, 2, 3, 4].filter((i) => bits >> (i - 1) & 1); },
    onPad(fn) { padHandlers.push({owner: cur, fn}); },
    keyboard: (i) => { n.keyboard(i); },
    // 패드를 떤다: 세기 0~1, 초, 여린 모터의 세기
    rumble: (strong = 1, seconds = 0.2, weak = strong) => { n.rumble(0, num(strong, 1), num(weak, 1), num(seconds, 0.2)); },
    keys: keysOf,
    bind,
    capture: () => new Promise((done) => captures.push({owner: cur, done})),
    // 다음에 누르는 키로 바꾼다. 패드 단추를 누르면 패드 쪽만, 아니면 키보드·마우스 쪽만 바뀐다. Esc면 그만두고 null
    async rebind(name) {
      const before = keysOf(name), key = await input.capture();
      if (key === null) return null;
      const pad = key.startsWith('Pad');
      bind(name, [key, ...before.filter((k) => k.startsWith('Pad') !== pad)]);
      return key;
    },
  });

  // 저장. 칸마다 JSON 객체 하나이고 {version, time, data}로 싸서 엔진에 넘긴다
  let saveVersion = 1, saveUpgrade = null;
  class Store {
    constructor(slot) { this.slot = slot; this.data = null; this.dirty = -1; }
    load() {
      if (this.data) return this.data;
      const t = n.saveRead(this.slot), own = this.slot !== 'settings';
      let data = {};
      this.found = t !== null;
      if (t !== null) {
        const j = JSON.parse(t), from = num(j.version, 1);
        data = j.data && typeof j.data === 'object' ? j.data : {};
        if (own && from > saveVersion) throw new Error(`저장 칸 ${this.slot}은 더 새로운 판(${from})의 게임이 만든 것이라 열지 않는다 (이 게임은 ${saveVersion})`);
        if (own && from < saveVersion && saveUpgrade) {
          data = saveUpgrade(data, from) ?? data;
          this.dirty = time;
        }
      }
      return this.data = data;
    }
    get(key, fallback) { const v = this.load()[key]; return v === undefined ? fallback : JSON.parse(JSON.stringify(v)); }
    set(key, value) {
      const data = this.load(), t = value === undefined ? undefined : JSON.stringify(value);
      if (t === undefined) delete data[key]; else data[key] = JSON.parse(t);
      if (this.dirty < 0) this.dirty = time;
    }
    flush() {
      if (this.dirty < 0) return true;
      const good = n.saveWrite(this.slot, JSON.stringify({version: this.slot === 'settings' ? 1 : saveVersion, time: Math.floor(Date.now() / 1000), data: this.data}));
      this.dirty = good ? -1 : time + 10;  // 못 썼으면 조금 뒤에 다시
      this.found ||= good;
      return good;
    }
  }
  const settings = new Store('settings');
  let slot = new Store('main');
  const slotName = (name) => {
    const s = String(name);
    if (!/^[a-z0-9-]{1,40}$/.test(s) || s === 'settings') throw new Error(`칸 이름은 소문자·숫자·- 1~40자 (settings는 설정이 쓴다): ${s}`);
    return s;
  };
  const save = Object.freeze({
    get slot() { return slot.slot; },
    // 칸을 고른다. 저장된 것이 있으면 true
    open(name) {
      const next = new Store(slotName(name));
      slot.flush();
      next.load();
      slot = next;
      return slot.found;
    },
    get: (key, fallback) => slot.get(key, fallback),
    set: (key, value) => { slot.set(key, value); },
    flush: () => { const a = slot.flush(), z = settings.flush(); return a && z; },
    clear(name = slot.slot) {
      const s = slotName(name);
      if (!n.saveWrite(s, '')) return false;
      if (s === slot.slot) slot = new Store(s);
      return true;
    },
    slots: () => n.saveSlots().filter((s) => s !== 'settings').map((s) => {
      const j = JSON.parse(n.saveRead(s) ?? '{}');
      return {slot: s, version: num(j.version, 1), time: num(j.time, 0)};
    }),
    // 저장 꼴이 바뀌면 판을 올리고, 옛 판의 값을 고치는 함수를 준다
    version(v, upgrade) {
      if (!(v >= 1 && Number.isInteger(v))) throw new Error('저장 판은 1 이상의 정수');
      if (slot.data) throw new Error('save.version은 저장을 읽기 전에 부른다');
      saveVersion = v;
      saveUpgrade = upgrade ?? null;
    },
    settings: Object.freeze({
      get: (key, fallback) => settings.get(key, fallback),
      set: (key, value) => { settings.set(key, value); },
    }),
  });
  const saveTick = () => {
    if (slot.dirty >= 0 && time - slot.dirty >= 0.5) slot.flush();
    if (settings.dirty >= 0 && time - settings.dirty >= 0.5) settings.flush();
  };

  // 완급 곡선 (0~1 → 0~1)
  const EASE = {linear: (t) => t};
  const curve = (name, f) => {
    EASE[`${name}-in`] = f;
    EASE[`${name}-out`] = (t) => 1 - f(1 - t);
    EASE[name] = EASE[`${name}-in-out`] = (t) => (t < 0.5 ? f(t * 2) / 2 : 1 - f(2 - t * 2) / 2);
  };
  curve('sine', (t) => 1 - Math.cos(t * Math.PI / 2));
  curve('quad', (t) => t * t);
  curve('cubic', (t) => t * t * t);
  curve('expo', (t) => (t <= 0 ? 0 : 2 ** (10 * t - 10)));
  curve('back', (t) => t * t * (2.70158 * t - 1.70158));
  curve('elastic', (t) => (t <= 0 ? 0 : t >= 1 ? 1 : -(2 ** (10 * t - 10)) * Math.sin((t * 10 - 10.75) * 2 * Math.PI / 3)));
  curve('bounce', (t) => {
    let u = 1 - t;
    const k = 7.5625, d = 2.75;
    if (u < 1 / d) return 1 - k * u * u;
    if (u < 2 / d) { u -= 1.5 / d; return 1 - (k * u * u + 0.75); }
    if (u < 2.5 / d) { u -= 2.25 / d; return 1 - (k * u * u + 0.9375); }
    u -= 2.625 / d;
    return 1 - (k * u * u + 0.984375);
  });
  const easing = (e) => {
    if (typeof e === 'function') return e;
    const f = EASE[e ?? 'quad-out'];
    if (!f) throw new Error(`없는 완급: ${e} (있는 것: ${Object.keys(EASE).join(', ')})`);
    return f;
  };
  const HEX = /^#[0-9a-f]{6}$/i;
  const toLinear = (c) => (c <= 0.04045 ? c / 12.92 : ((c + 0.055) / 1.055) ** 2.4);
  const toSrgb = (c) => (c <= 0.0031308 ? c * 12.92 : 1.055 * c ** (1 / 2.4) - 0.055);
  // 두 값 사이를 고르는 함수: 수, Vec3, 수의 배열, '#rrggbb'(빛의 세기로 섞는다)
  const between = (from, to) => {
    if (typeof from === 'number' && typeof to === 'number') return (k) => from + (to - from) * k;
    if (typeof from === 'string' && HEX.test(from) && HEX.test(to)) {
      const part = (s, i) => toLinear(parseInt(s.slice(1 + i * 2, 3 + i * 2), 16) / 255);
      const a = [0, 1, 2].map((i) => part(from, i)), z = [0, 1, 2].map((i) => part(to, i));
      return (k) => '#' + a.map((v, i) => Math.round(255 * toSrgb(Math.max(0, Math.min(1, v + (z[i] - v) * k)))).toString(16).padStart(2, '0')).join('');
    }
    if (from instanceof Vec3 && to && typeof to === 'object') {
      const a = new Vec3(from.x, from.y, from.z), z = Vec3.from(to), out = new Vec3();
      return (k) => out.set(a.x + (z.x - a.x) * k, a.y + (z.y - a.y) * k, a.z + (z.z - a.z) * k);
    }
    if (Array.isArray(from) && Array.isArray(to) && from.length === to.length) {
      const a = [...from], z = [...to];
      return (k) => a.map((v, i) => v + (z[i] - v) * k);
    }
    throw new Error('움직일 값은 둘 다 수, Vec3, 같은 길이의 배열, #rrggbb 가운데 하나');
  };
  let tweens = [];
  const addTween = (target, keys, apply, seconds, o) => {
    const t = {target, keys, apply, seconds: Math.max(0, num(seconds, 0)), wait: Math.max(0, num(o.delay, 0)), at: 0, ease: easing(o.ease),
      repeat: o.repeat === true ? Infinity : num(o.repeat, 0), yoyo: !!o.yoyo, back: false, on: true, owner: cur, settle: null};
    // 같은 값을 움직이던 것은 새것이 대신한다
    if (target) for (const p of tweens) if (p.on && p.target === target && p.keys.some((k) => keys.includes(k))) p.on = false;
    tweens.push(t);
    const done = new Promise((r) => { t.settle = r; });
    return Object.freeze({
      done,  // 다 갔으면 true, 그만두었으면 false
      get playing() { return t.on; },
      stop() { t.on = false; },
    });
  };
  const tween = (target, to, seconds, o = {}) => {
    const keys = Object.keys(to), parts = keys.map((k) => between(target[k], to[k]));
    return addTween(target, keys, (k) => { for (let i = 0; i < keys.length; ++i) target[keys[i]] = parts[i](k); }, seconds, o);
  };
  tween.value = (from, to, seconds, fn, o = {}) => {
    const f = between(from, to);
    return addTween(null, [], (k) => fn(f(k)), seconds, o);
  };
  tween.eases = Object.freeze(Object.keys(EASE));
  Object.freeze(tween);
  const tweenStep = function (t, dt) {
    if (t.wait > 0) { t.wait -= dt; if (t.wait > 0) return; dt = -t.wait; t.wait = 0; }
    t.at += dt;
    while (t.at >= t.seconds && t.repeat > 0 && t.seconds > 0) {
      t.at -= t.seconds;
      --t.repeat;
      if (t.yoyo) t.back = !t.back;
    }
    const end = t.at >= t.seconds, k = end ? 1 : t.at / t.seconds;
    const p = t.back ? 1 - k : k;
    t.apply(p === 0 || p === 1 ? p : t.ease(p));  // 끝은 꼭 맞게
    if (end) { t.on = false; t.ended = true; }
  };
  const tweenTick = (dt) => {
    if (!tweens.length) return;
    let dead = false;
    for (let i = 0, l = tweens, count = l.length; i < count; ++i) {
      const t = l[i];
      if (t.owner?.dead || (t.target instanceof Node && n.node(t.target.id) === null)) t.on = false;
      if (t.on) {
        const errors = t.owner?.seen.size;
        run(t.owner, tweenStep, t, dt);
        if (t.owner && t.owner.seen.size !== errors) t.on = false;  // 오류가 나는 것은 되풀이하지 않는다
      }
      if (t.on) continue;
      dead = true;
      if (t.owner?.dead) continue;
      t.settle(!!t.ended);
      cur = t.owner;
      n.jobs();
      cur = null;
    }
    if (dead) tweens = tweens.filter((t) => t.on);
  };

  const POSE = ['x', 'y', 'z', 'yaw', 'pitch', 'fov'];
  const decay = (dt, seconds) => (seconds > 0 ? 1 - Math.exp(-dt / seconds) : 1);
  const turnTo = (from, to) => ((to - from + 540) % 360 + 360) % 360 - 180;
  // 카메라 하나. view 0이 화면 전체(나누면 첫 화면)이고 1~3은 나눈 화면
  const makeCamera = (view) => {
    const cam = {x: 0, y: 0, z: 0, yaw: 0, pitch: 0, fov: 60, ready: false};
    const camLoad = () => {
      if (cam.ready) return;
      n.cameraGet();
      [cam.x, cam.y, cam.z, cam.yaw, cam.pitch, cam.fov] = b;
      cam.ready = true;
    };
    // 바뀐 값은 프레임 끝(camOut)에 한 번 보낸다. 스크립트가 직접 두면 따라가기는 풀린다
    let camDirty = false, camSent = false, rig = null, blend = null;
    let shakes = [];
    const camStore = () => { camDirty = true; rig = null; };
    const seen = {x: 0, y: 0, z: 0, yaw: 0, pitch: 0, fov: 60};  // 지난 프레임에 보인 것 (흔들림 빼고)
    const camOut = (dt) => {
      if (rig) run(rig.owner, rig.step, dt);
      if (!camDirty && !blend && !shakes.length) return;
      camLoad();
      camDirty = false;
      for (const k of POSE) seen[k] = cam[k];
      if (blend) {
        blend.at += dt;
        const k = blend.at >= blend.seconds ? 1 : blend.ease(blend.at / blend.seconds), f = blend.from;
        for (const p of POSE) seen[p] = f[p] + (p === 'yaw' ? turnTo(f.yaw, cam.yaw) : cam[p] - f[p]) * k;
        if (blend.at >= blend.seconds) blend = null;
      }
      camSent = true;
      let mx = 0, my = 0;
      for (const s of shakes) {
        s.at += dt;
        const left = Math.max(0, 1 - s.at / s.seconds), a = s.amount * left * left, t = s.at * s.speed;
        mx += a * (Math.sin(t * 1.9 + s.phase) + Math.sin(t * 3.1 + s.phase * 2)) / 2;
        my += a * (Math.sin(t * 2.3 + s.phase * 3) + Math.sin(t * 3.7 + s.phase)) / 2;
      }
      if (shakes.length) {
        shakes = shakes.filter((s) => s.at < s.seconds);
        camDirty = !shakes.length;  // 다음 프레임에 제자리로
      }
      const y = seen.yaw * RAD;
      b[0] = seen.x + Math.cos(y) * mx; b[1] = seen.y + my; b[2] = seen.z - Math.sin(y) * mx;
      b[3] = seen.yaw + mx * 3; b[4] = seen.pitch + my * 3; b[5] = seen.fov;
      if (view) n.cameraView(view, false); else n.cameraSet();
    };
    // from에서 dir로 want만큼: 벽에 막히면 그 앞까지. 막힐 때는 바로, 풀릴 때는 천천히 물러난다
    const arm = {id: 0, length: 0, x: 0, y: 0, z: 0};
    const reach = (from, dir, want, id, o) => {
      if (o.wall === false) { arm.id = id; return arm.length = want; }
      let d = want;
      const hit = query(SPHERE, from, null, num(o.wallRadius, 0.2), dir.scale(want), {ignore: id, layers: o.layers}, false)[0];
      if (hit) d = Math.max(0.3, hit.distance);
      if (arm.id !== id) { arm.id = id; arm.length = d; }
      return arm.length = d < arm.length ? d : arm.length + (d - arm.length) * decay(game.dt, 0.2);
    };
    const spot = (t) => (t instanceof Character ? t.feet : t.worldPosition.clone());
    const alive = (t) => n.node(t.id) !== null;
    const look = (dt, o) => {
      const s = num(o.sensitivity, 0.12), pad = num(o.padSpeed, 160);
      const p = num(o.player, 0);
      n.mouse();
      const mx = o.mouse === false ? 0 : b[0], my = o.mouse === false ? 0 : b[1];
      cam.yaw -= mx * s + (soft('look-right', p) - soft('look-left', p)) * pad * dt;
      cam.pitch -= my * s + (soft('look-down', p) - soft('look-up', p)) * pad * dt;
      cam.pitch = Math.max(num(o.minPitch, -80), Math.min(num(o.maxPitch, 80), cam.pitch));
      cam.yaw %= 360;
    };
    const api = {
      get position() { camLoad(); return new Vec3(cam.x, cam.y, cam.z); },
      set position(v) { camLoad(); const p = Vec3.from(v); cam.x = p.x; cam.y = p.y; cam.z = p.z; camStore(); },
      get yaw() { camLoad(); return cam.yaw; },
      set yaw(v) { camLoad(); cam.yaw = v; camStore(); },
      get pitch() { camLoad(); return cam.pitch; },
      set pitch(v) { camLoad(); cam.pitch = v; camStore(); },
      get fov() { camLoad(); return cam.fov; },
      set fov(v) { camLoad(); cam.fov = v; camDirty = true; },  // 따라가기는 그대로
      get forward() {
        camLoad();
        const y = cam.yaw * RAD, p = cam.pitch * RAD;
        return new Vec3(-Math.sin(y) * Math.cos(p), Math.sin(p), -Math.cos(y) * Math.cos(p));
      },
      lookAt(v) {
        camLoad();
        const t = Vec3.from(v), dx = t.x - cam.x, dy = t.y - cam.y, dz = t.z - cam.z;
        cam.yaw = Math.atan2(-dx, -dz) / RAD;
        cam.pitch = Math.atan2(dy, Math.hypot(dx, dz)) / RAD;
        camStore();
      },
      // 마우스·패드로 둘러보는 1인칭. 프레임마다 update에서 부른다
      firstPerson(target, o = {}) {
        camLoad();
        look(game.dt, o);
        const f = target instanceof Character ? target.feet : target.worldPosition.clone();
        cam.x = f.x; cam.y = f.y + num(o.height, 1.6); cam.z = f.z;
        camStore();
      },
      // 뒤에서 따라가는 3인칭. 벽에 닿으면 당겨진다
      thirdPerson(target, o = {}) {
        camLoad();
        look(game.dt, {minPitch: -70, maxPitch: 40, ...o});
        const f = spot(target), fresh = arm.id !== target.id || Math.hypot(f.x - arm.x, f.y - arm.y, f.z - arm.z) > 10;
        const k = fresh ? 1 : decay(game.dt, num(o.smooth, 0));
        arm.x += (f.x - arm.x) * k; arm.y += (f.y - arm.y) * k; arm.z += (f.z - arm.z) * k;
        const from = new Vec3(arm.x, arm.y + num(o.height, 1.5), arm.z), back = this.forward.scale(-1);
        const d = reach(from, back, num(o.distance, 4), target.id, o);
        cam.x = from.x + back.x * d; cam.y = from.y + back.y * d; cam.z = from.z + back.z * d;
        camStore();
      },
      // 한 번 부르면 프레임마다 알아서 따라간다. 여럿을 주면 모두 보이게 물러난다. null이면 그만둔다
      follow(target, o = {}) {
        rig = null;
        if (!target) return;
        camLoad();
        const list = Array.isArray(target) ? [...target] : [target], offset = Vec3.from(o.offset ?? [0, 6, 9]);
        const smooth = num(o.smooth, 0.15), height = num(o.height, 1), lead = num(o.lead, 0), zoom = num(o.zoom, 1.2);
        let at = null, far = 1;
        if (o.fov !== undefined) cam.fov = o.fov;
        const step = (dt) => {
          const on = list.filter(alive);
          if (!on.length) { rig = null; return; }
          const spots = on.map(spot), c = spots.reduce((x, p) => x.add(p)).scale(1 / spots.length);
          if (lead) for (const t of on) { const v = t.velocity; c.x += v.x * lead / on.length; c.z += v.z * lead / on.length; }
          const wide = Math.max(0, ...spots.map((p) => p.distance(c))) * 2, want = Math.max(1, wide * zoom / Math.max(0.1, offset.length()));
          const k = !at || at.distance(c) > 30 ? 1 : decay(dt, smooth);
          at = at ? at.lerp(c, k) : c;
          far += (want - far) * k;
          let dir = offset.scale(far);
          if (o.turn && on.length === 1) {  // 바라보는 쪽 뒤에서
            const f = (on[0] instanceof Character ? wrap(on[0].id) : on[0]).forward, a = Math.atan2(-f.x, -f.z);
            rig.yaw = rig.yaw === undefined ? a / RAD : rig.yaw + turnTo(rig.yaw, a / RAD) * k;
            const y = rig.yaw * RAD;
            dir = new Vec3(dir.x * Math.cos(y) + dir.z * Math.sin(y), dir.y, -dir.x * Math.sin(y) + dir.z * Math.cos(y));
          }
          const look = new Vec3(at.x, at.y + height, at.z), l = dir.length(), u = dir.scale(1 / Math.max(1e-6, l));
          const d = reach(look, u, l, on[0].id, o);
          cam.x = look.x + u.x * d; cam.y = look.y + u.y * d; cam.z = look.z + u.z * d;
          cam.yaw = Math.atan2(u.x, u.z) / RAD;
          cam.pitch = -Math.asin(Math.max(-1, Math.min(1, u.y))) / RAD;
          camDirty = true;
        };
        rig = {owner: cur, step};
      },
      // 지금 보이는 데서 이제부터 정하는 시점으로 부드럽게 넘어간다 (정하는 방법은 무엇이든)
      blend(seconds = 1, ease = 'cubic') {
        camLoad();
        const from = {};
        for (const k of POSE) from[k] = camSent ? seen[k] : cam[k];
        blend = {from, seconds: Math.max(1e-3, num(seconds, 1)), ease: easing(ease), at: 0};
      },
      // 흔들림: 세기(m)와 시간. 점점 잦아든다
      shake(amount = 0.2, seconds = 0.4, speed = 20) {
        if (shakes.length >= 8) shakes.shift();
        shakes.push({amount: num(amount, 0.2), seconds: Math.max(0.01, num(seconds, 0.4)), speed: num(speed, 20), at: 0, phase: shakes.length * 1.7 + time});
      },
    };

    Object.freeze(api);
    return {api, out: camOut};
  };
  const cams = [makeCamera(0)];
  let views = 1;
  const camOut = (dt) => { for (let i = 0; i < views; ++i) cams[i].out(dt); };
  const camera = Object.freeze(Object.defineProperties({
    get views() { return views; },
    // 화면을 1~4개로 나눈다. rows면 둘을 위아래로, rects는 화면마다 [x, y, 너비, 높이] (전체가 1)
    split(count = 1, o = {}) {
      if (!(count >= 1 && count <= 4 && Number.isInteger(count))) throw new Error(`화면은 1~4개: ${count}`);
      const now = n.cameraViews(count, !!o.rows);
      for (let i = views; i < now; ++i) cams[i] = makeCamera(i);  // 첫 화면이 보던 데서 새로 시작한다
      views = now;
      (o.rects ?? []).slice(0, views).forEach((r, i) => { for (let k = 0; k < 4; ++k) b[k] = num(r[k], k < 2 ? 0 : 1); n.cameraView(i, true); });
    },
    // 1~4번 화면의 카메라. 1번은 camera와 같다
    view(i) {
      if (!(i >= 1 && i <= views && Number.isInteger(i))) throw new Error(`없는 화면: ${i} (camera.split으로 먼저 나눈다)`);
      return i === 1 ? camera : cams[i - 1].api;
    },
  }, Object.getOwnPropertyDescriptors(cams[0].api)));

  // 모양 질의. o: {layers: ['적'], ignore: 노드, triggers: true}
  const layerBits = (names) => {
    let bits = 0;
    for (const name of Array.isArray(names) ? names : [names]) {
      const i = n.layer(String(name));
      if (i < 0) throw new Error(`없는 충돌 층: ${name}`);
      bits |= 1 << i;
    }
    return bits >>> 0;
  };
  const three = (at, v) => { const p = Vec3.from(v); b[at] = p.x; b[at + 1] = p.y; b[at + 2] = p.z; };
  const query = (shape, at, size, radius, motion, o, all) => {
    const bits = o.layers === undefined ? 0xffffffff : layerBits(o.layers);
    three(0, at); three(3, size ?? [0, 0, 0]); three(6, o.rotation ?? [0, 0, 0]); three(9, motion ?? [0, 0, 0]); b[12] = radius;
    const count = n.query(shape, bits, o.triggers ? 1 : 0, all ? 1 : 0, o.ignore ? idOf(o.ignore) : 0), hits = [];
    for (let i = 0; i < count; ++i) {
      const r = contacts.subarray(i * 8, i * 8 + 8);
      hits.push({point: new Vec3(r[1], r[2], r[3]), normal: new Vec3(r[4], r[5], r[6]), distance: r[7], id: r[0]});
    }
    return hits.map(({id, ...h}) => ({...h, node: wrap(id)}));
  };
  const nodesOf = (hits) => hits.filter((h) => h.node).map((h) => h.node);
  const half = (size) => (typeof size === 'number' ? new Vec3(size, size, size) : Vec3.from(size)).scale(0.5);
  const RAY = 0, SPHERE = 1, BOX = 2, CAPSULE = 3;

  class Vehicle {
    constructor(id) { this.id = id; }
    get node() { return wrap(this.id); }
    // {throttle: -1~1, steer: -1(왼쪽)~1(오른쪽), brake, handbrake: 0~1}. 다시 부를 때까지 이어진다
    drive(o = {}) {
      b[0] = num(o.throttle, 0); b[1] = num(o.steer, 0); b[2] = num(o.brake, 0); b[3] = num(o.handbrake, 0);
      n.vehicleDrive(this.id);
    }
    // 동작 표의 forward·back·left·right와 jump(손 브레이크)로 몬다
    control(o = {}) {
      const p = num(o.player, 0);
      this.drive({throttle: soft('forward', p) - soft('back', p), steer: soft('right', p) - soft('left', p), handbrake: soft('jump', p)});
    }
    get speed() { n.vehicleState(this.id, -1); return b[0]; }
    get grounded() { return this.wheels.some((w) => w.grounded); }
    get wheels() {
      const out = [], count = n.vehicleState(this.id, -1);
      for (let i = 0; i < count; ++i) {
        n.vehicleState(this.id, i);
        out.push({node: wrap(b[1]), ground: b[2] ? wrap(b[2]) : null, grounded: b[3] === 1, load: b[4], slip: b[5], rate: b[6]});
      }
      return out;
    }
  }
  class RagdollBody {
    constructor(id) { this.id = id; }
    get node() { return wrap(this.id); }
    get active() { return n.ragdollState(this.id, false) !== null; }
    get bones() { return (n.ragdollState(this.id, true) ?? []).map(wrap); }
    get position() { return this.active ? new Vec3(b[0], b[1], b[2]) : this.node.worldPosition; }
    get velocity() { return this.active ? new Vec3(b[3], b[4], b[5]) : new Vec3(); }
    get still() { return this.active && b[6] === 1; }
    // 온몸의 속도를 v만큼 바꾼다 (m/s). 한 뼈만 밀려면 그 뼈 노드의 addImpulse
    push(v) { const d = Vec3.from(v); for (const bone of this.bones) { const w = bone.velocity; bone.velocity = [w.x + d.x, w.y + d.y, w.z + d.z]; } }
    // 애니메이션으로 돌아간다. 캐릭터는 쓰러진 자리로 옮겨진다
    stop(o = {}) { return n.ragdollStop(this.id, num(o.fade, 0.4)); }
  }
  // 천과 밧줄의 점들. 점은 번호이고, 천은 at(가로, 세로)로 번호를 얻는다
  class Soft {
    constructor(id, count, row) { this.id = id; this.count = count; this.columns = row; this.rows = count / row; }
    get node() { return wrap(this.id); }
    at(column, row) {
      if (!(column >= 0 && column < this.columns && row >= 0 && row < this.rows)) throw new Error(`천의 점은 0,0부터 ${this.columns - 1},${this.rows - 1}까지: ${column},${row}`);
      return Math.round(row) * this.columns + Math.round(column);
    }
    point(i) { if (!n.softPoint(this.id, i)) throw new Error(`없는 점: ${i}`); return new Vec3(b[0], b[1], b[2]); }
    velocity(i) { if (!n.softPoint(this.id, i)) throw new Error(`없는 점: ${i}`); return new Vec3(b[3], b[4], b[5]); }
    get end() { return this.point(this.count - 1); }
    // to: 노드(offset은 그 노드 안 자리, 없으면 지금 떨어진 만큼), 월드 자리, 비우면 지금 자리
    pin(i, to, offset) {
      const target = to instanceof Node ? to : null, at = target ? offset : to;
      if (at !== undefined && at !== null) { const p = Vec3.from(at); b[0] = p.x; b[1] = p.y; b[2] = p.z; }
      if (!n.softPin(this.id, i, target ? target.id : 0, at !== undefined && at !== null)) throw new Error(`맬 수 없는 점: ${i}`);
    }
    free(i = -1) { n.softFree(this.id, i); }
    push(v) { const p = Vec3.from(v); b[0] = p.x; b[1] = p.y; b[2] = p.z; n.softPush(this.id); }
  }
  class Joint {
    constructor(id) { this.id = id; }
    get node() { return wrap(this.id); }
    get value() { return n.jointState(this.id) < 0 ? 0 : b[0]; }
    get speed() { return n.jointState(this.id) < 0 ? 0 : b[1]; }
    get force() { return n.jointState(this.id) < 0 ? 0 : b[2]; }
    get broken() { return n.jointState(this.id) !== 0; }
    motor(speed, force) { n.jointSet(this.id, 0, speed, num(force, 1000)); }
    limit(min, max) { n.jointSet(this.id, 1, min, max); }
    free() { n.jointSet(this.id, 1, 1, 0); }
    spring(stiffness, damping = 5) { n.jointSet(this.id, 2, stiffness, damping); }
    rest(length) { n.jointSet(this.id, 3, length, 0); }
    break() { n.jointSet(this.id, 4, 0, 0); }
    remove() { n.joint(this.id, null); }
  }
  const JOINT_KEYS = {type: 'type', axis: 'axis', anchor: 'anchor', toAnchor: 'to_anchor', min: 'min', max: 'max', twist: 'twist', motor: 'motor', force: 'motor_force',
    hold: 'hold', rest: 'rest', stiffness: 'stiffness', damping: 'damping', breakForce: 'break_force', collide: 'collide'};

  const physics = Object.freeze({
    // node를 target에 잇는다. target이 null이면 월드. 노드 하나에 관절 하나
    join(node, target, o = {}) {
      const comp = {to: target ? '#' + target.id : ''};
      for (const k of Object.keys(o)) {
        if (!JOINT_KEYS[k]) throw new Error('모르는 관절 값: ' + k);
        if (o[k] !== undefined) comp[JOINT_KEYS[k]] = k.toLowerCase().endsWith('anchor') || k === 'axis' ? Vec3.from(o[k]).toArray() : o[k];
      }
      comp.limited = o.min !== undefined || o.max !== undefined;
      const r = n.joint(node.id, JSON.stringify(comp));
      if (r !== true) throw new Error('관절을 만들지 못함: ' + (r || '이을 몸체가 없다 (둘 가운데 하나는 움직이는 몸체)'));
      return new Joint(node.id);
    },
    raycastAll: (from, dir, distance = 1000, o = {}) => query(RAY, from, null, 0, Vec3.from(dir).normalize().scale(distance), o, true),
    overlapSphere: (center, radius, o = {}) => nodesOf(query(SPHERE, center, null, radius, null, o, true)),
    overlapBox: (center, size, o = {}) => nodesOf(query(BOX, center, half(size), 0, null, o, true)),
    overlapCapsule: (a, z, radius, o = {}) => nodesOf(query(CAPSULE, a, z, radius, null, o, true)),
    sweepSphere: (center, radius, motion, o = {}) => query(SPHERE, center, null, radius, motion, o, false)[0] ?? null,
    sweepBox: (center, size, motion, o = {}) => query(BOX, center, half(size), 0, motion, o, false)[0] ?? null,
    sweepCapsule: (a, z, radius, motion, o = {}) => query(CAPSULE, a, z, radius, motion, o, false)[0] ?? null,
    raycast(from, dir, distance = 1000, ignore = null) {
      if (ignore && !(ignore instanceof Node)) return query(RAY, from, null, 0, Vec3.from(dir).normalize().scale(distance), ignore, false)[0] ?? null;
      put(from);
      const x = b[0], y = b[1], z = b[2];
      put(dir);
      b[3] = b[0]; b[4] = b[1]; b[5] = b[2]; b[0] = x; b[1] = y; b[2] = z;
      if (!n.raycast(distance, ignore ? ignore.id : 0)) return null;
      const id = b[7];
      return {point: new Vec3(b[0], b[1], b[2]), normal: new Vec3(b[3], b[4], b[5]), distance: b[6], node: wrap(id)};
    },
  });

  const call = (name, args = {}) => JSON.parse(n.command(name, JSON.stringify(args)));
  const idOf = (v) => (v instanceof Node ? v.id : v);
  const audio = Object.freeze({
    play: (node) => { call('audio.play', {ids: [idOf(node)]}); },
    stop: (node) => { call('audio.stop', node ? {ids: [idOf(node)]} : {all: true}); },
  });

  const shown = new Map();  // 바뀐 값만 보낸다
  const uiHandlers = new Map();
  const ui = Object.freeze({
    set(key, value) {
      const t = JSON.stringify(value) ?? 'null';
      if (shown.get(key) === t) return;
      shown.set(key, t);
      n.command('ui.state.set', `{"key":${JSON.stringify(String(key))},"value":${t}}`);
    },
    get(key) {  // 화면이나 명령이 바꿨을 수 있다: 읽은 값을 기억해야 다음 set이 빠지지 않는다
      const v = call('ui.state.get', {key}).value;
      shown.set(key, JSON.stringify(v) ?? 'null');
      return v;
    },
    show: (name, visible = true) => { call('ui.screen.show', {name, visible}); },
    // 화면이 prism.call('script.event', {name, data})로 보낸 일
    on(name, fn) {
      if (!uiHandlers.has(name)) uiHandlers.set(name, []);
      uiHandlers.get(name).push({owner: cur, fn});
    },
  });

  let time = 0, frameDt = 1 / 60;
  const game = Object.freeze({
    get time() { return time; },
    get dt() { return frameDt; },
    restart: (sceneName = '') => { n.restart(String(sceneName)); },
    call,
  });

  // ---- 스크립트 차례
  class Script {
    constructor() { this.node = making.node; this.values = making.values; }
  }
  let making = {node: null, values: {}};
  let cur = null;           // 지금 도는 스크립트 (오류의 주인)
  let list = [];            // {node id, file, self, dead, seen}
  const byNode = new Map(); // id → 그 노드의 스크립트
  let timers = [];

  const text = (v) => {
    if (typeof v === 'string') return v;
    if (v instanceof Error) return `${v.name}: ${v.message}`;
    try { return JSON.stringify(v) ?? String(v); } catch { return String(v); }
  };
  const failed = (s, e) => {
    const stack = e instanceof Error && typeof e.stack === 'string' ? e.stack : '';
    const at = stack.split('\n').map((l) => /\(?([^\s()]+?:\d+)(?::\d+)?\)?$/.exec(l.trim())?.[1]).find((l) => l && !l.startsWith('prism:') && !l.startsWith('<'));
    const message = `${at ?? s?.file ?? '스크립트'}: ${text(e)}`;
    if (s) {  // 프레임마다 나는 같은 오류는 한 번만
      if (s.seen.has(message)) return;
      if (s.seen.size < 50) s.seen.add(message);
    }
    n.error(s ? s.id : 0, message);
  };
  const run = (s, fn, x, y) => {
    const before = cur;
    cur = s;
    try {
      const r = fn.call(s?.self, x, y);
      if (r !== undefined && r !== null && typeof r.then === 'function') r.then(undefined, (e) => failed(s, e));
    } catch (e) {
      failed(s, e);
    }
    cur = before;
  };
  const make = (rows) => {
    const born = [];
    for (const [id, file, json] of rows) {
      const s = {id, file, self: null, dead: false, paused: false, seen: new Set()};
      const before = cur;
      cur = s;
      try {
        const m = n.load(file);
        const cls = m.default;
        if (typeof cls !== 'function' || !(cls.prototype instanceof Script)) throw new Error('export default class … extends Script 가 있어야 한다');
        const base = m.values && typeof m.values === 'object' ? JSON.parse(JSON.stringify(m.values)) : {};
        making = {node: wrap(id), values: Object.assign(base, JSON.parse(json))};
        s.self = new cls();
        list.push(s);
        if (!byNode.has(id)) byNode.set(id, []);
        byNode.get(id).push(s);
        born.push(s);
      } catch (e) {
        failed(s, e);
      }
      cur = before;
    }
    for (const s of born) if (!s.dead && typeof s.self.start === 'function') run(s, s.self.start);
  };
  const adopt = (id) => { const rows = n.scripts(id); if (rows.length) make(rows); };
  const drop = (s) => {
    if (s.dead) return;
    s.dead = true;
    if (typeof s.self.stop === 'function') run(s, s.self.stop);
  };
  const sweep = () => {
    if (list.some((s) => s.dead)) list = list.filter((s) => !s.dead);
    if (timers.some((t) => t.owner?.dead)) timers = timers.filter((t) => !t.owner?.dead);
  };
  const remove = (id) => {
    const ids = [];
    const walk = (i) => { ids.push(i); for (const c of n.children(i)) walk(c); };
    if (n.node(id) === null) return;
    walk(id);
    for (const i of ids) for (const s of byNode.get(i) ?? []) drop(s);
    n.destroy(id);
    for (const i of ids) { unlink(i); chars.delete(i); pooled.get(i)?.forget(i); pooled.delete(i); byNode.delete(i); nodes.delete(i); lives.delete(i); animators.delete(i); faces.delete(i); }
  };

  // ---- 온라인 (여럿이 하는 게임)
  // 방장의 컴퓨터가 게임을 정한다. 방장은 나누는 노드의 자리와 값을 초마다 20번 보내고(바뀐 것만), 손님은 조금 늦춰 부드럽게 잇는다.
  // 내 캐릭터는 net.control로 바로 움직이고, 방장이 같은 입력으로 낸 결과와 다르면 그 자리로 돌아가 뒤의 입력을 다시 밟는다.
  // 손님이 보낸 것은 믿지 않는다: 자기 노드의 입력만 받고, 모양과 양을 맞춘다.
  const EVERY = 3, BATCH = 1000, HOST = 2, GUEST = 3;
  const NOWHERE = ['off', 'opening', 'host', 'guest'];
  const made = new Set();       // 게임 중에 만든 노드: 다른 컴퓨터에는 같은 번호가 없다
  const synced = new Map();     // 열쇠(씬 노드는 노드 번호, 만든 것은 음수) → NetNode
  const netOf = new Map();      // 노드 번호 → NetNode
  const controls = new Map();   // 열쇠 → 조종
  const removed = new Set();    // 없앤 씬 노드의 열쇠. 나중에 온 손님도 없앤다
  const netHandlers = new Map(), hears = {join: [], leave: [], end: []};
  let role = 0, me = 0, room = '', crew = [0], pending = null, nextKey = -1, tick = 0, replaying = false;
  let leads = [], low = 0, late = 0.1, shownAt = -Infinity, newest = 0;  // 손님: 도착이 늦은 정도, 늦춰 보는 시간, 지금 보이는 방장의 시각

  class NetNode {
    constructor(key, node, player, values, template) {
      Object.defineProperties(this, {key: {value: key}, template: {value: template}, wire: {value: {last: null, text: '{}', buf: [], idle: true}}});
      this.node = node;
      this.player = player;
      this.values = values;
      this.velocity = new Vec3();
      Object.freeze(this);
    }
    get mine() { return this.player === me; }
  }
  const link = (key, id, player, values, template) => {
    const v = new NetNode(key, wrap(id), player, values, template);
    synced.set(key, v);
    netOf.set(id, v);
    if (role === GUEST) n.puppet(id, 1);
    return v;
  };
  const unlink = (id) => {
    const v = netOf.get(id);
    made.delete(id);
    if (!v) return;
    netOf.delete(id);
    synced.delete(v.key);
    controls.delete(v.key);
    if (v.key > 0) removed.add(v.key);
    if (role === HOST) tell(-1, ['-', v.key]);
  };
  const tell = (to, m) => { if (role === HOST || role === GUEST) n.netSend(to, JSON.stringify(m)); };
  const plain = (v) => JSON.parse(JSON.stringify(v ?? {}));
  const fill = (to, from) => {
    for (const k of Object.keys(to)) if (!Object.hasOwn(from, k)) delete to[k];
    for (const k of Object.keys(from)) if (k !== '__proto__') to[k] = from[k];
  };
  const hear = (what, v) => { for (const h of hears[what].slice()) if (!h.owner?.dead) run(h.owner, h.fn, v); };
  const ask = (owner, fn, x, y, z) => {
    const before = cur;
    cur = owner;
    try { return fn.call(owner?.self, x, y, z); } catch (e) { failed(owner, e); } finally { cur = before; }
  };
  const enter = (code, count) => new Promise((done, fail) => {
    const why = n.netOpen(code, count);
    if (why !== null) return fail(new Error(why));
    pending = {done, fail, owner: cur};
    role = 1;
  });
  const net = Object.freeze({
    get state() { return NOWHERE[role]; },
    get online() { return role >= HOST; },
    // 게임을 정하는 쪽인가. 혼자 할 때도 참이라 같은 스크립트로 혼자와 여럿을 같이 만든다
    get isHost() { return role !== GUEST; },
    get me() { return me; },
    get room() { return room; },
    get players() { return crew.slice(); },
    get delay() { return role === GUEST ? late : 0; },
    get replaying() { return replaying; },
    host: (o = {}) => enter(null, num(o.players, 8)),
    join: (code) => enter(String(code).trim().toUpperCase(), 0),
    leave() { if (role) { n.netClose(); netEnd('나감'); } },
    onJoin: (fn) => { hears.join.push({owner: cur, fn}); },
    onLeave: (fn) => { hears.leave.push({owner: cur, fn}); },
    onEnd: (fn) => { hears.end.push({owner: cur, fn}); },
    on(name, fn) {
      if (!netHandlers.has(name)) netHandlers.set(name, []);
      netHandlers.get(name).push({owner: cur, fn});
    },
    // 방장은 to(기본은 모두)에게, 손님은 방장에게
    send(name, data = null, o = {}) {
      if (role < HOST) return;
      const m = JSON.stringify(['e', String(name), data]);
      if (m.length > 60000) throw new Error('한 번에 보내기에는 너무 크다 (6만 글자까지): ' + name);
      n.netSend(role === GUEST ? 0 : num(o.to, -1), m);
    },
    of: (node) => netOf.get(node.id) ?? null,
    // 씬에 있던 노드를 나눈다. 모든 컴퓨터의 스크립트가 start에서 부른다
    sync(node, values = {}) {
      const had = netOf.get(node.id);
      if (had) return had;
      for (let i = node.id; i; i = n.parent(i)) if (made.has(i)) throw new Error('게임 중에 만든 노드는 net.spawn으로 만들어야 나눌 수 있다: ' + node.name);
      return link(node.id, node.id, null, plain(values), 0);
    },
    // 방장만: 씬에 있는 노드를 본떠 모든 컴퓨터에 만든다
    spawn(template, o = {}) {
      if (role === GUEST) throw new Error('net.spawn은 방장만 부른다 (if (net.isHost))');
      for (let i = template.id; i; i = n.parent(i)) if (made.has(i)) throw new Error('본은 씬에 처음부터 있던 노드여야 한다: ' + template.name);
      const v = born(nextKey--, template.id, num(o.player, null), plain(o.values), o.at, o.rotation);
      return v;
    },
    // 입력으로 움직이는 노드: 주인의 컴퓨터는 바로 움직이고 방장은 받은 입력으로 움직인다. 모든 컴퓨터에서 부른다
    control(node, o) {
      const v = netOf.get(node.id);
      if (!v) throw new Error('먼저 net.spawn이나 net.sync로 나눈다: ' + node.name);
      if (typeof o?.input !== 'function' || typeof o.step !== 'function') throw new Error('net.control에는 input()과 step(input, dt, state)가 있어야 한다');
      controls.set(v.key, {net: v, id: node.id, owner: cur, input: o.input, step: o.step, state: plain(o.state), shape: undefined,
        seq: 0, past: [], out: [], queue: [], want: 2, wait: true, dry: 0, calm: 0, credit: 30, done: 0, told: 0, fixes: 0});
      n.puppet(node.id, 1);
    },
    // 손님: 방장과 어긋나 되돌린 수 (검사와 디버그)
    corrections: (node) => controls.get(netOf.get(node.id)?.key)?.fixes ?? 0,
  });
  const born = (key, template, player, values, at, rotation) => {
    if (at !== undefined && at !== null) put(at);
    const id = n.spawn(template, at !== undefined && at !== null ? 1 : 0);
    if (!id) gone(template);
    made.add(id);
    const v = link(key, id, player, values, template);
    if (rotation) v.node.rotation = rotation;
    if (role === HOST) { tell(-1, ['+', key, template, player, values, pose(id)]); v.wire.text = JSON.stringify(values); }
    adopt(id);
    return v;
  };

  // 자리는 mm, 각도는 0.01도까지 (부모 기준)
  const pose = (id) => {
    n.get(id, POSITION);
    const x = Math.round(b[0] * 1000), y = Math.round(b[1] * 1000), z = Math.round(b[2] * 1000);
    n.get(id, ROTATION);
    return [x, y, z, Math.round(b[0] * 100), Math.round(b[1] * 100), Math.round(b[2] * 100)];
  };
  const place = (id, p) => {
    b[0] = p[0] / 1000; b[1] = p[1] / 1000; b[2] = p[2] / 1000;
    n.set(id, POSITION);
    b[0] = p[3] / 100; b[1] = p[4] / 100; b[2] = p[5] / 100;
    n.set(id, ROTATION);
  };
  const sendRows = (to, rows, vals) => {
    for (let i = 0; i === 0 || i < rows.length; i += BATCH * 7) tell(to, ['s', tick, rows.slice(i, i + BATCH * 7), i === 0 ? vals : []]);
  };
  const snapshot = () => {
    const rows = [], vals = [];
    for (const v of synced.values()) {
      const w = v.wire, p = pose(v.node.id), l = w.last;
      if (!l || p[0] !== l[0] || p[1] !== l[1] || p[2] !== l[2] || p[3] !== l[3] || p[4] !== l[4] || p[5] !== l[5]) {
        w.last = p;
        rows.push(v.key, p[0], p[1], p[2], p[3], p[4], p[5]);
      }
      const t = JSON.stringify(v.values);
      if (t !== w.text) { w.text = t; vals.push([v.key, v.values]); }
    }
    sendRows(-1, rows, vals);
    for (const c of controls.values())
      if (c.net.player && c.done !== c.told) { c.told = c.done; tell(c.net.player, ['c', c.net.key, c.done, stateOf(c)]); }
  };
  // 새로 온 손님에게: 없앤 것, 만든 것, 마지막으로 보낸 자리와 값
  const welcome = (to) => {
    tell(to, ['f', [...removed]]);
    const rows = [], vals = [];
    for (const v of synced.values()) {
      const l = v.wire.last ?? (v.key < 0 ? pose(v.node.id) : null);
      if (v.key < 0) tell(to, ['+', v.key, v.template, v.player, JSON.parse(v.wire.text), l]);
      else if (v.wire.text !== '{}') vals.push([v.key, JSON.parse(v.wire.text)]);
      if (l) rows.push(v.key, ...l);
    }
    sendRows(to, rows, vals);
    tell(to, ['ok']);
  };

  // ---- 조종과 예측
  const chars = new Set();  // 캐릭터를 만든 노드
  const stateOf = (c) => {
    const s = [];
    if (chars.has(c.id)) { s.push(n.characterState(c.id)); for (let i = 0; i < 6; ++i) s.push(b[i]); }
    else { n.get(c.id, POSITION); s.push(b[0], b[1], b[2]); }
    n.get(c.id, ROTATION);
    s.push(b[0], b[1], b[2]);
    return [s, plain(c.state)];
  };
  const restore = (c, [s, state]) => {
    let i = 0;
    if (chars.has(c.id)) { for (; i < 6; ++i) b[i] = s[i + 1]; n.characterRestore(c.id, s[0]); i = 7; }
    else { for (; i < 3; ++i) b[i] = s[i]; n.set(c.id, POSITION); }
    b[0] = s[i]; b[1] = s[i + 1]; b[2] = s[i + 2];
    n.set(c.id, ROTATION);
    fill(c.state, state);
  };
  const close = (x, y) => {
    if (typeof x === 'number' && typeof y === 'number') return Math.abs(x - y) < 2e-3;
    if (x && y && typeof x === 'object' && typeof y === 'object') {
      const k = Object.keys(x);
      return k.length === Object.keys(y).length && k.every((i) => close(x[i], y[i]));
    }
    return x === y;
  };
  // 받은 입력을 내 입력과 같은 모양으로: 모르는 것은 버리고 빠진 것은 0
  const fit = (want, got) => {
    if (typeof want === 'number') return num(got, 0);
    if (typeof want === 'boolean') return got === true;
    if (typeof want === 'string') return typeof got === 'string' ? got.slice(0, 64) : '';
    if (Array.isArray(want)) return want.map((w, i) => fit(w, Array.isArray(got) ? got[i] : undefined));
    if (want && typeof want === 'object') {
      const o = {};
      for (const k of Object.keys(want)) o[k] = fit(want[k], got && typeof got === 'object' && Object.hasOwn(got, k) ? got[k] : undefined);
      return o;
    }
    return null;
  };
  const advance = (c, i, dt, again) => {
    const isChar = chars.has(c.id);
    if (isChar) n.characterMove(c.id, 0, 0);  // 지난 입력이 남지 않게: 결과는 상태와 입력만으로 정해진다
    ask(c.owner, c.step, i, dt, c.state);
    if (isChar) n.characterStep(c.id, dt, again ? 1 : 0);
  };
  const netFixed = (dt) => {
    ++tick;
    for (const c of [...controls.values()]) {
      if (c.owner?.dead || c.owner?.paused || !controls.has(c.net.key)) continue;
      if (n.node(c.id) === null) { unlink(c.id); continue; }  // 명령이나 부모가 없앴다
      if (c.net.player === me || c.net.player === null && role !== GUEST) {
        const raw = ask(c.owner, c.input) ?? {}, i = fit(raw, raw);
        advance(c, i, dt, false);
        if (role !== GUEST || !controls.has(c.net.key)) continue;
        c.out.push(i);
        c.past.push({seq: ++c.seq, i, state: stateOf(c)});
        if (c.past.length > 180) c.past.shift();
        if (c.out.length >= 2) { tell(0, ['i', c.net.key, c.seq - c.out.length + 1, c.out]); c.out = []; }
      } else if (role === HOST) {
        c.credit = Math.min(30, c.credit + 1);
        // 도착이 들쭉날쭉한 만큼 모았다가 쓴다. 비면 조금 더 모으고, 한참 괜찮으면 줄인다
        if (!c.queue.length) { ++c.dry; c.wait = true; continue; }
        if (c.dry) { if (c.done) c.want = Math.min(24, c.want + c.dry); c.dry = c.calm = 0; }
        if (c.wait && c.queue.length < c.want) continue;
        c.wait = false;
        if (++c.calm > 600) { c.calm = 480; c.want = Math.max(2, c.want - 1); }
        const extra = c.queue.length - c.want;  // 밀렸으면 조금 빨리 따라잡는다
        for (let k = extra > 20 || extra > 2 && tick % 5 === 0 ? 2 : 1; k > 0 && c.queue.length && c.credit > 0; --k) {
          const q = c.queue.shift();
          --c.credit;
          advance(c, q.i, dt, false);
          c.done = q.seq;
        }
      }
    }
    if (role === HOST && tick % EVERY === 0 && crew.length > 1) snapshot();
  };
  // 방장이 seq까지 밟은 결과. 그때 내 것과 다르면 거기로 돌아가 뒤의 입력을 다시 밟는다
  const reconcile = (c, seq, state) => {
    const at = c.past.findIndex((p) => p.seq === seq);
    const same = at >= 0 && close(c.past[at].state, state);
    c.past = c.past.filter((p) => p.seq > seq);
    if (same) return;
    ++c.fixes;
    restore(c, state);
    replaying = true;
    for (const p of c.past) { advance(c, p.i, 1 / 60, true); p.state = stateOf(c); }
    replaying = false;
  };

  // ---- 받기
  const fromGuest = (from, m) => {
    if (m[0] === 'e') return heard(m, from);
    if (m[0] !== 'i') return;
    const c = controls.get(m[1]);
    if (!c || c.net.player !== from || !Array.isArray(m[3]) || !Number.isInteger(m[2])) return;
    if (c.shape === undefined) c.shape = ask(c.owner, c.input) ?? {};
    let seq = m[2];
    for (const i of m[3].slice(0, 8)) {
      const last = c.queue.length ? c.queue[c.queue.length - 1].seq : c.done;
      if (seq > last && c.queue.length < 120) c.queue.push({seq, i: fit(c.shape, i)});
      ++seq;
    }
  };
  const heard = (m, from) => {
    for (const h of netHandlers.get(m[1]) ?? []) if (!h.owner?.dead) run(h.owner, h.fn, m[2], from);
  };
  const sample = (v, t, p) => {
    const buf = v.wire.buf, last = buf[buf.length - 1];
    if (last && last.t < t - EVERY / 60 * 1.5) buf.push({t: t - EVERY / 60, p: last.p});  // 그동안은 가만히 있었다
    buf.push({t, p});
    v.wire.idle = false;
  };
  const fromHost = (m) => {
    switch (m[0]) {
      case 'e': return heard(m, 0);
      case 's': {
        const t = m[1] / 60, rows = m[2];
        newest = Math.max(newest, t);
        leads.push(time - t);
        if (leads.length > 200) leads.shift();  // 10초
        low = Math.min(...leads);
        late = Math.min(0.5, Math.max(0.1, Math.max(...leads) - low + EVERY / 60 + 0.02));
        for (let i = 0; i + 6 < rows.length; i += 7) {
          const v = synced.get(rows[i]);
          if (v && !(controls.has(v.key) && v.mine)) sample(v, t, rows.slice(i + 1, i + 7));
        }
        for (const [key, values] of m[3]) { const v = synced.get(key); if (v) fill(v.values, values); }
        return;
      }
      case '+': {
        if (synced.has(m[1])) return;
        const v = born(m[1], m[2], m[3], m[4], [0, -1e4, 0]);
        if (v.node.exists) place(v.node.id, m[5]);
        v.wire.buf.push({t: newest, p: m[5]});
        return;
      }
      case '-': { const v = synced.get(m[1]); if (v) remove(v.node.id); return; }
      case 'f': for (const key of m[1]) { const v = synced.get(key); if (v) remove(v.node.id); } return;
      case 'c': { const c = controls.get(m[1]); if (c && c.net.mine) reconcile(c, m[2], m[3]); return; }
      case 'ok': { const p = pending; pending = null; if (p) settle(p.owner, p.done); return; }
    }
  };
  const netEnd = (why) => {
    const was = role, p = pending;
    role = 0; room = ''; pending = null; me = 0; crew = [0];
    if (was === GUEST) {
      for (const v of [...synced.values()]) {
        if (v.key < 0) remove(v.node.id);
        else { v.wire.buf = []; v.wire.idle = true; if (!controls.has(v.key)) n.puppet(v.node.id, 0); }
      }
    }
    for (const c of controls.values()) { c.past = []; c.out = []; c.queue = []; }
    if (p) { if (!p.owner?.dead) p.fail(new Error(why)); }
    else if (was >= HOST) hear('end', why);
  };
  const netTick = (dt) => {
    if (!role) return;
    for (let m; role && (m = n.netReceive(time));) {
      const [event, from, text] = m;
      if (event === 1) {
        room = text;
        me = from;
        crew = [me];
        role = me === 0 ? HOST : GUEST;
        if (role === HOST) {
          for (const v of synced.values()) { v.wire.last = null; v.wire.text = v.key < 0 ? JSON.stringify(v.values) : '{}'; }
          const p = pending;
          pending = null;
          if (p) settle(p.owner, () => p.done(room));
        } else {
          leads = []; late = 0.1; shownAt = -Infinity; newest = 0;
          for (const v of [...synced.values()]) if (v.key < 0) remove(v.node.id); else { v.wire.buf = []; n.puppet(v.node.id, 1); }
        }
      } else if (event === 2) {
        crew = [...crew, from].sort((x, y) => x - y);
        if (role === HOST) welcome(from);
        hear('join', from);
      } else if (event === 3) {
        crew = crew.filter((p) => p !== from);
        hear('leave', from);
      } else if (event === 5) {
        netEnd(text);
      } else {
        let data;
        try { data = JSON.parse(text); } catch { continue; }
        if (!Array.isArray(data)) continue;
        if (role === HOST) fromGuest(from, data); else if (from === 0) fromHost(data);
      }
    }
    if (role === GUEST && leads.length) glide(dt);
  };

  // ---- 손님: 두 자리 사이를 잇기
  const glide = (dt) => {
    const want = time - low - late, off = want - shownAt;
    // 시계는 튀지 않게 조금씩 맞춘다. 온 것보다 앞서지 않는다
    shownAt = Math.abs(off) > 1 ? want : shownAt + dt + Math.min(dt * 0.15, Math.max(-dt * 0.15, off - dt));
    if (shownAt > newest) shownAt = newest;
    for (const v of synced.values()) {
      const w = v.wire, buf = w.buf;
      if (w.idle || !buf.length) continue;
      while (buf.length > 1 && buf[1].t <= shownAt) buf.shift();
      const from = buf[0], to = buf[1];
      if (!to) {
        place(v.node.id, from.p);
        Vec3.prototype.set.call(v.velocity, 0, 0, 0);
        w.idle = true;
        continue;
      }
      const span = to.t - from.t, dx = to.p[0] - from.p[0], dy = to.p[1] - from.p[1], dz = to.p[2] - from.p[2];
      const jump = dx * dx + dy * dy + dz * dz > 1e8;  // 한 번에 10 m 넘게는 순간 이동이다
      const f = jump || span <= 0 ? 0 : Math.min(1, Math.max(0, (shownAt - from.t) / span));
      const k = jump || span <= 0 ? 0 : 0.001 / span;
      Vec3.prototype.set.call(v.velocity, dx * k, dy * k, dz * k);
      place(v.node.id, [from.p[0] + dx * f, from.p[1] + dy * f, from.p[2] + dz * f, ...turn(from.p, to.p, f)]);
    }
  };
  // 두 회전 사이 (0.01도 정수 셋씩). 좌우로만 돌면 그 각도만, 아니면 쿼터니언으로
  const turn = (p, q, f) => {
    if (p[3] === q[3] && p[5] === q[5]) {
      let d = (q[4] - p[4]) % 36000;
      if (d > 18000) d -= 36000; else if (d < -18000) d += 36000;
      return [p[3], p[4] + d * f, p[5]];
    }
    const u = quat(p), v = quat(q);
    let dot = u[0] * v[0] + u[1] * v[1] + u[2] * v[2] + u[3] * v[3];
    const flip = dot < 0 ? -1 : 1;
    dot = Math.min(1, Math.abs(dot));
    const angle = Math.acos(dot), s = Math.sin(angle);
    const g = s < 1e-5 ? 1 - f : Math.sin((1 - f) * angle) / s, h = (s < 1e-5 ? f : Math.sin(f * angle) / s) * flip;
    const x = u[0] * g + v[0] * h, y = u[1] * g + v[1] * h, z = u[2] * g + v[2] * h, w = u[3] * g + v[3] * h;
    const down = 2 * (x * z - w * y);  // R의 셋째 줄 첫 칸
    return [Math.atan2(2 * (y * z + w * x), 1 - 2 * (x * x + y * y)) / RAD * 100, Math.asin(Math.min(1, Math.max(-1, -down))) / RAD * 100,
      Math.atan2(2 * (x * y + w * z), 1 - 2 * (y * y + z * z)) / RAD * 100];
  };
  const quat = (p) => {  // R = Rz·Ry·Rx
    const h = RAD / 200, cx = Math.cos(p[3] * h), sx = Math.sin(p[3] * h), cy = Math.cos(p[4] * h), sy = Math.sin(p[4] * h), cz = Math.cos(p[5] * h), sz = Math.sin(p[5] * h);
    return [sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz, cx * cy * cz + sx * sy * sz];
  };

  const timer = (seconds, fn, every) => {
    const t = {at: time + Math.max(0, num(seconds, 0)), fn, every, owner: cur};
    timers.push(t);
    return () => { t.fn = null; };
  };
  const G = {
    Script, Vec3, scene, input, camera, physics, audio, ui, game, save, tween, nav, bt, machine, net,
    wait: (seconds) => new Promise((done) => timer(seconds, done, 0)),
    after: (seconds, fn) => timer(seconds, fn, 0),
    every: (seconds, fn) => timer(seconds, fn, Math.max(1 / 60, num(seconds, 1))),
    console: Object.freeze({
      log: (...a) => n.log(1, cur?.id ?? 0, a.map(text).join(' ')),
      info: (...a) => n.log(1, cur?.id ?? 0, a.map(text).join(' ')),
      warn: (...a) => n.log(2, cur?.id ?? 0, a.map(text).join(' ')),
      error: (...a) => n.log(3, cur?.id ?? 0, a.map(text).join(' ')),
    }),
  };
  for (const k of Object.keys(G)) Object.defineProperty(globalThis, k, {value: G[k], enumerable: true});

  // 닿은 노드나 그 위 노드에 붙은 스크립트가 받는다
  const touched = (id, other, info, begin) => {
    for (let i = id; i; i = n.parent(i))
      for (const s of byNode.get(i) ?? []) {
        const fn = begin ? s.self.onContact : s.self.onContactEnd;
        if (!s.dead && !s.paused && typeof fn === 'function') run(s, fn, other, info);
      }
  };

  return {
    start() {
      try {  // 지난번에 바꾼 키
        for (const [name, keys] of Object.entries(settings.get('input', {}))) if (n.action(name) >= 0) bindKeys(name, keys);
      } catch (e) { failed(null, e); }
      padSeen = n.pads();
      make(n.scripts(0));
      sweep();
      return list.length;
    },
    fixed(dt) {
      for (let i = 0, l = list; i < l.length; ++i) if (!l[i].dead && !l[i].paused && typeof l[i].self.fixedUpdate === 'function') run(l[i], l[i].self.fixedUpdate, dt);
      netFixed(dt);
      sweep();
    },
    contacts(count) {
      for (let i = 0; i < count; ++i) {
        const k = i * 11, a = contacts[k], z = contacts[k + 1], begin = contacts[k + 10] === 1;
        const point = new Vec3(contacts[k + 2], contacts[k + 3], contacts[k + 4]);
        const normal = new Vec3(contacts[k + 5], contacts[k + 6], contacts[k + 7]);
        const speed = contacts[k + 8], trigger = contacts[k + 9] === 1;
        if (a) touched(a, wrap(z), {point, normal, speed, trigger}, begin);
        if (z) touched(z, wrap(a), {point, normal: normal.scale(-1), speed, trigger}, begin);
      }
      sweep();
    },
    // 클립 사건: 애니메이터 노드와 그 위 노드에 붙은 스크립트의 onAnimation이 받는다
    animation(id, name, clip, layer) {
      for (let i = id; i; i = n.parent(i))
        for (const s of byNode.get(i) ?? []) if (!s.dead && !s.paused && typeof s.self.onAnimation === 'function') run(s, s.self.onAnimation, name, {clip, layer});
      sweep();
    },
    update(dt) {
      time += dt;
      frameDt = dt;
      padWatch();
      listen();
      netTick(dt);
      if (timers.length) {
        for (const t of timers.slice()) {
          if (!t.fn || t.at > time || t.owner?.dead) continue;
          const fn = t.fn;
          if (t.every) t.at = Math.max(t.at + t.every, time); else t.fn = null;
          run(t.owner, fn);
          cur = t.owner;  // await wait() 뒤의 줄도 그 스크립트의 것으로 돈다
          n.jobs();
          cur = null;
        }
        timers = timers.filter((t) => t.fn);
      }
      tweenTick(dt);
      navTick();
      if (machines.length) {
        for (const m of machines.slice()) if (m.on && !m.owner?.dead && !m.owner?.paused) run(m.owner, stepMachine, m, dt);
        if (machines.some((m) => !m.on || m.owner?.dead)) machines = machines.filter((m) => m.on && !m.owner?.dead);
      }
      for (let i = 0, l = list; i < l.length; ++i) if (!l[i].dead && !l[i].paused && typeof l[i].self.update === 'function') run(l[i], l[i].self.update, dt);
      camOut(dt);
      saveTick();
      sweep();
    },
    event(name, data) {
      for (const h of uiHandlers.get(name) ?? []) if (!h.owner?.dead) run(h.owner, h.fn, JSON.parse(data));
    },
    stop() {
      for (const s of list) drop(s);
      if (role) n.netClose();
      slot.flush();
      settings.flush();
    },
    // 시간 한도에 걸려 끊긴 뒤: 돌던 스크립트를 끈다
    interrupted() {
      const s = cur;
      cur = null;
      if (s) s.dead = true;
      sweep();
      n.error(s ? s.id : 0, `${s ? s.file : '스크립트'}: 너무 오래 돌아(끝나지 않는 반복?) 껐다`);
    },
    rejected(e) { failed(cur, e); },
  };
})
