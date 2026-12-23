// 길 찾기·군중
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'nav', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-nav', title: '길 찾기·군중', order: 300,
      prefixes: ['nav.'], status: ['nav.info', 'nav.sim.info'],
    }),
  ],
});
