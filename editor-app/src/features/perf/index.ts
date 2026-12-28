// 성능: 그래프, 명령 창, 작업 공간, 위 띠의 최대 FPS 단추
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {perfGraphPanel} from './graph.js';
import {maxFpsButton} from './rate.js';

export default defineFeature({
  id: 'perf', api: EDITOR_API,
  titlebar: maxFpsButton,
  workspaces: [{id: 'perf', title: '성능', order: 50}],
  panels: [
    {id: 'v-perf', title: '성능 그래프', order: 100, places: [{workspace: 'perf', side: 'right', order: 10}], create: perfGraphPanel},
    commandPanel({
      id: 'f-perf', title: '성능', order: 330, places: [{workspace: 'perf', side: 'right', order: 20}],
      prefixes: ['perf.'], status: ['perf.rate', 'perf.stats', 'perf.memory', 'perf.slow'], refresh: ['nodes', 'history'],
    }),
  ],
});
