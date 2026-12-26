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
      adopt(id);
      return wrap(id);
    }
    destroy() { remove(this.id); }
    get animator() {  // 이 노드나 그 아래의 애니메이터. 없으면 null
      let a = animators.get(this.id);
      if (!a && n.animClip(this.id, '') !== -2) animators.set(this.id, a = new Animator(this.id));
      return a ?? null;
    }
    character(options) { return new Character(this.id, options ?? {}); }
    script(cls) {
      for (const s of byNode.get(this.id) ?? []) if (!cls || (typeof cls === 'string' ? s.file === cls : s.self instanceof cls)) return s.self;
      return null;
    }
    get(component) { return call('scene.node', {id: this.id}).components[component] ?? null; }
    set(component, values) {
      for (const k of Object.keys(values)) call('scene.set', {ids: [this.id], component, key: k, value: values[k]});
    }
    toString() { return `Node(${this.id})`; }
  }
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
    constructor(id) { this.id = id; this.known = new Map(); Object.freeze(this); }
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
    }
    get feet() { n.characterState(this.id); return new Vec3(b[0], b[1], b[2]); }
    get velocity() { n.characterState(this.id); return new Vec3(b[3], b[4], b[5]); }
    get grounded() { return n.characterState(this.id) === 1; }
    move(vx, vz) { n.characterMove(this.id, vx, vz); }
    jump(speed = 5) { n.characterJump(this.id, speed); }
    teleport(x, y, z) { put(x, y, z); n.characterTeleport(this.id); }
    // 동작 표의 left·right·forward·back·run·jump로 카메라 기준으로 걷는다. 방향(도)을 돌려주고, 안 움직이면 null
    walk(o = {}) {
      let x = soft('right') - soft('left'), z = soft('back') - soft('forward');
      const l = Math.hypot(x, z), speed = soft('run') > 0.5 ? num(o.run, 6) : num(o.speed, 3.5);
      if (l > 1) { x /= l; z /= l; }
      const yaw = num(o.yaw, camera.yaw) * RAD, c = Math.cos(yaw), s = Math.sin(yaw);
      const vx = (x * c + z * s) * speed, vz = (-x * s + z * c) * speed;
      this.move(vx, vz);
      if (soft('jump') > 0 && b[1] === 1 && this.grounded) this.jump(num(o.jump, 5));
      return l > 0.05 ? Math.atan2(-vx, -vz) / RAD : null;
    }
  }

  const scene = Object.freeze({
    find: (name) => wrap(n.find(String(name))[0] ?? 0),
    findAll: (name) => n.find(String(name)).map(wrap),
    node: (id) => wrap(id),
    get roots() { return n.children(0).map(wrap); },
    create: (options = {}) => wrap(call('scene.create', {select: false, ...options, ...(options.position ? {position: Vec3.from(options.position).toArray()} : {})}).id),
  });

  const actions = new Map();
  const action = (name) => {
    let id = actions.get(name);
    if (id === undefined) {
      id = n.action(String(name));
      if (id < 0) throw new Error(`입력 표에 없는 동작: ${name}`);
      actions.set(name, id);
    }
    n.input(id);
  };
  const soft = (name) => { const id = n.action(name); if (id < 0) return 0; n.input(id); return b[0]; };  // 없는 동작이면 0
  const mouse = Object.freeze({
    get x() { n.mouse(); return b[0]; },
    get y() { n.mouse(); return b[1]; },
    get wheel() { n.mouse(); return b[2]; },
    get locked() { return n.mouseLock(-1) === 1; },
    lock: () => { n.mouseLock(1); },
    unlock: () => { n.mouseLock(0); },
  });
  const input = Object.freeze({
    value: (name) => { action(name); return b[0]; },
    down: (name) => { action(name); return b[0] > 0.5; },
    pressed: (name) => { action(name); return b[1] === 1; },
    released: (name) => { action(name); return b[2] === 1; },
    mouse,
  });

  const cam = {x: 0, y: 0, z: 0, yaw: 0, pitch: 0, fov: 60, ready: false};
  const camLoad = () => {
    if (cam.ready) return;
    n.cameraGet();
    [cam.x, cam.y, cam.z, cam.yaw, cam.pitch, cam.fov] = b;
    cam.ready = true;
  };
  const camStore = () => { b[0] = cam.x; b[1] = cam.y; b[2] = cam.z; b[3] = cam.yaw; b[4] = cam.pitch; b[5] = cam.fov; n.cameraSet(); };
  const look = (dt, o) => {
    const s = num(o.sensitivity, 0.12), pad = num(o.padSpeed, 160);
    n.mouse();
    const mx = b[0], my = b[1];
    cam.yaw -= mx * s + (soft('look-right') - soft('look-left')) * pad * dt;
    cam.pitch -= my * s + (soft('look-down') - soft('look-up')) * pad * dt;
    cam.pitch = Math.max(num(o.minPitch, -80), Math.min(num(o.maxPitch, 80), cam.pitch));
    cam.yaw %= 360;
  };
  const camera = Object.freeze({
    get position() { camLoad(); return new Vec3(cam.x, cam.y, cam.z); },
    set position(v) { camLoad(); const p = Vec3.from(v); cam.x = p.x; cam.y = p.y; cam.z = p.z; camStore(); },
    get yaw() { camLoad(); return cam.yaw; },
    set yaw(v) { camLoad(); cam.yaw = v; camStore(); },
    get pitch() { camLoad(); return cam.pitch; },
    set pitch(v) { camLoad(); cam.pitch = v; camStore(); },
    get fov() { camLoad(); return cam.fov; },
    set fov(v) { camLoad(); cam.fov = v; camStore(); },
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
      const f = target instanceof Character ? target.feet : target.worldPosition.clone();
      const from = new Vec3(f.x, f.y + num(o.height, 1.5), f.z), back = this.forward.scale(-1);
      let d = num(o.distance, 4);
      const hit = physics.raycast(from, back, d + 0.25, target instanceof Character ? wrap(target.id) : target);
      if (hit) d = Math.max(0.3, hit.distance - 0.25);
      cam.x = from.x + back.x * d; cam.y = from.y + back.y * d; cam.z = from.z + back.z * d;
      camStore();
    },
  });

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

  const physics = Object.freeze({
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
    get: (key) => call('ui.state.get', {key}).value,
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
      const s = {id, file, self: null, dead: false, seen: new Set()};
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
    for (const i of ids) { byNode.delete(i); nodes.delete(i); lives.delete(i); animators.delete(i); }
  };

  const timer = (seconds, fn, every) => {
    const t = {at: time + Math.max(0, num(seconds, 0)), fn, every, owner: cur};
    timers.push(t);
    return () => { t.fn = null; };
  };
  const G = {
    Script, Vec3, scene, input, camera, physics, audio, ui, game,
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
        if (!s.dead && typeof fn === 'function') run(s, fn, other, info);
      }
  };

  return {
    start() { make(n.scripts(0)); sweep(); return list.length; },
    fixed(dt) {
      for (let i = 0, l = list; i < l.length; ++i) if (!l[i].dead && typeof l[i].self.fixedUpdate === 'function') run(l[i], l[i].self.fixedUpdate, dt);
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
        for (const s of byNode.get(i) ?? []) if (!s.dead && typeof s.self.onAnimation === 'function') run(s, s.self.onAnimation, name, {clip, layer});
      sweep();
    },
    update(dt) {
      time += dt;
      frameDt = dt;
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
      for (let i = 0, l = list; i < l.length; ++i) if (!l[i].dead && typeof l[i].self.update === 'function') run(l[i], l[i].self.update, dt);
      sweep();
    },
    event(name, data) {
      for (const h of uiHandlers.get(name) ?? []) if (!h.owner?.dead) run(h.owner, h.fn, JSON.parse(data));
    },
    stop() { for (const s of list) drop(s); },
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
