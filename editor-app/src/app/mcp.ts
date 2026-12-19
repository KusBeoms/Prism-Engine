// 켜진 에디터에 MCP를 잇는다. AI 클라이언트가 띄운 mcp/server.mjs(stdio MCP)가 127.0.0.1 웹소켓을 열고,
// 이 페이지가 토큰으로 붙어 엔진 명령을 도구로 내놓는다. 도구를 부르면 같은 엔진 명령을 origin "mcp"로 부르므로
// 사람과 AI의 편집이 같은 되돌리기 기록에 쌓이고 화면에 바로 보인다. 읽기 전용·사람 확인 규칙은 엔진(mcp.set)이 지킨다.
import type {Engine} from './engine.js';

export interface BridgeTool {name: string; command: string; title: string; description: string; readonly: boolean; inputSchema: unknown}
type Msg =
  | {type: 'call'; id: number; tool: string; args: unknown}
  | {type: string; [k: string]: unknown};

/** 명령 이름 → 도구 이름(점을 _로) */
export const toolName = (command: string) => command.replace(/\./g, '_');

/** 엔진 명령 목록 → MCP 도구 목록. 사람만 부르는 명령은 빼고, 읽기 전용이면 읽는 명령만 */
export function toolsOf(engine: Pick<Engine, 'list'>, readOnly: boolean): BridgeTool[] {
  return engine.list()
    .filter((c) => !(c.schema as {'x-human-only'?: boolean})['x-human-only'])
    .filter((c) => !readOnly || !!c.schema['x-readonly'])
    .map((c) => {
      const {'x-readonly': ro, ...rest} = c.schema as unknown as Record<string, unknown>;
      const schema = Object.fromEntries(Object.entries({...rest, properties: rest.properties ?? {}}).filter(([k]) => !k.startsWith('x-')));
      return {name: toolName(c.name), command: c.name, title: String(rest.title ?? c.name),
        description: c.description + (ro ? '' : ' (상태를 바꾼다. edit_undo로 되돌릴 수 있다)'), readonly: !!ro, inputSchema: schema};
    });
}

/** 서버의 call 메시지 하나를 엔진 명령으로 바꿔 부르고 답을 만든다 */
export function handleCall(engine: Pick<Engine, 'list' | 'callAs'>, readOnly: boolean, msg: Msg): Msg | null {
  if (msg.type !== 'call') return null;
  const m = msg as {id: number; tool: string; args: unknown};
  const tool = toolsOf(engine, readOnly).find((t) => t.name === m.tool);
  if (!tool) return {type: 'result', id: m.id, ok: false, error: `${m.tool}: 없는 도구이거나 읽기 전용이라 막힌 도구`};
  const r = engine.callAs(tool.command, m.args ?? {}, 'mcp');
  return r.ok ? {type: 'result', id: m.id, ok: true, result: r.result} : {type: 'result', id: m.id, ok: false, error: r.error};
}

export type McpStatus = 'off' | 'connecting' | 'open' | 'closed';

export function connectMcp(engine: Engine, opts: {port: number; token: string; onStatus(s: McpStatus): void; reachable?(): Promise<boolean>}) {
  let ws: WebSocket | null = null, stopped = false, wait = 1000, timer: ReturnType<typeof setTimeout> | null = null;
  const readOnly = () => {
    const r = engine.tryCall('mcp.status');
    return r.ok ? !!(r.result as {readonly?: boolean}).readonly : false;
  };
  const send = (m: unknown) => {if (ws?.readyState === 1) ws.send(JSON.stringify(m));};
  const open = async () => {
    // 서버가 없으면 웹소켓을 열지 않고 3초 뒤 다시 본다(연결 실패가 콘솔을 채우지 않게)
    if (opts.reachable && !(await opts.reachable())) {
      opts.onStatus('closed');
      if (!stopped) timer = setTimeout(() => void open(), 3000);
      return;
    }
    if (stopped) return;
    opts.onStatus('connecting');
    ws = new WebSocket(`ws://127.0.0.1:${opts.port}/?token=${encodeURIComponent(opts.token)}`);
    ws.onopen = () => {wait = 1000; opts.onStatus('open'); send({type: 'hello', tools: toolsOf(engine, readOnly()), readOnly: readOnly(), engine: 'prism'});};
    ws.onmessage = (ev) => {
      let msg: Msg;
      try {msg = JSON.parse(String(ev.data));} catch {return;}
      const out = handleCall(engine, readOnly(), msg);
      if (out) send(out);
    };
    ws.onclose = () => {
      opts.onStatus('closed');
      if (!stopped) {timer = setTimeout(() => void open(), wait); wait = Math.min(wait * 2, 10000);}
    };
  };
  void open();
  return {
    /** 읽기 전용을 바꾼 뒤 도구 목록을 다시 보낸다 */
    refreshTools: () => send({type: 'tools', tools: toolsOf(engine, readOnly())}),
    close() {stopped = true; if (timer) clearTimeout(timer); ws?.close();},
  };
}
