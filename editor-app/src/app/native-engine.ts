// 네이티브 엔진: main이 띄운 prism_editor_host(맥 Metal, 윈도우·리눅스 Vulkan)에 붙는다. 창 코드가 보는 Engine 접점은 웹 판과 같다.
// - 명령·목록·변경 묶음: main에 막고 묻는다(동기). 웹 판처럼 call이 바로 값을 돌려준다
// - 3D 뷰: 프레임마다 캔버스 크기와 그동안 받은 입력(마우스·휠·키)을 보내고, 받은 그림을 캔버스(2D)에 놓는다
// - 파일: 엔진 FS 대신 이번 실행의 임시 폴더(fsRoot) 안 진짜 파일
import {makeEngine, type Engine, type EngineFs} from './engine.js';
import type {NativeCallResult, NativeCommandApi, NativeCommandInfo} from '../../../editor/native-bridge.js';
import type {NativeHostApi} from './platform.js';

function unwrap<T>(r: {ok: true; value: unknown} | {ok: false; error: string}): T {
  if (!r.ok) throw new Error(r.error);
  return r.value as T;
}

/** 캔버스에서 받은 사건을 호스트의 입력 사건으로 (논리 픽셀, 캔버스 기준) */
export function inputOf(e: Event, canvas: {getBoundingClientRect(): {left: number; top: number}}): Record<string, unknown> | null {
  const r = canvas.getBoundingClientRect();
  if (e.type === 'pointermove') {
    const p = e as PointerEvent;
    // 둘러보는 동안 잡아 둔 마우스(view-pointer.ts): 자리는 그대로이고 움직인 양만 온다
    if (globalThis.document?.pointerLockElement === canvas) return {t: 'look', dx: p.movementX, dy: p.movementY};
    return {t: 'move', x: p.clientX - r.left, y: p.clientY - r.top};
  }
  if (e.type === 'pointerdown' || e.type === 'pointerup') {
    const p = e as PointerEvent;
    return {t: 'button', b: p.button, down: e.type === 'pointerdown', x: p.clientX - r.left, y: p.clientY - r.top};
  }
  if (e.type === 'wheel') {
    const w = e as WheelEvent;
    const k = w.deltaMode === 1 ? 33 : w.deltaMode === 2 ? 400 : 1;  // 줄·쪽 단위를 픽셀로
    // wheelDelta는 표준 형에 없지만 Chromium이 준다. 마우스 휠인지 트랙패드인지는 엔진(scroll_input.hpp)이 가린다
    const ticks = w as WheelEvent & {wheelDeltaX?: number; wheelDeltaY?: number};
    return {t: 'wheel', dx: w.deltaX * k, dy: w.deltaY * k, wx: ticks.wheelDeltaX ?? 0, wy: ticks.wheelDeltaY ?? 0,
      lines: w.deltaMode !== 0, ctrl: w.ctrlKey, shift: w.shiftKey, meta: w.metaKey, time: w.timeStamp};
  }
  if (e.type === 'keydown' || e.type === 'keyup') {
    const k = e as KeyboardEvent;
    const typed = e.type === 'keydown' && !k.ctrlKey && !k.metaKey && k.key && [...k.key].length === 1 ? k.key : undefined;  // 글자 입력
    return {t: 'key', code: k.code, down: e.type === 'keydown', ctrl: k.ctrlKey, shift: k.shiftKey, alt: k.altKey, meta: k.metaKey, s: typed};
  }
  if (e.type === 'focus' || e.type === 'blur') return {t: 'focus', on: e.type === 'focus'};
  return null;
}

/** 네이티브 엔진에 붙어 Engine을 만든다. canvas에 3D 뷰를 그리기 시작한다 */
export function loadNativeEngine(host: NativeHostApi, fsRoot: string, canvas: HTMLCanvasElement, log: (line: string) => void): Engine {
  const api: NativeCommandApi = {
    list: () => unwrap<NativeCommandInfo[]>(host.sync('list')),
    call(name, args, origin = 'script'): NativeCallResult {
      const r = host.sync('call', name, args ?? {}, origin);
      if (!r.ok) return {ok: false, error: r.error};
      const o = r.value as {ok?: boolean; result?: unknown; error?: string};
      return o?.ok ? {ok: true, result: o.result} : {ok: false, error: String(o?.error ?? '알 수 없는 오류')};
    },
  };
  const fs: EngineFs = {
    mkdirTree: (p) => void unwrap(host.sync('fs.mkdirTree', p)),
    writeFile: (p, d) => void unwrap(host.sync('fs.writeFile', p, d)),
    readFile: (p) => unwrap<Uint8Array>(host.sync('fs.readFile', p)),
    readdir: (p) => unwrap<string[]>(host.sync('fs.readdir', p)),
    isDir: (p) => unwrap<boolean>(host.sync('fs.isDir', p)),
    exists: (p) => unwrap<boolean>(host.sync('fs.exists', p)),
    stamp: (p) => unwrap<string>(host.sync('fs.stamp', p)),
  };
  const engine = makeEngine(api, fs, () => {
    const v = unwrap<unknown>(host.sync('changes'));
    return v ? JSON.stringify(v) : '';
  }, fsRoot, 'native');

  // ---- 3D 뷰: 입력을 모아 프레임마다 한 번 보낸다
  const input: Record<string, unknown>[] = [];
  const take = (e: Event) => {
    const ev = inputOf(e, canvas);
    if (!ev) return;
    input.push(ev);
    if (e.type === 'wheel' || e.type.startsWith('key')) e.preventDefault();
    if (e.type === 'pointerdown') {
      canvas.focus();
      if (document.pointerLockElement !== canvas) canvas.setPointerCapture((e as PointerEvent).pointerId);  // 게임이 마우스를 가둔 동안은 못 잡는다
    }
  };
  for (const t of ['pointermove', 'pointerdown', 'pointerup', 'wheel', 'keydown', 'keyup', 'focus', 'blur'])
    canvas.addEventListener(t, take, {passive: t !== 'wheel' && !t.startsWith('key')});
  canvas.addEventListener('contextmenu', (e) => e.preventDefault());
  if (!canvas.hasAttribute('tabindex')) canvas.tabIndex = 0;
  const ctx = canvas.getContext('2d', {alpha: false});
  if (!ctx) throw new Error('캔버스(2D)를 쓸 수 없음');
  // 한 바퀴(그리기 + 옮기기)가 화면 주기를 넘으면 앞 그림을 옮기는 동안 다음 것을 그리게 한다. 그보다 많이 쌓으면 손이 늦게 따라온다
  let last = performance.now();
  let waiting = 0, trip = 0, errors = 0, seq = 0;
  const step = async () => {
    const now = performance.now();
    const w = canvas.clientWidth, h = canvas.clientHeight;
    if (w <= 0 || h <= 0 || waiting >= (trip > 14 ? 2 : 1)) return;  // 0이면 숨어 있다
    ++waiting;
    const dt = Math.min(0.25, (now - last) / 1000);
    last = now;
    try {
      const f = await host.frame(w, h, window.devicePixelRatio || 1, dt, input.splice(0));
      if ('error' in f) {
        if (errors++ < 3) log(`3D 뷰: ${f.error}`);
        return;
      }
      trip = performance.now() - now;
      if (f.seq < seq) return;
      seq = f.seq;
      if (canvas.width !== f.width || canvas.height !== f.height) {
        canvas.width = f.width;
        canvas.height = f.height;
      }
      ctx.putImageData(new ImageData(new Uint8ClampedArray(f.pixels.buffer as ArrayBuffer, f.pixels.byteOffset, f.pixels.byteLength), f.width, f.height), 0, 0);
    } finally {
      --waiting;
      if (trip > 14) void step();  // 화면 주기를 기다리지 않고 바로 다음 것을
    }
  };
  const loop = () => {
    requestAnimationFrame(loop);
    void step();
  };
  requestAnimationFrame(loop);
  return engine;
}
