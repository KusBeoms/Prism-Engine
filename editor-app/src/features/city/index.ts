// 도시·지형과 도시 작업 공간
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {cityPanel} from './city.js';

export default defineFeature({
  id: 'city', api: EDITOR_API,
  workspaces: [{id: 'city', title: '도시', order: 20}],
  panels: [
    commandPanel({
      id: 'f-city', title: '도시·지형', order: 310, places: [{workspace: 'city', side: 'right', order: 10}],
      prefixes: ['city.', 'terrain.', 'place.'], status: ['city.info'], panel: cityPanel,
    }),
  ],
});
