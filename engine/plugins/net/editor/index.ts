// 온라인: 게임 서버 주소, 방과 연결의 모습, 느린 연결 흉내. 웹소켓은 플레이 화면(editor-app/src/player/runtime.ts)이 연다
import {commandPanel, defineFeature, EDITOR_API, h} from '@prism/editor';

export default defineFeature({
  id: 'prism.net', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-net', title: '온라인', order: 425, prefixes: ['net.'], status: ['net.info'], refresh: ['history', 'engine'],
      extra: (_ctx, refresh) => {
        const now = h('button', {type: 'button'}, '지금 상태 보기');
        now.addEventListener('click', refresh);
        return h('div', {}, h('p', {class: 'pr-empty'}, '시험할 때는 저장소에서 node net/relay.mjs를 켜고 서버 주소를 ws://localhost:7777로 정합니다.'), now);
      },
    }),
  ],
});
