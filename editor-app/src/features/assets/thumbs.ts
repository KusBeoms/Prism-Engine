// 재질 타일의 작은 그림: 엔진의 asset.preview가 바탕색 그림을 줄여 준다. 보이는 타일 것만 묶어서 묻고, 만드는 중이면 조금 뒤 다시 묻는다.
export interface PreviewResult {ready: {id: string; url: string}[]; pending: string[]; none: string[]}
type Ask = (ids: string[]) => {ok: true; result: unknown} | {ok: false; error: string} | undefined;

const BATCH = 32;
const RETRY_MS = 120;
const KEEP = 1000;

/** 엔진의 색(선형 RGB)을 화면 색(sRGB)으로 */
export function cssColor(linear: number[]): string {
  const s = linear.slice(0, 3).map((c) => {
    const v = Math.min(1, Math.max(0, c));
    return Math.round((v <= 0.0031308 ? v * 12.92 : 1.055 * v ** (1 / 2.4) - 0.055) * 255);
  });
  return `rgb(${s.join(', ')})`;
}

export class Thumbs {
  private done = new Map<string, string>();  // 열쇠(id@판) → 그림 주소
  private tiles = new Map<Element, {id: string; key: string}>();
  private wanted = new Set<Element>();
  private timer: ReturnType<typeof setTimeout> | null = null;
  private seen: IntersectionObserver;

  constructor(private ask: Ask, scroller: Element) {
    this.seen = new IntersectionObserver((list) => {
      for (const e of list) {
        if (e.isIntersecting) this.wanted.add(e.target);
        else this.wanted.delete(e.target);
      }
      this.later(0);
    }, {root: scroller, rootMargin: '100px'});
  }

  /** el이 보이면 그림을 채운다. key는 재질이 바뀌면 달라지는 값 */
  show(el: HTMLElement, id: string, key: string): void {
    const url = this.done.get(key);
    if (url) return this.paint(el, url);
    this.tiles.set(el, {id, key});
    this.seen.observe(el);
  }

  /** 타일을 새로 그리기 전에: 지난 타일을 잊는다(만든 그림은 남긴다) */
  reset(): void {
    this.seen.disconnect();
    this.tiles.clear();
    this.wanted.clear();
  }

  dispose(): void {
    this.reset();
    if (this.timer) clearTimeout(this.timer);
    this.timer = null;
  }

  private later(ms: number): void {
    if (!this.timer && this.wanted.size) this.timer = setTimeout(() => {this.timer = null; this.pull();}, ms);
  }

  private pull(): void {
    const els = [...this.wanted].filter((el) => this.tiles.has(el)).slice(0, BATCH);
    if (!els.length) return;
    const r = this.ask([...new Set(els.map((el) => this.tiles.get(el)!.id))]);
    if (!r?.ok) return;
    const out = r.result as PreviewResult;
    const got = new Map<string, string | null>([...out.ready.map((x) => [x.id, x.url] as const), ...out.none.map((id) => [id, null] as const)]);
    if (this.done.size > KEEP) this.done.clear();
    for (const el of els) {
      const t = this.tiles.get(el)!;
      if (!got.has(t.id)) continue;
      const url = got.get(t.id)!;
      if (url) this.done.set(t.key, url);
      this.paint(el as HTMLElement, url);
      this.tiles.delete(el);
      this.wanted.delete(el);
      this.seen.unobserve(el);
    }
    this.later(out.pending.length ? RETRY_MS : 0);
  }

  private paint(el: HTMLElement, url: string | null): void {
    el.classList.add(url ? 'map' : 'none');
    if (url) {
      el.style.backgroundColor = 'transparent';
      el.style.backgroundImage = `url("${url}")`;
    } else {
      el.textContent = '그림 없음';
      el.title = '바탕색 그림 파일을 찾지 못했거나 읽지 못함';
    }
  }
}
