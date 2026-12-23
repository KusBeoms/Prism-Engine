// 씬 목록
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'scenes', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-scenes', title: '씬 목록', order: 390,
      prefixes: ['scene.list', 'scene.new', 'scene.open', 'scene.clone', 'scene.remove'], status: ['scene.list'],
    }),
  ],
});
