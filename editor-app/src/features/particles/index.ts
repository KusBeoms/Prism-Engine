// 입자
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {particlePanel} from './particles.js';

export default defineFeature({
  id: 'particles', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-fx', title: '입자', order: 230, places: [{workspace: 'anim', side: 'bottom', order: 40}],
      prefixes: ['particles.'], status: ['particles.info'], panel: particlePanel,
    }),
  ],
  menus: [{menu: '만들기', label: '입자 방출기', order: 360, command: 'scene.create', args: {shape: 'particle_emitter', name: '입자 방출기'}}],
});
