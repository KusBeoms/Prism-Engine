// 3D 뷰와 플레이 뷰(자리)
import {h, viewContextMenu, type EditorApp, type PanelView} from '@prism/editor';
import {viewToolbar} from './viewtools.js';

export function scenePanel(ctx: EditorApp): PanelView {
  const {canvas, message, game} = ctx.view;
  const view = h('div', {class: 'pr-view'}, canvas, game, message);
  // 카메라 자리(셀·월드 좌표)는 상태 줄에 보인다
  const tools = viewToolbar(ctx, canvas, (s) => window.dispatchEvent(new CustomEvent('prism:camera', {detail: s})));
  const root = h('div', {class: 'pr-view-wrap'}, tools.el, view);
  // 캔버스는 하나를 계속 쓰므로 창을 닫을 때 듣기를 끊는다(안 끊으면 작업 공간을 바꿀 때마다 겹쳐 에셋이 여러 번 놓인다)
  const off = new AbortController();
  const {signal} = off;
  viewContextMenu(canvas, () => ctx.engine(), signal);
  // 뷰를 누르면 키가 엔진으로 간다(엔진은 캔버스 포커스일 때만 키를 받는다)
  canvas.addEventListener('pointerdown', () => canvas.focus(), {signal});
  // 에셋 브라우저의 메시·프리팹을 3D 뷰에 놓기
  canvas.addEventListener('dragover', (e) => {if (e.dataTransfer?.types.includes('application/x-prism-asset')) e.preventDefault();}, {signal});
  canvas.addEventListener('drop', (e) => {
    const id = e.dataTransfer?.getData('application/x-prism-asset');
    if (!id || e.dataTransfer?.getData('application/x-prism-asset-kind') === 'material') return;
    e.preventDefault();
    const r = ctx.engine()?.tryCall('asset.place', {id});
    if (r && !r.ok) console.warn(`asset.place: ${r.error}`);
  }, {signal});
  return {element: root, dispose: () => {off.abort(); tools.dispose();}};
}

export function playPanel(): PanelView {
  return {element: h('div', {class: 'pr-empty'}, '플레이 카메라 화면은 다음 단계에서 붙입니다. 지금은 3D 뷰에서 플레이하세요.')};
}
