// 물리와 플레이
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
});
