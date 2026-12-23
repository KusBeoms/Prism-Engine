// 에셋 브라우저
import {defineFeature, EDITOR_API} from '@prism/editor';
import {assetsPanel} from './assets.js';

export default defineFeature({
  id: 'assets', api: EDITOR_API,
  panels: [{id: 'project', title: '에셋', order: 50, create: assetsPanel}],
});
