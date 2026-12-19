// 게임 코드용 TS 클라이언트(engine/bindings/ts/prism.ts): 가짜 엔진으로 부르기·오류·그리기 방식 손잡이를 본다.
// 진짜 명령 정의와의 맞음은 tools/gen-api.mjs --check(CI)와 C++ 시험(editor_post_test)이 본다.
import {readFileSync} from 'node:fs';
import {describe, expect, it} from 'vitest';
import {createPrism, PrismError, RENDER_MODES} from '../engine/bindings/ts/prism.ts';

function fakeEngine() {
  const state = {mode: 'raster', quality: 'high'};
  const calls = [];
  return {
    calls,
    call(name, args, origin) {
      calls.push({name, args, origin});
      if (name === 'render.mode') {
        if (args.mode !== undefined) {
          if (!RENDER_MODES.includes(args.mode)) return {ok: false, error: `없는 그리기 방식: ${args.mode}`};
          state.mode = args.mode;
        }
        const blocked = state.quality === 'web' || state.quality === 'low';
        const r = {mode: state.mode, active: blocked ? 'raster' : state.mode, quality: state.quality};
        if (r.active !== r.mode) r.reason = '품질 단계';
        return {ok: true, result: r};
      }
      if (name === 'render.quality') {state.quality = args.profile; return {ok: true, result: {quality: {name: args.profile}}};}
      return {ok: false, error: '모르는 명령'};
    },
  };
}

describe('게임 코드용 Prism 클라이언트', () => {
  it('세 그리기 방식을 고르고, 품질 단계가 막으면 active와 이유를 돌려준다', () => {
    const eng = fakeEngine();
    const prism = createPrism(eng);
    expect(prism.render.mode()).toEqual({mode: 'raster', active: 'raster', quality: 'high'});
    expect(prism.render.setMode('raytracing').active).toBe('raytracing');
    expect(prism.render.setMode('path_tracing').mode).toBe('path_tracing');
    prism.render.setQuality('web');
    const s = prism.render.mode();
    expect(s.active).toBe('raster');
    expect(s.reason).toBeTruthy();
    // 게임 코드가 부른 것은 "script"로 기록된다
    expect(eng.calls.every((c) => c.origin === 'script')).toBe(true);
  });
  it('실패는 call이 PrismError로 던지고 tryCall은 값으로 돌려준다', () => {
    const prism = createPrism(fakeEngine());
    expect(() => prism.call('render.mode', {mode: 'rt_v1'})).toThrow(PrismError);
    expect(prism.tryCall('render.mode', {mode: 'rt_v1'})).toEqual({ok: false, error: '없는 그리기 방식: rt_v1'});
  });
  it('만든 API 정의에 그리기 방식 세 가지만 있고 예전 칸은 없다', () => {
    const api = JSON.parse(readFileSync(new URL('../docs/api/prism-api.json', import.meta.url), 'utf8'));
    const mode = api.commands.find((c) => c.name === 'render.mode');
    expect(mode.schema.properties.mode.enum).toEqual(RENDER_MODES);
    const settings = api.commands.find((c) => c.name === 'render.settings').schema.properties;
    expect(settings.mode.enum).toEqual(RENDER_MODES);
    for (const old of ['raytracing', 'rt_pixel_gi', 'path_trace', 'rt_shadows']) expect(settings[old]).toBeUndefined();
    // MCP 도구 이름 규칙
    for (const c of api.commands) expect(c.tool).toBe(c.name.replaceAll('.', '_'));
  });
});
