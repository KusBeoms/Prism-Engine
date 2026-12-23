// 게임의 2D 화면 목록과 게임 상태 값. 빌드한 앱(prism_app)이 같은 명령으로 웹뷰에 띄운다
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'prism.ui', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-ui', title: '2D 화면', order: 410, places: [{workspace: 'ui', side: 'right', order: 10}],
      prefixes: ['ui.screen.', 'ui.state.'], status: ['ui.screen.list', 'ui.state.get'], refresh: ['history', 'engine'],
    }),
  ],
});
