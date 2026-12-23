// 게임 스크립트와 입력 표. 스크립트 글을 고치는 창은 editor-app/src/features/script에 있다
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'prism.script', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-script', title: '스크립트 명령·입력 표', order: 420,
      prefixes: ['script.', 'input.'], status: ['script.status', 'input.get'], refresh: ['history', 'engine'],
    }),
  ],
});
