// 웹에서 게임을 띄우는 얇은 껍데기: 에디터의 플레이 단추와 웹 플레이어 페이지가 같이 쓴다. 에디터 UI에는 기대지 않는다.
// 게임 자체(스크립트·물리·카메라)는 엔진 안 prism.script 플러그인이 돌린다. 여기서는 네 가지만 한다:
// - 키·마우스·패드를 모아 프레임마다 한 번 input.send로 넣고, 게임이 바라면 마우스를 가둔다
// - 보이는 2D 화면을 캔버스 위에 겹치고 상태 값(ui.state)을 보낸다
// - 온라인 게임의 웹소켓을 열고 엔진과 글을 바꾼다 (engine/apps/app/net.js)
// - 스크립트 오류(script.status)를 onError로 알린다
import type {Engine} from '../app/engine.js';
import {composeDocument} from '../features/ui/compose.js';
import {PreviewFrame} from '../features/ui/frame.js';
import {prismNet} from '../../../engine/apps/app/net.js';
import {TOUCH} from '../app/touch.js';
import {runtimeWith} from '../features/ui/runtime.js';

export interface GameError {
  message: string;
  /** 오류가 난 스크립트 파일과 줄 */
  file?: string;
  line?: number;
  /** 오류가 난 노드 */
  node?: number;
}

export interface GameOptions {
  engine: Engine;
  canvas: HTMLCanvasElement;
  /** 게임 2D 화면(iframe)을 올릴 자리. 캔버스 위에 겹쳐 둔 요소 */
  uiRoot: HTMLElement;
  onError(e: GameError): void;
  /** 마우스가 갇혀 있지 않을 때의 Esc (갇혀 있으면 첫 Esc는 브라우저가 푼다) */
  onEscape?(): void;
}

export interface GameHandle {stop(): void}

/** 겹친 화면이 부를 수 있는 명령. 화면은 보여 주기와 단추만 맡고 게임은 스크립트가 바꾼다 */
const SCREEN_COMMANDS = new Set(['script.event', 'ui.state.get', 'ui.state.set', 'ui.screen.show', 'ui.screen.list', 'audio.play', 'audio.stop']);

/** "player.ts:12: 까닭" → 파일·줄·까닭 */
export function parseError(e: {node?: number; message: string}): GameError {
  const m = /^([^\s:]+\.(?:ts|js)):(\d+): ([\s\S]*)$/.exec(e.message);
  return {message: m ? m[3] : e.message, ...(m ? {file: m[1], line: Number(m[2])} : {}), ...(e.node ? {node: e.node} : {})};
}

/** 표준 배치 패드에서 지난번과 달라진 것. slot은 플레이어 자리 0~3 */
export function padEvents(pad: Pick<Gamepad, 'buttons' | 'axes'> | null, last: Map<string, number>, slot = 0): unknown[][] {
  const out: unknown[][] = [];
  const put = (kind: string, i: number, v: number) => {
    const key = kind + i;
    if ((last.get(key) ?? 0) === v) return;
    last.set(key, v);
    out.push([kind, i, v, slot]);
  };
  for (let i = 0; i < 17; ++i) put('pad', i, Math.round((pad?.buttons[i]?.value ?? 0) * 100) / 100);
  for (let i = 0; i < 4; ++i) {
    const v = pad?.axes[i] ?? 0;
    put('axis', i, Math.abs(v) < 0.12 ? 0 : Math.round(v * 100) / 100);
  }
  return out;
}

/** 패드를 플레이어 자리 넷에 앉힌다. 뽑히면 자리가 비고, 다시 꽂으면 첫 빈자리(보통 같은 자리)로 돌아온다 */
export class PadSeats {
  private readonly seats: ({index: number; last: Map<string, number>} | null)[] = [null, null, null, null];

  /** 이 자리에 앉은 패드의 번호 (navigator.getGamepads의 index) */
  at(seat: number): number | undefined {return this.seats[seat]?.index;}

  /** 이번 프레임에 보낼 입력 사건 */
  poll(pads: readonly (Pick<Gamepad, 'buttons' | 'axes' | 'index' | 'connected' | 'mapping'> | null)[]): unknown[][] {
    const out: unknown[][] = [];
    const live = pads.filter((p) => p?.connected && p.mapping === 'standard');
    this.seats.forEach((s, i) => {
      if (!s || live.some((p) => p!.index === s.index)) return;
      this.seats[i] = null;
      out.push(['plug', i, 0]);
    });
    for (const p of live) {
      let i = this.seats.findIndex((s) => s?.index === p!.index);
      if (i < 0) {
        i = this.seats.indexOf(null);
        if (i < 0) continue;  // 다섯째부터는 자리가 없다
        this.seats[i] = {index: p!.index, last: new Map()};
        out.push(['plug', i, 1]);
      }
      out.push(...padEvents(p, this.seats[i]!.last, i));
    }
    return out;
  }
}

/** 패드를 떤다. 1번 자리에 패드가 없으면 기기(휴대폰)가 떤다. 못 하는 기기에서는 아무 일도 없다 */
export function rumble(rows: number[][], pads: readonly (Pick<Gamepad, 'index' | 'vibrationActuator'> | null)[], seatOf: (seat: number) => number | undefined, vibrate?: (ms: number) => unknown): void {
  for (const [seat, strong, weak, seconds] of rows) {
    const pad = pads.find((p) => p && p.index === seatOf(seat!)), ms = Math.round(seconds! * 1000);
    if (pad) void Promise.resolve(pad.vibrationActuator?.playEffect?.('dual-rumble', {duration: ms, strongMagnitude: strong, weakMagnitude: weak})).catch(() => {});
    else if (seat === 0) vibrate?.(strong! + weak! > 0 ? ms : 0);
  }
}

/** 씬이 열린 엔진에서 게임을 돌린다. 이미 play.start mode game으로 돌고 있으면 그 게임에 붙는다. */
export function startGame(opts: GameOptions): GameHandle {
  const {engine, canvas, uiRoot} = opts;
  const playing = () => {
    const r = engine.tryCall('play.state');
    const s = r.ok ? r.result as {active?: boolean; mode?: string} : null;
    return !!s?.active && s.mode === 'game';
  };
  if (!playing()) engine.call('play.start', {mode: 'game'});

  const off = new AbortController();
  const {signal} = off;
  let queue: unknown[][] = [['release'], ...[0, 1, 2, 3].map((i) => ['plug', i, 0])];  // 지난 게임 때 꽂혀 있던 패드는 모른다
  let wantLock = false;
  const locked = () => document.pointerLockElement === canvas;
  const lock = () => void Promise.resolve(canvas.requestPointerLock?.()).catch(() => {});  // 누르기 전에는 거절된다: 캔버스를 누르면 다시 한다
  const escape = () => {if (!locked()) opts.onEscape?.();};

  canvas.focus();
  canvas.addEventListener('keydown', (e) => {
    if (e.code === 'Escape') escape();
    if (e.ctrlKey && e.code !== 'ControlLeft' || e.metaKey || /^F\d/.test(e.code)) return;
    e.preventDefault();
    if (!e.repeat) queue.push(['key', e.code, 1]);
  }, {signal});
  canvas.addEventListener('keyup', (e) => {queue.push(['key', e.code, 0]);}, {signal});
  canvas.addEventListener('blur', () => {queue.push(['release']);}, {signal});
  canvas.addEventListener('focus', () => {queue.push(['release']);}, {signal});  // 2D 화면에서 누른 채 넘어온 키를 뗀다
  canvas.addEventListener('pointerdown', (e) => {
    canvas.focus();
    if (wantLock && !locked() && e.pointerType !== 'touch') return lock();  // 손가락은 가둘 수 없다
    queue.push(['button', e.button, 1]);
  }, {signal});
  window.addEventListener('pointerup', (e) => {queue.push(['button', e.button, 0]);}, {signal});
  canvas.addEventListener('pointermove', (e) => {
    // 가두려는 게임에서 아직 안 갇혔으면 화면을 돌리지 않는다
    if (locked() || !wantLock) queue.push(['move', e.movementX, e.movementY]);
  }, {signal});
  canvas.addEventListener('wheel', (e) => {
    e.preventDefault();
    queue.push(['wheel', e.deltaY]);
  }, {signal, passive: false});

  // ---- 2D 화면
  const frames = new Map<string, PreviewFrame>();
  let stateText = '';
  let values: Record<string, unknown> = {};
  const syncScreens = () => {
    const r = engine.tryCall('ui.screen.list');
    const shown = new Set(r.ok ? (r.result as {screens: {name: string; visible: boolean}[]}).screens.filter((s) => s.visible).map((s) => s.name) : []);
    for (const [name, f] of frames)
      if (!shown.has(name)) {
        f.dispose();
        frames.delete(name);
      }
    const fresh = [...shown].filter((n) => !frames.has(n));
    if (!fresh.length) return;
    const all = engine.tryCall('ui.get');
    const screens = all.ok ? (all.result as {screens: {name: string; entry: string; files?: Record<string, string>}[]}).screens : [];
    for (const s of screens.filter((x) => fresh.includes(x.name))) {
      const f = new PreviewFrame();
      frames.set(s.name, f);
      f.iframe.classList.add('pr-game-ui');
      f.iframe.title = `게임 화면 ${s.name}`;
      f.iframe.dataset.screen = s.name;
      f.onCall = (name, args) => {
        if (!SCREEN_COMMANDS.has(name)) throw new Error(`게임 화면에서 부를 수 없는 명령: ${name}`);
        return engine.call(name, args);
      };
      f.onError = (message) => opts.onError({message: `2D 화면 ${s.name}: ${message}`});
      f.onInput = (e) => {
        // 2D 화면을 떠났다는 말은 늦게 닿는다. 그 사이 캔버스에서 누른 키까지 떼지 않게, 넘어올 때 캔버스가 뗀다
        if (e[0] === 'release' && document.activeElement === canvas) return;
        if (e[0] === 'key' && e[1] === 'Escape' && e[2]) escape();
        if (e[0] === 'button' && e[2] && wantLock && !locked()) return lock();
        queue.push(e);
      };
      f.setState(values);
      const {html, problems} = composeDocument(s.files ?? {}, s.entry, runtimeWith(TOUCH), !engine.scriptsBlocked);
      for (const p of problems) opts.onError({message: `2D 화면 ${s.name}: ${p}`});
      uiRoot.append(f.iframe);
      f.setForward(true);
      void f.load(html);
    }
  };
  const syncState = () => {
    if (!frames.size) return;
    const r = engine.tryCall('ui.state.get');
    if (!r.ok) return;
    values = (r.result as {values?: Record<string, unknown>}).values ?? {};
    const text = JSON.stringify(values);
    if (text === stateText) return;
    stateText = text;
    for (const f of frames.values()) f.setState(values);
  };

  // ---- 프레임마다
  let seen = 0;
  // 프레임 수가 아니라 시간으로 센다: 느린 컴퓨터에서도 점수 화면이 밀리지 않는다
  const last = new Map<string, number>();
  const due = (what: string, now: number, ms: number) => {
    if (now - (last.get(what) ?? -Infinity) < ms) return false;
    last.set(what, now);
    return true;
  };
  let handle = 0;
  const seats = new PadSeats();
  const online = prismNet((args) => {
    const r = engine.tryCall('net.pump', args);
    return r.ok ? r.result : null;
  });
  const tick = () => {
    handle = requestAnimationFrame(tick);
    const now = performance.now();
    queue.push(...seats.poll(navigator.getGamepads?.() ?? []));
    if (queue.length || due('input', now, 100)) {
      const r = engine.tryCall('input.send', {events: queue.slice(0, 1000)});
      queue = [];
      const shake = r.ok ? (r.result as {rumble?: number[][]}).rumble : undefined;
      if (shake) rumble(shake, navigator.getGamepads?.() ?? [], (i) => seats.at(i), (ms) => navigator.vibrate?.(ms));
      const want = r.ok && !!(r.result as {mouse_lock?: boolean}).mouse_lock;
      if (want !== wantLock) {
        wantLock = want;
        uiRoot.dataset.lock = String(want);
        if (want) lock();
        else if (locked()) document.exitPointerLock();
      }
    }
    online();
    if (due('screens', now, 250)) syncScreens();
    if (due('state', now, 60)) syncState();
    if (due('errors', now, 250)) {
      const r = engine.tryCall('script.status');
      const errors = r.ok ? (r.result as {errors: {node: number; message: string}[]}).errors : [];
      if (errors.length < seen) seen = 0;  // 다시 시작했다
      for (const e of errors.slice(seen)) opts.onError(parseError(e));
      seen = errors.length;
    }
  };
  tick();

  let stopped = false;
  return {
    stop() {
      if (stopped) return;
      stopped = true;
      cancelAnimationFrame(handle);
      off.abort();
      online(true);
      if (locked()) document.exitPointerLock();
      for (const f of frames.values()) f.dispose();
      frames.clear();
      delete uiRoot.dataset.lock;
      if (playing()) engine.tryCall('play.stop', {keep: 'none'});
    },
  };
}
