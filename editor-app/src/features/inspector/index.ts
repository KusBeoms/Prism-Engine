// 인스펙터
import {defineFeature, EDITOR_API} from '@prism/editor';
import {inspectorPanel} from './inspector.js';

export default defineFeature({
  id: 'inspector', api: EDITOR_API,
  panels: [{id: 'inspector', title: '인스펙터', order: 40, create: inspectorPanel}],
});
