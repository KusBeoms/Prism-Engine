// 메시 소켓
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'socket', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-socket', title: '메시 소켓', order: 290, places: [{workspace: 'anim', side: 'right', order: 10}],
      prefixes: ['socket.', 'attach.'], status: ['socket.list'],
    }),
  ],
});
