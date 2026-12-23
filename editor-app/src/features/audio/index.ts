// 소리
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {audioPanel} from './audio.js';

export default defineFeature({
  id: 'audio', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-audio', title: '소리', order: 280, places: [{workspace: 'anim', side: 'bottom', order: 30}],
      prefixes: ['audio.'], status: ['audio.info', 'audio.contact.info', 'audio.env.info', 'audio.ambience.info'], panel: audioPanel,
    }),
  ],
  menus: [{menu: '만들기', label: '소리', order: 320, command: 'scene.create', args: {shape: 'sound', name: '소리'}}],
});
