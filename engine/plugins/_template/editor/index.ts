// 에디터 화면. 빌드가 engine/plugins/<이름>/editor/index.ts를 찾아 붙인다(등록하는 곳이 따로 없다).
// 명령 앞부분만 적으면 상태 값과 명령 칸이 있는 창이 된다. 직접 그린 창·메뉴·작업 공간은 docs/guide/editor-features.md
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'prism.template', api: EDITOR_API,
  panels: [commandPanel({id: 'prism.template', title: 'prism.template', prefixes: ['template.'], status: []})],
});
