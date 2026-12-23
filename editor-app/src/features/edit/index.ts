// 편집 도구 창과 만들기 메뉴의 기본 도형
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'edit', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-edit', title: '편집 도구', order: 380,
      prefixes: ['transform.', 'align.', 'array.', 'curve.', 'layout.', 'mesh.', 'prefab.', 'selection.', 'cursor.', 'measure.', 'decal.', 'node.'], status: ['selection.get', 'cursor.get'],
    }),
  ],
  menus: [
    {menu: '만들기', label: '빈 노드', order: 100, command: 'scene.create', args: {shape: 'empty', name: '빈 노드'}},
    {menu: '만들기', label: '상자', order: 200, command: 'scene.create', args: {shape: 'box', name: '상자'}},
    {menu: '만들기', label: '구', order: 210, command: 'scene.create', args: {shape: 'sphere', name: '구'}},
    {menu: '만들기', label: '평면', order: 220, command: 'scene.create', args: {shape: 'plane', name: '평면'}},
    {menu: '만들기', label: '원기둥', order: 230, command: 'scene.create', args: {shape: 'cylinder', name: '원기둥'}},
    {menu: '만들기', label: '원뿔', order: 240, command: 'scene.create', args: {shape: 'cone', name: '원뿔'}},
    {menu: '만들기', label: '카메라', order: 310, command: 'scene.create', args: {shape: 'camera', name: '카메라'}},
    {menu: '만들기', label: '데칼', order: 330, command: 'scene.create', args: {shape: 'decal', name: '데칼'}},
  ],
});
