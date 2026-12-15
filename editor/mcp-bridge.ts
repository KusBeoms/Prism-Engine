// 브라우저 쪽 MCP 다리. mcp/server.mjs(Node, stdio MCP)와 localhost WebSocket으로 이어져
// 에이전트의 도구 호출을 엔진 명령으로 바꿔 부른다. 사람이 누르는 에디터 버튼과 같은 명령, 같은 되돌리기 기록이다.
import type {CommandRegistry} from '../kernel/commands.js';
import {toolName} from '../kernel/commands.js';

export interface BridgeTool {name: string; command: string; title: string; description: string; readonly: boolean; inputSchema: unknown}

/** 명령 목록 → MCP 도구 목록. 이름은 점을 _로 바꾼 것이다. */
export function toolsOf(commands: CommandRegistry, readOnly: boolean): BridgeTool[] {
  return commands.list().filter(c => !readOnly || c.readonly).map(c => ({
    name: toolName(c.name), command: c.name, title: c.title,
    description: c.description + (c.readonly ? '' : ' (상태를 바꾼다. history_undo로 되돌릴 수 있다)'),
    readonly: c.readonly, inputSchema: c.schema,
  }));
}

export type BridgeMsg =
  | {type: 'hello'; tools: BridgeTool[]; readOnly: boolean; engine: string}
  | {type: 'call'; id: number; tool: string; args: unknown}
  | {type: 'result'; id: number; ok: boolean; result?: unknown; error?: string}
  | {type: 'tools'; tools: BridgeTool[]};

/** 서버에서 온 메시지 하나를 처리하고 돌려보낼 메시지를 만든다(소켓과 떼어 테스트하려고). */
export function handleBridgeMessage(commands: CommandRegistry, readOnly: boolean, msg: BridgeMsg): BridgeMsg | null {
  if (msg.type !== 'call') return null;
  const tool = toolsOf(commands, readOnly).find(t => t.name === msg.tool);
  if (!tool) return {type: 'result', id: msg.id, ok: false, error: readOnly ? `${msg.tool}: 없는 도구이거나 읽기 전용 모드에서 막힌 도구` : `${msg.tool}: 없는 도구`};
  const r = commands.execute(tool.command, msg.args ?? {}, 'mcp');
  return r.ok ? {type: 'result', id: msg.id, ok: true, result: r.result} : {type: 'result', id: msg.id, ok: false, error: r.error};
}

export interface BridgeOptions {
  /** 기본 ws://127.0.0.1:7357 */
  url?: string;
  /** 서버가 시작할 때 찍어 준 세션 토큰 */
  token: string;
  readOnly?: boolean;
  onStatus?: (s: 'connecting' | 'open' | 'closed') => void;
}

export function connectMcpBridge(commands: CommandRegistry, opts: BridgeOptions) {
  const base = opts.url ?? 'ws://127.0.0.1:7357';
  const readOnly = !!opts.readOnly;
  let ws: WebSocket | null = null, stopped = false, wait = 500, timer: ReturnType<typeof setTimeout> | null = null;
  const send = (m: BridgeMsg) => ws?.readyState === 1 && ws.send(JSON.stringify(m));
  const open = () => {
    opts.onStatus?.('connecting');
    ws = new WebSocket(`${base}/?token=${encodeURIComponent(opts.token)}`);
    ws.onopen = () => {wait = 500; opts.onStatus?.('open'); send({type: 'hello', tools: toolsOf(commands, readOnly), readOnly, engine: 'prism'});};
    ws.onmessage = ev => {
      let msg: BridgeMsg;
      try {msg = JSON.parse(String(ev.data));} catch {return;}
      const out = handleBridgeMessage(commands, readOnly, msg);
      if (out) send(out);
    };
    ws.onclose = () => {
      opts.onStatus?.('closed');
      if (!stopped) {timer = setTimeout(open, wait); wait = Math.min(wait * 2, 10000);}
    };
  };
  open();
  return {
    /** 플러그인을 더하거나 뺀 뒤 도구 목록을 다시 보낸다. */
    refreshTools: () => send({type: 'tools', tools: toolsOf(commands, readOnly)}),
    close() {stopped = true; if (timer) clearTimeout(timer); ws?.close();},
  };
}
