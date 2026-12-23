// 애니메이션: 타임라인, 명령 창, 작업 공간
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {timelinePanel} from './timeline.js';

export default defineFeature({
  id: 'anim', api: EDITOR_API,
  workspaces: [{id: 'anim', title: '애니메이션', order: 40}],
  panels: [
    {id: 'v-timeline', title: '타임라인', order: 80, places: [{workspace: 'anim', side: 'bottom', order: 10}], create: timelinePanel},
    commandPanel({
      id: 'f-anim', title: '애니메이션', order: 270, places: [{workspace: 'anim', side: 'bottom', order: 20}],
      prefixes: ['anim.'], status: ['anim.info'],
    }),
  ],
});
