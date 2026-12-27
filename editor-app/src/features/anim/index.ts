// 애니메이션: 타임라인, 상태 기계, 표정, 명령 창, 작업 공간
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {facePanel} from './face.js';
import {graphPanel} from './graph.js';
import {timelinePanel} from './timeline.js';

export default defineFeature({
  id: 'anim', api: EDITOR_API,
  workspaces: [{id: 'anim', title: '애니메이션', order: 40}],
  panels: [
    {id: 'v-timeline', title: '타임라인', order: 80, places: [{workspace: 'anim', side: 'bottom', order: 10}], create: timelinePanel},
    {id: 'v-anim-graph', title: '상태 기계', order: 81, places: [{workspace: 'anim', side: 'bottom', order: 12}], create: graphPanel},
    {id: 'v-face', title: '표정', order: 82, prefixes: ['morph.'], places: [{workspace: 'anim', side: 'bottom', order: 14}], create: facePanel},
    commandPanel({
      id: 'f-anim', title: '애니메이션', order: 270, places: [{workspace: 'anim', side: 'bottom', order: 20}],
      prefixes: ['anim.'], status: ['anim.info'],
    }),
  ],
});
