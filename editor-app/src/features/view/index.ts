// 3D 뷰와 플레이 뷰
import {defineFeature, EDITOR_API} from '@prism/editor';
import {playPanel, scenePanel} from './panels.js';

export default defineFeature({
  id: 'view', api: EDITOR_API,
  panels: [
    {id: 'scene', title: '3D 뷰', order: 10, create: scenePanel},
    {id: 'play', title: '플레이 뷰', order: 20, create: playPanel},
  ],
});
