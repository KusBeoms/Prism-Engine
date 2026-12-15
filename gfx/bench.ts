// 벤치 실행기: 정해 둔 카메라 자리 × 시간대(낮·노을·밤)마다 몇 프레임 데우고 몇 프레임 잰다.
// 장면을 어떻게 바꾸는지는 게임이 BenchHost로 준다(엔진은 게임 상태를 모른다).
// 결과는 JSON으로 바꿀 수 있고, 두 결과를 compareBench로 비교한다(성능 회귀 확인).

export type TimeOfDay = 'day' | 'dusk' | 'night';
export const TIMES: TimeOfDay[] = ['day', 'dusk', 'night'];

export interface BenchHost {
  /** 카메라 자리 목록. 계획서 기준 8곳. */
  shots(): {id: string; label?: string}[];
  /** 카메라를 그 자리에 두고 시간대를 맞춘다. */
  apply(shotId: string, time: TimeOfDay): void;
}

/** 한 프레임에서 모으는 값. gpuMs는 타이머 쿼리가 없으면 null. */
export interface BenchSample {frameMs: number; gpuMs: number | null; calls: number; triangles: number}

export interface Stat {avg: number; p50: number; p95: number; max: number}
export interface ShotResult {shot: string; time: TimeOfDay; frames: number; frameMs: Stat; gpuMs: Stat | null; calls: number; triangles: number}
export interface BenchResult {startedAt: string; userAgent: string; warmup: number; frames: number; shots: ShotResult[]}

export function stat(xs: number[]): Stat {
  if (!xs.length) return {avg: 0, p50: 0, p95: 0, max: 0};
  const s = [...xs].sort((a, b) => a - b);
  const at = (q: number) => s[Math.min(s.length - 1, Math.floor(s.length * q))];
  return {avg: s.reduce((a, b) => a + b, 0) / s.length, p50: at(0.5), p95: at(0.95), max: s[s.length - 1]};
}

export interface BenchOptions {warmup?: number; frames?: number; times?: TimeOfDay[]; userAgent?: string; now?: () => Date}

/** 프레임마다 step(sample)을 부른다. 끝나면 result가 채워진다. */
export class BenchRunner {
  readonly warmup: number;
  readonly frames: number;
  private queue: {shot: string; time: TimeOfDay}[];
  private i = 0;
  private tick = 0;
  private samples: BenchSample[] = [];
  private out: ShotResult[] = [];
  private startedAt: string;
  result: BenchResult | null = null;

  constructor(private host: BenchHost, private opts: BenchOptions = {}) {
    this.warmup = opts.warmup ?? 30;
    this.frames = opts.frames ?? 120;
    const times = opts.times ?? TIMES;
    this.queue = host.shots().flatMap(s => times.map(time => ({shot: s.id, time})));
    this.startedAt = (opts.now?.() ?? new Date()).toISOString();
    if (!this.queue.length) this.finish();
    else host.apply(this.queue[0].shot, this.queue[0].time);
  }

  get done() {return this.result !== null;}
  get progress() {return {index: this.i, total: this.queue.length, current: this.queue[this.i] ?? null};}

  /** 이번 프레임에 잰 값을 넣는다. 데우는 동안의 값은 버린다. */
  step(sample: BenchSample): void {
    if (this.done) return;
    this.tick++;
    if (this.tick <= this.warmup) return;
    this.samples.push(sample);
    if (this.samples.length < this.frames) return;
    const q = this.queue[this.i], s = this.samples;
    const gpu = s.map(x => x.gpuMs).filter((x): x is number => x !== null);
    this.out.push({shot: q.shot, time: q.time, frames: s.length, frameMs: stat(s.map(x => x.frameMs)),
      gpuMs: gpu.length ? stat(gpu) : null,
      calls: Math.round(stat(s.map(x => x.calls)).p50), triangles: Math.round(stat(s.map(x => x.triangles)).p50)});
    this.samples = []; this.tick = 0; this.i++;
    if (this.i >= this.queue.length) this.finish();
    else this.host.apply(this.queue[this.i].shot, this.queue[this.i].time);
  }

  private finish() {
    this.result = {startedAt: this.startedAt, userAgent: this.opts.userAgent ?? '', warmup: this.warmup, frames: this.frames, shots: this.out};
  }
}

/** 두 결과에서 같은 자리·시간대의 p95를 비교한다. ratio > 1이면 느려졌다. */
export function compareBench(base: BenchResult, next: BenchResult, tolerance = 0.1) {
  const key = (r: ShotResult) => `${r.shot}/${r.time}`;
  const old = new Map(base.shots.map(r => [key(r), r]));
  const rows = next.shots.flatMap(r => {
    const b = old.get(key(r));
    if (!b) return [];
    const cpu = b.frameMs.p95 ? r.frameMs.p95 / b.frameMs.p95 : 1;
    const gpu = b.gpuMs && r.gpuMs && b.gpuMs.p95 ? r.gpuMs.p95 / b.gpuMs.p95 : null;
    return [{key: key(r), frameRatio: cpu, gpuRatio: gpu, slower: cpu > 1 + tolerance || (gpu !== null && gpu > 1 + tolerance)}];
  });
  return {rows, slower: rows.filter(r => r.slower).map(r => r.key)};
}
