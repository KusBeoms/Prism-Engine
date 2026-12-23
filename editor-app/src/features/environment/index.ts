// 환경·날씨
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {environmentPanel} from './environment.js';

export default defineFeature({
  id: 'environment', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-env', title: '환경·날씨', order: 220, places: [{workspace: 'light', side: 'right', order: 20}],
      prefixes: ['time.', 'weather.', 'wind.', 'environment.'], status: ['time.get', 'weather.get', 'wind.get'], panel: environmentPanel,
    }),
  ],
  menus: [{menu: '만들기', label: '날씨 구역', order: 350, command: 'scene.create', args: {shape: 'weather_zone', name: '날씨 구역'}}],
});
