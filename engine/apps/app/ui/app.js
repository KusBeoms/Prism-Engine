// 표본 화면 스크립트. window.prism은 엔진이 문서보다 먼저 넣는다.
const $ = (id) => document.getElementById(id);
window.prism.on('frame', (f) => {
  $('fps').textContent = f.fps.toFixed(0);
  $('ms').textContent = `${f.frame_ms.toFixed(2)} ms`;
  $('size').textContent = `${f.width}×${f.height}`;
});
// 게임 상태 값: 엔진(게임 코드·에디터·MCP)이 ui.state.set으로 넣는다. 예: ui_state_set {"key":"score","value":10}
window.prism.on('state', (changed) => {
  if ('score' in changed) $('score').textContent = String(changed.score);
});
$('reset').addEventListener('click', () => window.prism.call('viewer.camera.reset'));
$('stats').addEventListener('click', async () => {
  const out = $('out');
  try {
    out.textContent = JSON.stringify(await window.prism.call('viewer.stats'), null, 2);
  } catch (e) {
    out.textContent = String(e);
  }
  out.hidden = false;
});
