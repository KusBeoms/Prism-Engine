// 설정·단축키·복구
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';

export default defineFeature({
  id: 'settings', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-settings', title: '설정·단축키·복구', order: 400,
      prefixes: ['settings.', 'keymap.', 'help.', 'file.status', 'file.autosave', 'file.recover', 'log.clear'], status: ['settings.get', 'file.status'],
    }),
  ],
  menus: [{menu: '도움말', label: '설정·단축키', order: 190, panel: 'f-settings'}],
});
