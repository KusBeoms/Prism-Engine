// 월드 셀: 셀 지도와 명령 창
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {cellMapPanel} from './cell-map.js';

export default defineFeature({
  id: 'world', api: EDITOR_API,
  panels: [
    {id: 'v-cells', title: '셀 지도', order: 90, places: [{workspace: 'city', side: 'bottom', order: 10}], create: cellMapPanel},
    commandPanel({
      id: 'f-world', title: '월드 셀', order: 320, places: [{workspace: 'city', side: 'right', order: 20}],
      prefixes: ['world.'], status: ['world.cells'],
    }),
  ],
});
