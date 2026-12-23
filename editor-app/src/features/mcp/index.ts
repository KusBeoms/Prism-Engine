// MCP: 연결 상태와 AI 요청 확인
import {commandPanel, defineFeature, EDITOR_API} from '@prism/editor';
import {mcpPendingBox} from './pending.js';

export default defineFeature({
  id: 'mcp', api: EDITOR_API,
  panels: [
    commandPanel({
      id: 'f-mcp', title: 'MCP', order: 370, places: [{workspace: 'perf', side: 'right', order: 30}],
      prefixes: ['mcp.'], status: ['mcp.status', 'mcp.activity'], refresh: ['nodes', 'history', 'log'], extra: mcpPendingBox,
    }),
  ],
});
