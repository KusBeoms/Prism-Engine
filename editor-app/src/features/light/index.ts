// 광원·그리기와 조명 작업 공간
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {renderPanel} from './light.js';

export default defineFeature({
  id: 'light', api: EDITOR_API,
  workspaces: [{id: 'light', title: '조명', order: 30}],
  panels: [
    commandPanel({
      id: 'f-light', title: '광원·그리기', order: 210, places: [{workspace: 'light', side: 'right', order: 10}],
      prefixes: ['light.', 'render.', 'probe.', 'post.'], status: ['render.mode', 'light.list', 'render.info', 'probe.info'], panel: renderPanel,
    }),
  ],
  menus: [
    {menu: '만들기', label: '광원', order: 300, command: 'scene.create', args: {shape: 'light', name: '광원'}},
    // 서 있는 판 거울: 노드 +Y가 비추는 쪽이라 X로 90도 세운다 (자연현상 4R)
    {menu: '만들기', label: '거울', order: 390, command: 'scene.create', args: {name: '거울', shape: 'plane', components: {
      transform: {rotation: [90, 0, 0], scale: [2, 1, 3]}, mesh: {shape: 'plane', mirror: true}}}},
  ],
});
