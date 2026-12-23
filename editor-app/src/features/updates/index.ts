// 앱 자동 업데이트: 위 띠의 새 버전 단추와 업데이트 창. 받고 바꿔 끼우는 일은 Electron main이 한다(src/main/updater.ts)
import {defineFeature, EDITOR_API} from '@prism/editor';
import {updateButton, updatePanel} from './updates.js';

export default defineFeature({
  id: 'updates', api: EDITOR_API,
  titlebar: updateButton,
  panels: [{id: 'updates', title: '업데이트', menu: false, create: updatePanel}],
  menus: [{menu: '도움말', label: '업데이트 확인…', order: 200, when: (app) => !!app.updates, action: (app) => {
    app.showPanel('updates');
    app.updates?.check();
  }}],
});
