// 물
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {waterPanel} from './water.js';

export default defineFeature({
  id: 'water', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-water', title: '물', order: 240, places: [{workspace: 'anim', side: 'bottom', order: 50}],
      prefixes: ['water.'], status: ['water.info'], panel: waterPanel,
    }),
  ],
  menus: [{menu: '만들기', label: '물', order: 370, command: 'scene.create', args: {shape: 'water', name: '물'}}],
});
