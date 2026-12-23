// 2D 화면(HTML·CSS·TS) 작업대와 작업 공간. 화면 목록·상태 값 창은 엔진 플러그인 쪽에 있다(engine/plugins/ui/editor)
import {defineFeature, EDITOR_API} from '@prism/editor';
import {uiBenchPanel} from './bench.js';
import {UiService} from './service.js';

export default defineFeature({
  id: 'ui', api: EDITOR_API,
  workspaces: [{id: 'ui', title: '2D 화면', order: 60, hide: ['outliner', 'project', 'console', 'history', 'inspector']}],
  panels: [{id: 'ui-bench', title: '2D 화면 작업대', order: 110, places: [{workspace: 'ui', side: 'center', order: 10}], create: uiBenchPanel}],
  // 뒷일: .ts → .js, 화면 파일을 씬과 같이 디스크에, AI가 부른 미리보기 그림
  activate(app) {
    const service = new UiService(app.engine()!, () => app.syncFiles(), app.notify);
    service.start();
    app.topics.on('history', () => service.onHistory());
  },
});
