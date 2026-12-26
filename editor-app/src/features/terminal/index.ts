// 터미널: 지금 프로젝트 폴더의 셸. Claude Code, Codex 같은 AI CLI를 에디터 옆에 띄우고, AI 도구에 MCP를 잇는다
import {defineFeature, EDITOR_API, h, icon} from '@prism/editor';
import {connectPanel} from './connect.js';
import {terminalPanel} from './terminal.js';

export default defineFeature({
  id: 'terminal', api: EDITOR_API,
  panels: [
    {id: 'terminal', title: '터미널', order: 60, dock: 'right', when: (app) => !!app.terminal, create: terminalPanel},
    {id: 'ai-connect', title: 'AI 연결', order: 61, when: (app) => !!app.aiTools, create: connectPanel},
  ],
  menus: [{menu: '도움말', label: 'AI 도구 연결(MCP)…', order: 110, panel: 'ai-connect', when: (app) => !!app.aiTools}],
  titlebar(app) {
    if (!app.terminal) return null;
    const b = h('button', {class: 'pr-ibtn', title: '터미널 (프로젝트 폴더에서 AI CLI 띄우기)', onclick: () => app.showPanel('terminal')}, icon('terminal'));
    b.setAttribute('aria-label', '터미널');
    return b;
  },
});
