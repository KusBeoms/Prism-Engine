// 온라인 게임의 웹소켓. 브라우저 판(editor-app/src/player/runtime.ts)과 네이티브 앱의 웹뷰(main_native.cpp)가 같은 글을 쓴다.
// 주소와 글은 모두 엔진의 net.pump가 정하고, 여기서는 옮기기만 한다. pump(args)는 결과나 그 Promise를 준다.
// 돌려준 함수를 프레임마다 부른다. stop을 넣어 부르면 끊는다.
export const prismNet = (pump) => {
  let socket = null, events = [], hello = '', on = false, busy = false, last = -1e9;
  const drop = () => {
    const s = socket;
    socket = null;
    if (s) { s.onopen = s.onmessage = s.onclose = s.onerror = null; s.close(); }
  };
  const open = (url) => {
    drop();
    let opened = false, s;
    try { s = socket = new WebSocket(url); } catch (e) { events.push(['close', '서버를 열 수 없음: ' + e.message]); return; }
    s.onopen = () => { opened = true; events.push(['open']); s.send(hello); };
    s.onmessage = (e) => { if (typeof e.data === 'string') events.push(['text', e.data]); };
    s.onclose = () => { socket = null; events.push(['close', opened ? '연결이 끊김' : '서버에 닿지 못함']); };
  };
  const done = (r) => {
    busy = false;
    if (!r) return;
    on = r.on;
    if (r.close) drop();
    if (r.open) { hello = r.hello; open(r.open); }
    if (socket && socket.readyState === 1) for (const t of r.send) socket.send(t);
  };
  return (stop) => {
    if (stop === true) return drop();
    const now = performance.now();
    if (busy || (!on && !events.length && now - last < 200)) return;
    last = now;
    busy = true;
    const args = {in: events};
    events = [];
    const r = pump(args);
    if (r && typeof r.then === 'function') r.then(done, () => { busy = false; }); else done(r);
  };
};
