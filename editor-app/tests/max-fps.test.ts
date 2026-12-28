import {afterEach, describe, expect, it, vi} from 'vitest';
import type {EditorApp} from '../src/api/index.js';
import {maxFpsButton, rateText, type Rate} from '../src/features/perf/rate.js';

const rate = (o: Partial<Rate> = {}): Rate => ({fps: 143.4, frame_ms: 6.97, cpu_ms: 3.1, gpu_ms: 5.94, gpu_supported: true, uncapped: true, can_uncap: true, ...o});

/** perf.rate와 perf.uncap만 아는 엔진 */
function fake(can: boolean) {
  const st = {on: false, calls: [] as string[], notes: [] as string[]};
  const engine = {tryCall(name: string, args?: {on: boolean}) {
    st.calls.push(name);
    if (name === 'perf.rate') return {ok: true, result: rate({uncapped: st.on, can_uncap: can, fps: st.on ? 143.4 : 60})};
    if (args!.on && !can) return {ok: false, error: '풀 수 없음'};
    st.on = args!.on;
    return {ok: true, result: {uncapped: st.on}};
  }};
  const app = {engine: () => engine, topics: {on: () => () => {}}, notify: (_l: string, m: string) => st.notes.push(m)} as unknown as EditorApp;
  return {st, app};
}

describe('최대 FPS 단추', () => {
  afterEach(() => {vi.useRealTimers();});

  it('누르면 제한을 풀고 FPS를 보이고, 다시 누르면 둘 다 끈다', () => {
    vi.useFakeTimers();
    const {st, app} = fake(true);
    const b = maxFpsButton(app);
    expect([b.textContent, b.getAttribute('aria-pressed'), st.on]).toEqual(['최대 FPS', 'false', false]);
    b.click();
    expect([b.textContent, b.getAttribute('aria-pressed'), st.on]).toEqual(['143 FPS7.0 ms', 'true', true]);
    expect(b.title).toContain('CPU 3.1 ms · GPU 5.9 ms');
    b.click();
    expect([b.textContent, b.getAttribute('aria-pressed'), st.on]).toEqual(['최대 FPS', 'false', false]);
    st.on = true;  // AI가 켰다
    vi.advanceTimersByTime(500);
    expect(b.getAttribute('aria-pressed')).toBe('true');
  });

  it('제한을 못 푸는 엔진에서는 최대라고 하지 않는다', () => {
    const {st, app} = fake(false);
    const b = maxFpsButton(app);
    b.click();
    expect(b.classList.contains('capped')).toBe(true);
    expect(b.textContent).toContain('60 FPS');
    expect(b.title).toContain('최대 FPS가 아니다');
    expect(st.notes).toEqual(['풀 수 없음']);
    b.click();
    expect(b.getAttribute('aria-pressed')).toBe('false');
  });

  it('막 켰거나 느릴 때, GPU 시간을 못 잴 때', () => {
    expect(rateText(rate({fps: 0, frame_ms: 0}))).toMatchObject({fps: '재는 중…', ms: ''});
    expect(rateText(rate({fps: 7.44})).fps).toBe('7.4 FPS');
    expect(rateText(rate({gpu_supported: false})).title).toContain('GPU 잴 수 없음');
  });
});
