// 2D 화면(HTML)의 터치 조작. 내보낸 앱의 웹뷰와 브라우저 판이 같은 이 글을 넣는다.
//   <div data-stick="left right forward back"><i></i></div>   왼쪽·오른쪽·위·아래 동작. 손잡이는 CSS 변수 --x --y(-1~1)로 움직인다
//   <button data-action="jump">뛰기</button>                  누르는 동안 그 동작이 눌린다
//   <div data-look="1.5"></div>                               끌면 마우스 움직임 (값은 빠르기)
//   <div data-touch>…</div>                                   터치 기기에서만 보인다
//   data-player="2"                                           2번 플레이어의 것 (기본 1)
// 손가락마다 따로 센다. send(['action', 이름, 0~1, 플레이어]) 또는 send(['move', dx, dy])
((send) => {
  const held = new Map();  // pointerId → 놓을 때 할 일과 움직일 때 할 일
  const levels = new Map();  // 동작 → 요소마다의 세기: 같은 동작을 두 손가락이 눌러도 하나를 떼면 그대로다
  const put = (el, name, player, v) => {
    const key = player + ' ' + name;
    let m = levels.get(key);
    if (!m) levels.set(key, m = new Map());
    const top = () => Math.max(0, ...m.values());
    const old = top();
    if (v > 0) m.set(el, v); else m.delete(el);
    if (top() !== old) send(['action', name, top(), player]);
  };
  const playerOf = (el) => Number(el.closest('[data-player]')?.dataset.player) || 1;
  const stick = (el, id) => {
    const names = el.dataset.stick.trim().split(/\s+/), player = playerOf(el);
    const move = (e) => {
      const r = el.getBoundingClientRect(), half = Math.max(1, Math.min(r.width, r.height) / 2);
      let x = (e.clientX - r.left - r.width / 2) / half, y = (e.clientY - r.top - r.height / 2) / half;
      const len = Math.hypot(x, y);
      if (len > 1) { x /= len; y /= len; }
      el.style.setProperty('--x', x.toFixed(3));
      el.style.setProperty('--y', y.toFixed(3));
      const dead = 0.15, k = len < dead ? 0 : (Math.min(1, len) - dead) / (1 - dead) / Math.min(1, len);
      [-x, x, -y, y].forEach((v, i) => { if (names[i] && names[i] !== '-') put(el, names[i], player, Math.round(Math.max(0, v * k) * 100) / 100); });
    };
    return {move, end: () => {
      for (const n of names) if (n !== '-') put(el, n, player, 0);
      el.style.removeProperty('--x');
      el.style.removeProperty('--y');
    }};
  };
  const button = (el) => {
    const names = el.dataset.action.trim().split(/\s+/), player = playerOf(el);
    for (const n of names) put(el, n, player, 1);
    return {move() {}, end: () => { for (const n of names) put(el, n, player, 0); }};
  };
  const look = (el, e) => {
    const speed = Number(el.dataset.look) || 1;
    let x = e.clientX, y = e.clientY;
    return {move: (m) => { send(['move', (m.clientX - x) * speed, (m.clientY - y) * speed]); x = m.clientX; y = m.clientY; }, end() {}};
  };
  const KINDS = '[data-stick], [data-action], [data-look]';
  const end = (e) => {
    const h = held.get(e.pointerId);
    if (!h) return;
    held.delete(e.pointerId);
    if (![...held.values()].some((o) => o.el === h.el)) { h.el.classList.remove('held'); h.end(); }
  };
  addEventListener('pointerdown', (e) => {
    if (e.pointerType === 'touch') show(true);
    const el = e.target instanceof Element ? e.target.closest(KINDS) : null;
    if (!el || (e.pointerType === 'mouse' && e.button !== 0)) return;
    e.preventDefault();
    end(e);
    const h = el.dataset.stick !== undefined ? stick(el) : el.dataset.action !== undefined ? button(el) : look(el, e);
    held.set(e.pointerId, {...h, el});
    el.classList.add('held');
    try { el.setPointerCapture(e.pointerId); } catch { /* 이미 뗀 손가락 */ }
    h.move(e);
  }, {passive: false});
  addEventListener('pointermove', (e) => { held.get(e.pointerId)?.move(e); });
  addEventListener('pointerup', end);
  addEventListener('pointercancel', end);
  const all = () => { for (const id of [...held.keys()]) end({pointerId: id}); };
  addEventListener('blur', all);
  addEventListener('pagehide', all);
  document.addEventListener('visibilitychange', () => { if (document.hidden) all(); });
  addEventListener('contextmenu', (e) => { if (e.target instanceof Element && e.target.closest(KINDS)) e.preventDefault(); });
  // 손가락으로 밀 때 화면이 움직이거나 커지지 않게, 터치가 아닌 기기에서는 [data-touch]를 숨긴다
  const css = document.createElement('style');
  css.textContent = '[data-stick],[data-action],[data-look]{touch-action:none;user-select:none;-webkit-user-select:none;-webkit-touch-callout:none}html:not(.prism-touch) [data-touch]{display:none!important}';
  const show = (on) => { document.documentElement?.classList.toggle('prism-touch', on); };
  const ready = () => { document.documentElement.append(css); if (matchMedia('(pointer: coarse)').matches) show(true); };
  if (document.documentElement) ready(); else addEventListener('DOMContentLoaded', ready);
})
