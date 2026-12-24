// 앱으로 내보내기: 게임 설정(이름·아이콘·첫 씬·창)과 대상을 고르는 창. 설정은 엔진 명령이라 되돌리기가 되고 프로젝트에 저장된다.
// 앱을 만드는 일은 Electron main(editor-app/src/export)이 한다. AI가 game.export로 부탁하면 이 창이 열린다.
import {defineFeature, EDITOR_API} from '@prism/editor';
import {exportPanel, watchRequests} from './export.js';

export default defineFeature({
  id: 'prism.game', api: EDITOR_API,
  panels: [{id: 'game-export', title: '앱으로 내보내기', order: 430, prefixes: ['game.'], create: exportPanel}],
  menus: [{menu: '파일', label: '앱으로 내보내기…', order: 100, panel: 'game-export', needs: 'engine'}],
  activate: watchRequests,
});
