// 계측: 시스템·플러그인별 CPU 시간과, gfx가 보고하는 패스별 GPU 시간을 최근 N프레임 모은다.
// 슬롯은 등록할 때 한 번 만들고, 매 프레임은 TypedArray에 숫자만 쓴다(할당 없음).

export const PROFILE_FRAMES = 120;

interface Slot {name: string; plugin: string; kind: 'cpu' | 'gpu'; ms: Float64Array}

export interface ProfileEntry {name: string; plugin: string; kind: 'cpu' | 'gpu'; lastMs: number; avgMs: number; maxMs: number}
export interface ProfileSnapshot {
  frame: number;
  frameMs: {last: number; avg: number; p95: number};
  entries: ProfileEntry[];
  plugins: {plugin: string; cpuMs: number; gpuMs: number}[];
}

export class Profiler {
  private slots = new Map<string, Slot>();
  private frameMs = new Float64Array(PROFILE_FRAMES);
  private cursor = 0;
  private frames = 0;
  private sorted = new Float64Array(PROFILE_FRAMES);
  readonly now: () => number;

  constructor(now?: () => number) {
    this.now = now ?? (() => (typeof performance !== 'undefined' ? performance.now() : Date.now()));
  }

  /** 측정 구간을 미리 만든다. 같은 이름이면 같은 슬롯. */
  slot(name: string, plugin: string, kind: 'cpu' | 'gpu' = 'cpu'): Slot {
    const key = kind + ':' + name;
    let s = this.slots.get(key);
    if (!s) {
      s = {name, plugin, kind, ms: new Float64Array(PROFILE_FRAMES)};
      this.slots.set(key, s);
    }
    return s;
  }

  record(slot: Slot, ms: number): void {slot.ms[this.cursor] += ms;}

  /** gfx 플러그인이 타이머 쿼리 결과를 보고한다. GPU 결과는 몇 프레임 늦게 온다. */
  reportGpu(pass: string, plugin: string, ms: number): void {
    const s = this.slot(pass, plugin, 'gpu');
    const prev = (this.cursor + PROFILE_FRAMES - 1) % PROFILE_FRAMES;
    s.ms[prev] = ms;
  }

  beginFrame(): void {
    for (const s of this.slots.values()) if (s.kind === 'cpu') s.ms[this.cursor] = 0;
  }

  endFrame(totalMs: number): void {
    this.frameMs[this.cursor] = totalMs;
    this.cursor = (this.cursor + 1) % PROFILE_FRAMES;
    this.frames++;
  }

  snapshot(): ProfileSnapshot {
    const n = Math.min(this.frames, PROFILE_FRAMES);
    const last = (this.cursor + PROFILE_FRAMES - 1) % PROFILE_FRAMES;
    const stat = (a: Float64Array) => {
      let sum = 0, max = 0;
      for (let i = 0; i < n; i++) { sum += a[i]; if (a[i] > max) max = a[i]; }
      return {last: n ? a[last] : 0, avg: n ? sum / n : 0, max};
    };
    const entries: ProfileEntry[] = [];
    const plugins = new Map<string, {cpuMs: number; gpuMs: number}>();
    for (const s of this.slots.values()) {
      const st = stat(s.ms);
      entries.push({name: s.name, plugin: s.plugin, kind: s.kind, lastMs: st.last, avgMs: st.avg, maxMs: st.max});
      const p = plugins.get(s.plugin) ?? {cpuMs: 0, gpuMs: 0};
      if (s.kind === 'cpu') p.cpuMs += st.avg; else p.gpuMs += st.avg;
      plugins.set(s.plugin, p);
    }
    const f = stat(this.frameMs);
    this.sorted.set(this.frameMs);
    const used = this.sorted.subarray(0, n).sort();
    const p95 = n ? used[Math.min(n - 1, Math.floor(n * 0.95))] : 0;
    return {
      frame: this.frames,
      frameMs: {last: f.last, avg: f.avg, p95},
      entries: entries.sort((a, b) => b.avgMs - a.avgMs),
      plugins: [...plugins].map(([plugin, v]) => ({plugin, ...v})).sort((a, b) => b.cpuMs + b.gpuMs - a.cpuMs - a.gpuMs),
    };
  }
}
