// 물리와 플레이, 천과 밧줄 만들기
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {layerPanel} from './layers.js';

export default defineFeature({
  id: 'physics', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-physics', title: '물리', order: 260,
      prefixes: ['physics.', 'play.'], status: ['physics.info', 'play.state'], panel: layerPanel,
    }),
  ],
  menus: [
    {menu: '만들기', label: '천', order: 390, command: 'scene.create', args: {shape: 'cloth', name: '천'}},
    {menu: '만들기', label: '밧줄', order: 391, command: 'scene.create', args: {shape: 'rope', name: '밧줄'}},
  ],
});
