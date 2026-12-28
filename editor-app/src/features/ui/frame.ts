// 미리보기 iframe 하나를 다룬다: 문서 싣기, 요소 나무·고르기, 상태 값 보내기, 그림 뜨기.
// iframe은 ui-preview.html을 sandbox="allow-scripts"(다른 출처)로 연다. 말은 postMessage로만 하고,
// 받은 말은 그 iframe에서 온 것(event.source)만 믿는다.
export interface PickedElement {
  tag: string; id: string; classes: string[]; path: number[]; css: string; computed: Record<string, string>;
}
export interface TreeNode {tag: string; id: string; classes: string[]; text: string; path: number[]; children: TreeNode[]}

type Msg = {prism?: string; [k: string]: unknown};

export class PreviewFrame {
  readonly iframe: HTMLIFrameElement;
  onPicked: (el: PickedElement) => void = () => {};
  onTree: (root: TreeNode) => void = () => {};
  onError: (message: string) => void = () => {};
  /** 게임에 겹친 화면: 단추가 아닌 곳의 키·마우스 (input.send 항목) */
  onInput: (event: unknown[]) => void = () => {};
  /** 미리보기 안 prism.call → 엔진 명령 */
  onCall: (name: string, args: unknown) => unknown = () => {
    throw new Error('미리보기에서 부를 수 없음');
  };
  private snaps = new Map<number, (xhtml: string) => void>();
  private nextSnap = 1;
  private loads = 0;
  private loaded: (() => void) | null = null;
  private html: string | null = null;  // 실은 문서
  // 문서가 뜨는 중(opening)이거나 내용을 받아 쓰는 중(writing)이면 주소를 다시 바꾸지 않는다. 내용을 쓰는 document.open()이
  // 막 시작한 다음 이동을 취소해서, 두 문서가 다 사라지고 빈 채로 남기 때문이다
  private phase: 'idle' | 'opening' | 'writing' = 'idle';
  private again = false;  // 그 사이에 새 문서를 받았다
  private stuck: ReturnType<typeof setTimeout> | undefined;
  private values: Record<string, unknown> = {};
  private mode: Msg | null = null;  // 고르기인지 게임에 겹친 화면인지. 늦게 뜬 문서에도 닿게 기억한다
  private readonly listener = (e: MessageEvent) => {
    if (e.source !== this.iframe.contentWindow) return;
    const m = (e.data ?? {}) as Msg;
    switch (m.prism) {
      case 'ready':
        // 곧 사라질 앞 문서의 늦은 말이면 넘긴다: 거기에 주면 남는 문서가 빈 채로 있다.
        // 같은 문서가 다시 뜨면(창을 옮겨 iframe이 새로 읽힘) 또 준다
        if (this.html === null || m.page !== this.page()) break;
        this.again = false;  // 가장 나중에 받은 문서를 준다
        this.enter('writing');
        this.send({prism: 'load', html: this.html});
        break;
      case 'loaded':
        if (this.settle()) break;  // 새 문서를 열었다. 다 그려졌다는 말은 그 문서가 한다
        if (this.mode) this.send(this.mode);
        this.send({prism: 'state', values: this.values});
        this.loaded?.();
        this.loaded = null;
        this.send({prism: 'tree'});
        break;
      case 'tree': this.onTree(m.root as TreeNode); break;
      case 'picked': this.onPicked(m.element as PickedElement); break;
      case 'input': if (Array.isArray(m.event)) this.onInput(m.event); break;
      case 'error': this.onError(String(m.message)); break;
      case 'snapshot': {
        const fn = this.snaps.get(m.id as number);
        this.snaps.delete(m.id as number);
        fn?.(String(m.xhtml));
        break;
      }
      case 'call': {
        let reply: Msg;
        try {
          reply = {prism: 'result', id: m.id, ok: true, value: this.onCall(String(m.name), m.args)};
        } catch (err) {
          reply = {prism: 'result', id: m.id, ok: false, error: (err as Error).message};
        }
        this.send(reply);
        break;
      }
    }
  };

  constructor(private src = 'ui-preview.html') {
    this.iframe = document.createElement('iframe');
    this.iframe.className = 'pr-ui-frame';
    this.iframe.setAttribute('sandbox', 'allow-scripts');
    this.iframe.title = '2D 화면 미리보기';
    window.addEventListener('message', this.listener);
  }

  dispose(): void {
    clearTimeout(this.stuck);
    window.removeEventListener('message', this.listener);
    this.iframe.remove();
  }

  /** 새 문서를 싣는다 (iframe을 새로 열어 지난 스크립트가 남지 않게). 다 그려지면 풀린다 */
  load(html: string, timeoutMs = 4000): Promise<void> {
    this.html = html;
    const done = new Promise<void>((resolve) => {
      this.loaded = resolve;
      setTimeout(resolve, timeoutMs);
    });
    if (this.phase === 'idle') this.open();
    else this.again = true;
    return done;
  }

  /** 문서를 뺀다 */
  clear(): void {
    this.html = null;
    if (this.phase === 'idle') this.open();
    else this.again = true;
  }

  private open(): void {
    this.again = false;
    if (this.html === null) {
      this.iframe.removeAttribute('src');
      return;
    }
    ++this.loads;
    this.enter('opening');
    this.iframe.src = this.src + this.page();  // # 만 바꾸면 같은 문서 안 이동이라 다시 읽지 않는다
  }
  private enter(phase: 'opening' | 'writing'): void {
    this.phase = phase;
    clearTimeout(this.stuck);
    this.stuck = setTimeout(() => this.settle(), 3000);  // 문서가 끝내 말이 없어도 다음 문서는 열린다
  }
  /** 하던 것이 끝났다. 그 사이에 받은 문서가 있으면 열고 참 */
  private settle(): boolean {
    clearTimeout(this.stuck);
    this.phase = 'idle';
    if (!this.again) return false;
    this.open();
    return true;
  }

  private page(): string {return `?v=${this.loads}`;}

  send(m: Msg): void {
    this.iframe.contentWindow?.postMessage(m, '*');
  }

  setState(values: Record<string, unknown>): void {
    this.values = values;
    this.send({prism: 'state', values});
  }

  select(path: number[]): void {this.send({prism: 'select', path});}
  setPicking(on: boolean): void {this.setMode({prism: 'pick', on});}
  /** 게임에 겹친 화면: 단추는 화면이 받고 나머지 입력은 onInput으로 온다 */
  setForward(on: boolean): void {this.setMode({prism: 'forward', on});}
  private setMode(m: Msg): void {
    this.mode = m;
    this.send(m);
  }
  refreshTree(): void {this.send({prism: 'tree'});}

  /** 지금 문서를 XHTML로 (스크립트 뺌) */
  snapshot(timeoutMs = 3000): Promise<string> {
    const id = this.nextSnap++;
    return new Promise((resolve, reject) => {
      this.snaps.set(id, resolve);
      this.send({prism: 'snapshot', id});
      setTimeout(() => {
        if (this.snaps.delete(id)) reject(new Error('미리보기가 그림용 문서를 보내지 않음'));
      }, timeoutMs);
    });
  }
}

/** XHTML 문서를 PNG(base64)로: 배경 그림(게임 화면) 위에 SVG foreignObject로 그린다 */
export async function renderPng(xhtml: string, width: number, height: number, backdrop?: HTMLCanvasElement | HTMLImageElement | null): Promise<string> {
  const body = xhtml.replace(/^<\?xml[^>]*>/, '');
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="${height}"><foreignObject x="0" y="0" width="100%" height="100%">${body}</foreignObject></svg>`;
  const img = new Image();
  img.decoding = 'sync';
  await new Promise<void>((resolve, reject) => {
    img.onload = () => resolve();
    img.onerror = () => reject(new Error('미리보기 그림을 그리지 못함'));
    img.src = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
  });
  const c = document.createElement('canvas');
  c.width = width;
  c.height = height;
  const g = c.getContext('2d')!;
  g.fillStyle = '#20232b';
  g.fillRect(0, 0, width, height);
  if (backdrop) {
    try {
      g.drawImage(backdrop, 0, 0, width, height);
    } catch {
      // 배경을 못 그리면 회색 위에
    }
  }
  g.drawImage(img, 0, 0, width, height);
  return c.toDataURL('image/png').replace(/^data:image\/png;base64,/, '');
}
