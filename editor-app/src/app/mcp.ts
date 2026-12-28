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

// 명령 목록이 같은 배열이면(엔진이 들고 있는 것) 도구 목록도 다시 만들지 않는다
const made = new WeakMap<object, Partial<Record<'read' | 'all', BridgeTool[]>>>();

/** 엔진 명령 목록 → MCP 도구 목록. 사람만 부르는 명령은 빼고, 읽기 전용이면 읽는 명령만 */
export function toolsOf(engine: Pick<Engine, 'list'>, readOnly: boolean): BridgeTool[] {
  const commands = engine.list();
  let kept = made.get(commands);
  if (!kept) made.set(commands, kept = {});
  return kept[readOnly ? 'read' : 'all'] ??= toTools(commands, readOnly);
}

function toTools(commands: ReturnType<Engine['list']>, readOnly: boolean): BridgeTool[] {
  return commands
    .filter((c) => !(c.schema as {'x-human-only'?: boolean})['x-human-only'])
    .filter((c) => !readOnly || !!c.schema['x-readonly'])
    .map((c) => {
      const {'x-readonly': ro, ...rest} = c.schema as unknown as Record<string, unknown>;
      const schema = Object.fromEntries(Object.entries({...rest, properties: rest.properties ?? {}}).filter(([k]) => !k.startsWith('x-')));
      return {name: toolName(c.name), command: c.name, title: String(rest.title ?? c.name),
        description: c.description + (ro ? '' : ' (상태를 바꾼다. edit_undo로 되돌릴 수 있다)'), readonly: !!ro, inputSchema: schema};
    });
}

/** 이 앱이 MCP 부르기 앞뒤에 끼우는 일. 엔진 로직이 아니라 운영체제 파일과 엔진 FS를 맞추는 일만 한다. */
export interface CallHooks {
  /** 부르기 전에 막을 까닭(없으면 null). 예: 디스크 경로를 엔진 FS 경로로 착각한 file.* */
  guard?(command: string, args: unknown): string | null;
  /** guard를 지난 부르기의 인자를 엔진이 쓸 꼴로 바꾼다. 던지면 그 까닭으로 실패한다. 예: file.import의 디스크 경로 */
  prepare?(command: string, args: unknown): Promise<unknown>;
  /** 성공한 부르기 뒤에 할 일. 실패 까닭을 돌려주면 답이 실패가 된다. 예: file.save 뒤 디스크에 쓰기 */
  after?(command: string): Promise<string | null>;
}

/** 서버의 call 메시지 하나를 엔진 명령으로 바꿔 부르고 답을 만든다 */
export function handleCall(engine: Pick<Engine, 'list' | 'callAs'>, readOnly: boolean, msg: Msg, hooks: CallHooks = {}): Msg | null {
  if (msg.type !== 'call') return null;
  const m = msg as {id: number; tool: string; args: unknown};
  const tool = toolsOf(engine, readOnly).find((t) => t.name === m.tool);
  if (!tool) return {type: 'result', id: m.id, ok: false, error: `${m.tool}: 없는 도구이거나 읽기 전용이라 막힌 도구`};
  const why = hooks.guard?.(tool.command, m.args ?? {});
  if (why) return {type: 'result', id: m.id, ok: false, error: `${tool.command}: ${why}`};
  const r = engine.callAs(tool.command, m.args ?? {}, 'mcp');
  return r.ok ? {type: 'result', id: m.id, ok: true, result: r.result} : {type: 'result', id: m.id, ok: false, error: r.error};
}

/** handleCall에 prepare와 after까지: 부르기 전에 인자를 맞추고, 성공한 부르기 뒤 앱 쪽 일을 마친 다음 답한다 */
export async function handleCallAsync(engine: Pick<Engine, 'list' | 'callAs'>, readOnly: boolean, msg: Msg, hooks: CallHooks = {},
  nextFrame: () => Promise<void> = () => new Promise((r) => setTimeout(r, 16))): Promise<Msg | null> {
  const command = toolsOf(engine, readOnly).find((t) => t.name === (msg as {tool?: string}).tool)?.command;
  if (hooks.prepare && msg.type === 'call' && command && !hooks.guard?.(command, msg.args ?? {})) {
    try {
      msg = {...msg, args: await hooks.prepare(command, msg.args ?? {})};
    } catch (e) {
      return {type: 'result', id: msg.id, ok: false, error: `${command}: ${(e as Error).message}`};
    }
  }
  let out = handleCall(engine, readOnly, msg, hooks);
  if (!out || !(out as {ok?: boolean}).ok) return out;
  if (!command) return out;
  const id = (out as {id: number}).id;
  // x-follow: 프레임이 지나야 끝나는 명령(화면 저장)은 뒤따르는 명령이 until을 참으로 줄 때까지 기다려 그 결과로 답한다
  const follow = (engine.list().find((c) => c.name === command)?.schema as {'x-follow'?: {command: string; args?: Record<string, string>; until?: string; frames?: number}})?.['x-follow'];
  if (follow) {
    const first = ((out as {result?: unknown}).result ?? {}) as Record<string, unknown>;
    const args = Object.fromEntries(Object.entries(follow.args ?? {}).filter(([, from]) => from in first).map(([to, from]) => [to, first[from]]));
    for (let i = 0; i < (follow.frames ?? 120); ++i) {
      await nextFrame();
      const r = engine.callAs(follow.command, args, 'mcp');
      if (!r.ok) {out = {type: 'result', id, ok: false, error: r.error}; break;}
      if ((r.result as Record<string, unknown>)?.[follow.until ?? 'ready'] === true) {out = {type: 'result', id, ok: true, result: r.result}; break;}
    }
  }
  if (!hooks.after) return out;
  const why = await hooks.after(command);
  return why ? {type: 'result', id, ok: false, error: `${command}: ${why}`} : out;
}

export type McpStatus = 'off' | 'connecting' | 'open' | 'closed';

export function connectMcp(engine: Engine, opts: {port: number; token: string; onStatus(s: McpStatus): void; reachable?(): Promise<boolean>; hooks?: CallHooks}) {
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
    ws.onmessage = async (ev) => {
      let msg: Msg;
      try {msg = JSON.parse(String(ev.data));} catch {return;}
      const out = await handleCallAsync(engine, readOnly(), msg, opts.hooks);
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
