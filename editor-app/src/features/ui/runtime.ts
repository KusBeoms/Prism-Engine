// 미리보기 다리: 미리보기 문서 맨 앞에 들어가 iframe 안에서 돈다 (부모와는 postMessage로만 말한다).
// - window.prism: 앱 웹뷰와 같은 꼴. on('state')는 게임 상태 값, call(name, args)은 엔진 명령(부모가 대신 부른다)
// - 요소 나무 보내기, 고른 요소 테두리, 요소 고르기(누르면 부모에 알림), 그림용 문서 보내기
// 이 함수는 글로 바뀌어 iframe에 들어간다. 밖의 이름을 쓰지 않는다.
function previewRuntime(touch: (send: (event: unknown[]) => void) => void): void {
  type Msg = {prism?: string; [k: string]: unknown};
  const post = (m: Msg) => parent.postMessage(m, '*');
  const listeners: ((v: Record<string, unknown>) => void)[] = [];
  const frames: ((dt: number) => void)[] = [];
  let values: Record<string, unknown> = {};
  let nextCall = 1;
  const calls = new Map<number, {ok: (v: unknown) => void; no: (e: Error) => void}>();
  (window as unknown as {prism: unknown}).prism = {
    on(topic: string, fn: (v: never) => void) {
      if (topic === 'state') {
        listeners.push(fn as (v: Record<string, unknown>) => void);
        queueMicrotask(() => (fn as (v: Record<string, unknown>) => void)({...values}));
      } else if (topic === 'frame') frames.push(fn as (dt: number) => void);
    },
    call(name: string, args: unknown = {}) {
      const id = nextCall++;
      return new Promise((ok, no) => {
        calls.set(id, {ok, no});
        post({prism: 'call', id, name, args});
      });
    },
  };
  let last = performance.now();
  const tick = (t: number) => {
    const dt = (t - last) / 1000;
    last = t;
    for (const f of frames) f(dt);
    requestAnimationFrame(tick);
  };
  requestAnimationFrame(tick);

  const SKIP = new Set(['SCRIPT', 'STYLE', 'HEAD', 'META', 'LINK', 'TITLE']);
  const pathOf = (el: Element): number[] => {
    const p: number[] = [];
    for (let e: Element | null = el; e && e !== document.body; e = e.parentElement) {
      const par: Element | null = e.parentElement;
      if (!par) break;
      p.unshift(Array.prototype.indexOf.call(par.children, e));
    }
    return p;
  };
  const elAt = (p: number[]) => p.reduce<Element | null>((e, i) => (e ? e.children[i] ?? null : null), document.body);
  const cssPath = (el: Element): string => {
    const parts: string[] = [];
    for (let e: Element | null = el; e && e !== document.documentElement; e = e.parentElement) {
      const par: Element | null = e.parentElement;
      if (e === document.body || !par) {
        parts.unshift('body');
        break;
      }
      const same = Array.prototype.filter.call(par.children, (c: Element) => c.tagName === e!.tagName) as Element[];
      parts.unshift(same.length > 1 ? `${e.tagName.toLowerCase()}:nth-of-type(${same.indexOf(e) + 1})` : e.tagName.toLowerCase());
    }
    return parts.join(' > ');
  };
  type Node = {tag: string; id: string; classes: string[]; text: string; path: number[]; children: Node[]};
  const tree = (el: Element, depth: number): Node => ({
    tag: el.tagName.toLowerCase(), id: el.id, classes: Array.from(el.classList).filter((c) => !c.startsWith('__prism')),
    text: el.children.length ? '' : (el.textContent ?? '').trim().slice(0, 40), path: pathOf(el),
    children: depth > 16 ? [] : Array.from(el.children).filter((c) => !SKIP.has(c.tagName) && c.id !== '__prism_sel').map((c) => tree(c, depth + 1)),
  });
  const STYLE_PROPS = ['color', 'background-color', 'font-size', 'font-weight', 'padding', 'margin', 'border-radius', 'width', 'height',
    'display', 'gap', 'position', 'top', 'left', 'right', 'bottom', 'opacity'];
  let box: HTMLElement | null = null;
  let selected: Element | null = null;
  const outline = () => {
    if (!selected || !document.body.contains(selected)) {
      box?.remove();
      box = null;
      return;
    }
    if (!box) {
      box = document.createElement('div');
      box.id = '__prism_sel';
      box.style.cssText = 'position:fixed;pointer-events:none;outline:2px solid #7b93ff;outline-offset:-1px;background:rgba(123,147,255,.12);z-index:2147483647';
      document.documentElement.append(box);
    }
    const r = selected.getBoundingClientRect();
    Object.assign(box.style, {left: `${r.left}px`, top: `${r.top}px`, width: `${r.width}px`, height: `${r.height}px`});
  };
  const describe = (el: Element) => {
    const cs = getComputedStyle(el);
    return {tag: el.tagName.toLowerCase(), id: el.id, classes: Array.from(el.classList), path: pathOf(el), css: cssPath(el),
      computed: Object.fromEntries(STYLE_PROPS.map((k) => [k, cs.getPropertyValue(k)]))};
  };
  // 게임에 겹쳤을 때: 화면의 단추나 글 칸이 아닌 곳의 입력은 게임으로 넘긴다
  let forward = false;
  const own = (e: Event) => e.target instanceof Element && !!e.target.closest('button, a, input, select, textarea, summary, [contenteditable], [data-input], [data-stick], [data-action], [data-look]');
  const send = (event: unknown[]) => post({prism: 'input', event});
  // 키는 내보낸 앱(ui_bridge.cpp)과 같게: 글자를 넣는 중이 아니면 게임 몫이고, 단추는 누른 뒤 포커스를 놓아 스페이스·엔터가 다시 누르지 않는다
  const typing = () => {
    const el = document.activeElement;
    return el instanceof HTMLElement && (el.isContentEditable || !!el.closest('input, textarea, select, [data-input]'));
  };
  const letGo = () => {if (document.activeElement instanceof HTMLElement) document.activeElement.blur();};
  for (const type of ['keydown', 'keyup'] as const)
    window.addEventListener(type, (e) => {
      if (!forward || e.metaKey || (typing() && type === 'keydown' && e.code !== 'Escape')) return;
      if (!e.repeat) send(['key', e.code, type === 'keydown' ? 1 : 0]);
      if (!typing()) e.preventDefault();
    });
  window.addEventListener('click', () => {if (forward && !typing()) letGo();});
  window.addEventListener('change', (e) => {if (forward && e.target instanceof Element && e.target.matches('select, [type=checkbox], [type=radio]')) letGo();});
  for (const type of ['pointerdown', 'pointerup'] as const)
    window.addEventListener(type, (e) => {if (forward && (type === 'pointerup' || !own(e))) send(['button', e.button, type === 'pointerdown' ? 1 : 0]);});
  window.addEventListener('pointermove', (e) => {if (forward && !(e.target instanceof Element && e.target.closest('[data-stick], [data-action], [data-look]'))) send(['move', e.movementX, e.movementY]);});
  window.addEventListener('wheel', (e) => {if (forward && !own(e)) send(['wheel', e.deltaY]);}, {passive: true});
  window.addEventListener('blur', () => {if (forward) send(['release']);});
  touch((event) => {if (forward) send(event);});
  let picking = false;  // 부모가 켠다. 그 전의 누름은 화면이 받는다
  document.addEventListener('click', (e) => {
    if (!picking || !(e.target instanceof Element) || e.target === document.documentElement) return;
    e.preventDefault();
    e.stopPropagation();
    selected = e.target;
    outline();
    post({prism: 'picked', element: describe(e.target)});
  }, true);
  window.addEventListener('resize', outline);
  window.addEventListener('message', (e) => {
    const m = (e.data ?? {}) as Msg;
    switch (m.prism) {
      case 'state':
        values = (m.values as Record<string, unknown>) ?? {};
        for (const f of listeners) f({...values});
        break;
      case 'result': {
        const c = calls.get(m.id as number);
        calls.delete(m.id as number);
        if (c) (m.ok ? c.ok(m.value) : c.no(new Error(String(m.error))));
        break;
      }
      case 'tree':
        post({prism: 'tree', root: tree(document.body, 0)});
        break;
      case 'forward':
        forward = !!m.on;
        picking = false;
        break;
      case 'pick':
        picking = !!m.on;
        break;
      case 'select': {
        selected = elAt(m.path as number[]);
        outline();
        if (selected) post({prism: 'picked', element: describe(selected)});
        break;
      }
      case 'snapshot': {
        // 그림용: 스크립트와 고른 테두리를 뺀 XHTML
        const doc = document.documentElement.cloneNode(true) as HTMLElement;
        doc.querySelectorAll('script, #__prism_sel').forEach((n) => n.remove());
        post({prism: 'snapshot', id: m.id, xhtml: new XMLSerializer().serializeToString(doc)});
        break;
      }
    }
  });
  window.addEventListener('error', (e) => post({prism: 'error', message: `${e.message} (${e.lineno}줄)`}));
  window.addEventListener('load', () => post({prism: 'loaded'}));
}

/** iframe에 넣는 글 */
/** touch: 터치 조작 글 (@prism/editor의 TOUCH) */
export const runtimeWith = (touch: string) => `(${previewRuntime.toString()})(${touch});`;
