// 기록·알림과 되돌리기 기록
import {defineFeature, EDITOR_API} from '@prism/editor';
import {consolePanel, historyPanel} from './records.js';

export default defineFeature({
  id: 'records', api: EDITOR_API,
  panels: [
    {id: 'console', title: '기록·알림', order: 60, create: consolePanel},
    {id: 'history', title: '되돌리기 기록', order: 70, create: historyPanel},
  ],
});
