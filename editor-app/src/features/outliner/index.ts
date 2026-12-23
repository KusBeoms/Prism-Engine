// 아웃라이너
import {defineFeature, EDITOR_API} from '@prism/editor';
import {outlinerPanel} from './outliner.js';

export default defineFeature({
  id: 'outliner', api: EDITOR_API,
  panels: [{id: 'outliner', title: '아웃라이너', order: 30, create: outlinerPanel}],
});
