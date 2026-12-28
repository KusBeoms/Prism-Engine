// 위 띠의 최대 FPS 단추: 누르면 프레임 제한을 풀고(perf.uncap) 초당 프레임을 보인다(perf.rate). 다시 누르면 둘 다 끈다.
// AI(MCP)나 명령 창이 켜고 꺼도 따라간다. 켠 상태는 엔진에 있고 저장하지 않는다: 에디터를 다시 켜면 꺼져 있다.
import {h, icon, type EditorApp} from '@prism/editor';

export interface Rate {fps: number; frame_ms: number; cpu_ms: number; gpu_ms: number; gpu_supported: boolean; uncapped: boolean; can_uncap: boolean}

const OFF = '최대 FPS 보기\n프레임 제한을 풀고 초당 프레임을 보인다. 게임 빠르기는 그대로다. 켜 둔 동안 전기를 더 쓴다';
const fixed = (v: number) => v.toFixed(v < 10 ? 1 : 0);

/** 단추에 보일 글과 설명 */
export function rateText(r: Rate): {fps: string; ms: string; title: string} {
  const ms = r.fps > 0 ? `${r.frame_ms.toFixed(1)} ms` : '';
  return {
    fps: r.fps > 0 ? `${fixed(r.fps)} FPS` : '재는 중…', ms,
    title: [r.uncapped ? '프레임 제한을 풀고 잰 최대 FPS (엔진이 끝까지 그린 프레임)' : '이 엔진은 제한을 풀 수 없어 화면 주사율까지만 나온다. 최대 FPS가 아니다',
      ms && `한 프레임 ${ms}`, r.fps > 0 && `CPU ${r.cpu_ms.toFixed(1)} ms · GPU ${r.gpu_supported ? `${r.gpu_ms.toFixed(1)} ms` : '잴 수 없음'}`,
      '누르면 원래대로 돌아간다'].filter(Boolean).join('\n'),
  };
}

export function maxFpsButton(app: EditorApp): HTMLElement {
  const fps = h('b'), ms = h('span');
  const b = h('button', {class: 'pr-fps'}, icon('gauge'), fps, ms);
  let shown = false;  // 제한을 못 푸는 엔진에서도 FPS는 보인다
  const draw = () => {
    const r = app.engine()?.tryCall('perf.rate');
    const rate = r?.ok ? r.result as Rate : null;
    b.disabled = !rate;
    const on = !!rate && (rate.uncapped || shown);
    const t = on ? rateText(rate) : {fps: '최대 FPS', ms: '', title: OFF};
    if (fps.textContent !== t.fps) fps.textContent = t.fps;
    if (ms.textContent !== t.ms) ms.textContent = t.ms;
    if (b.title !== t.title) b.title = t.title;
    b.setAttribute('aria-pressed', String(on));
    b.classList.toggle('capped', on && !rate.uncapped);
  };
  b.addEventListener('click', () => {
    const on = b.getAttribute('aria-pressed') !== 'true';
    const r = app.engine()?.tryCall('perf.uncap', {on});
    shown = on;
    if (r && !r.ok) app.notify('warn', r.error);
    draw();
  });
  b.setAttribute('aria-label', '최대 FPS 보기');
  setInterval(draw, 500);  // 엔진도 0.5초마다 새로 잰다. 다른 자리(MCP)에서 켠 것은 토픽이 오지 않는다
  app.topics.on('engine', draw);
  draw();
  return b;
}
