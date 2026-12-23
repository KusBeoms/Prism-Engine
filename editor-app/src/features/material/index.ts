// 셰이더·재질
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'material', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-material', title: '셰이더·재질', order: 340, places: [{workspace: 'light', side: 'right', order: 30}],
      prefixes: ['shader.', 'material.', 'texlib.'], status: ['shader.list', 'texlib.status'],
    }),
  ],
});
