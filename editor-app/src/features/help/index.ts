// 도움말
import {defineFeature, EDITOR_API} from '@prism/editor';
import {helpPanel} from './help.js';

export default defineFeature({
  id: 'help', api: EDITOR_API,
  panels: [{id: 'help', title: '도움말', menu: false, create: helpPanel}],
  menus: [{menu: '도움말', label: '에디터 도움말', order: 100, panel: 'help'},
    {menu: '도움말', label: '로그 폴더 열기', order: 210, when: (app) => !!app.openLogs, action: (app) => app.openLogs?.()}],
});
