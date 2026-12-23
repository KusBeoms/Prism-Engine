// 엔진 플러그인 관리
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'plugins', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-plugin', title: '플러그인', order: 350,
      prefixes: ['plugin.'], status: ['plugin.list'],
    }),
  ],
});
