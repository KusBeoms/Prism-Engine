// 불·폭발·자국
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {firePanel} from './fire.js';

export default defineFeature({
  id: 'fire', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-fire', title: '불·폭발·자국', order: 250, places: [{workspace: 'anim', side: 'bottom', order: 60}],
      prefixes: ['fx.', 'fire.'], status: ['fx.info'], panel: firePanel,
    }),
  ],
  menus: [{menu: '만들기', label: '불 영역', order: 380, command: 'scene.create', args: {shape: 'fire', name: '불 영역'}}],
});
