// 예제: 게임 코드에서 그리기 방식 세 가지를 고른다. 타입 검사(npm run typecheck)가 이 파일도 본다.
import {createPrism, prismFromWasm, RENDER_MODES, type Prism, type PrismTransport, type RenderMode} from '../prism.js';
import type {PrismWasmModule} from '../../../../editor/native-bridge.js';

/** 설정 화면의 "그래픽" 고르기: 끔(래스터) · 레이트레이싱 · 경로 추적 */
export function applyGraphicsOption(prism: Prism, mode: RenderMode): string {
  const state = prism.render.setMode(mode);
  // 품질 단계(web·low)가 막으면 실제 방식(active)이 raster이고, 이유가 reason에 있다
  return state.active === state.mode ? `그리기: ${state.active}` : `그리기: ${state.active} (${state.reason ?? ''})`;
}

/** 웹: createPrismViewer()로 띄운 WASM 엔진 모듈에서 */
export function fromViewer(module: PrismWasmModule): void {
  const prism = prismFromWasm(module);
  prism.render.setQuality('high');            // 브라우저 기본(web) 품질은 레이트레이싱을 끈다
  applyGraphicsOption(prism, 'raytracing');
  // 아무 명령이나 이름·인자 자동완성으로 부른다
  prism.call('render.settings', {exposure_ev: 0.5, rt_ao_rays: 4});
  const r = prism.tryCall('render.mode', {mode: 'path_tracing'});
  if (!r.ok) console.warn(r.error);
}

/** 테스트나 다른 호스트: 명령을 부르는 함수만 있으면 된다 */
export function fromTransport(transport: PrismTransport): Prism {
  const prism = createPrism(transport);
  for (const mode of RENDER_MODES) applyGraphicsOption(prism, mode);
  return prism;
}
