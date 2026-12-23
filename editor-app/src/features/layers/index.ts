// 레이어
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'layers', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-layer', title: '레이어', order: 360,
      prefixes: ['layer.'], status: ['layer.list'],
    }),
  ],
});
