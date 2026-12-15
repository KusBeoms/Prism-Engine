// C++ 엔진 명령 다리. C++ 커널이 등록한 명령(prism_command_call)을 TS 명령 등록부에 그대로 올린다.
// 그러면 에디터 버튼(사람)과 MCP 도구(에이전트, mcp-bridge.ts)가 C++ 명령을 TS 명령과 똑같이 부른다.
// 웹에서는 WASM 모듈의 내보낸 함수(_prism_command_call 등)를 쓰고, 테스트에서는 가짜 api를 넣는다.
import type {CommandRegistry} from '../kernel/commands.js';
import type {ObjectSchema} from '../kernel/schema.js';

/** C++ 쪽 명령 하나(prism_command_list의 항목) */
export interface NativeCommandInfo {
  name: string;
  tool?: string;
  description: string;
  plugin: string;
  schema: ObjectSchema & {'x-readonly'?: boolean; 'x-undo'?: {read: string; write: string}};
}

export type NativeCallResult = {ok: true; result: unknown} | {ok: false; error: string};

/** C++ 명령 C API를 JS로 감싼 것 */
export interface NativeCommandApi {
  list(): NativeCommandInfo[];
  /** origin: "editor"(사람), "mcp"(에이전트), "script". C++ 에디터 코어가 MCP 규칙과 기록에 쓴다. */
  call(name: string, args: unknown, origin?: string): NativeCallResult;
}

/** Emscripten 모듈에서 꺼내 쓰는 것들(CMake의 prism_web_check_app EXPORTS·RUNTIME과 맞춘다) */
export interface PrismWasmModule {
  _prism_command_call(name: number, args: number): number;
  /** 엔진 API 2부터: 누가 불렀는지(origin)를 함께 넘긴다 */
  _prism_command_call_as?(name: number, args: number, origin: number): number;
  _prism_command_list(): number;
  _prism_string_free(p: number): void;
  _free(p: number): void;
  UTF8ToString(p: number): string;
  stringToNewUTF8(s: string): number;
}

/** WASM 모듈의 명령 C API를 NativeCommandApi로 감싼다. */
export function wasmCommandApi(m: PrismWasmModule): NativeCommandApi {
  const take = (p: number): unknown => {
    if (!p) throw new Error('C++ 명령 API가 빈 값을 돌려줬다(커널이 없다)');
    try {return JSON.parse(m.UTF8ToString(p));} finally {m._prism_string_free(p);}
  };
  const unwrap = (r: unknown): NativeCallResult => {
    const o = r as {ok?: unknown; result?: unknown; error?: unknown};
    return o && o.ok === true ? {ok: true, result: o.result} : {ok: false, error: String(o?.error ?? '알 수 없는 오류')};
  };
  return {
    list() {
      // prism_command_list는 명령 배열을 그대로 돌려준다(prism_command_call처럼 ok로 감싸지 않는다).
      const r = take(m._prism_command_list());
      if (!Array.isArray(r)) throw new Error('prism_command_list가 배열을 돌려주지 않았다');
      return r as NativeCommandInfo[];
    },
    call(name, args, origin = 'script') {
      const n = m.stringToNewUTF8(name), a = m.stringToNewUTF8(JSON.stringify(args ?? {}));
      if (!m._prism_command_call_as) {
        try {return unwrap(take(m._prism_command_call(n, a)));} finally {m._free(n); m._free(a);}
      }
      const o = m.stringToNewUTF8(origin);
      try {return unwrap(take(m._prism_command_call_as(n, a, o)));} finally {m._free(n); m._free(a); m._free(o);}
    },
  };
}

/**
 * C++ 명령을 TS 등록부에 올린다. 이미 TS에 같은 이름이 있으면 건너뛴다(TS 쪽이 먼저다).
 * - 스키마의 "x-readonly": true → readonly 명령(MCP 읽기 전용 모드에서도 열림)
 * - C++ 에디터 코어가 있으면(edit.undo 명령이 있음) 기록은 C++이 가진다. TS 기록의 되돌리기는
 *   C++의 edit.undo를 부른다(사람과 MCP가 같은 기록 하나를 쓴다). 부른 쪽은 origin으로 넘긴다.
 * - 코어가 없으면 예전처럼 "x-undo": {read, write}로 TS가 되돌린다.
 * 돌려준 이름 목록은 올린 명령들이다.
 */
export function registerNativeCommands(registry: CommandRegistry, api: NativeCommandApi, plugin = 'prism.native'): string[] {
  const added: string[] = [];
  const list = api.list();
  const nativeHistory = list.some(c => c.name === 'edit.undo') && list.some(c => c.name === 'edit.history');
  const originOf = (source: string) => (source === 'editor' || source === 'mcp' ? source : 'script');
  const callOrThrow = (name: string, args: unknown, origin = 'script') => {
    const r = api.call(name, args, origin);
    if (!r.ok) throw new Error(r.error);
    return r.result;
  };
  const historyPos = () => (callOrThrow('edit.history', {limit: 1}) as {position: number}).position;
  for (const info of list) {
    if (registry.has(info.name)) continue;
    const {'x-readonly': readonly, 'x-undo': undoSpec, ...rest} = info.schema;
    const schema = Object.fromEntries(Object.entries({...rest, properties: rest.properties ?? {}})
      .filter(([k]) => !k.startsWith('x-'))) as unknown as ObjectSchema;
    const title = typeof (info.schema as {title?: unknown}).title === 'string' ? (info.schema as {title: string}).title : info.name;
    registry.register(plugin, {
      name: info.name,
      title,
      description: info.description,
      schema,
      readonly: !!readonly,
      run(input, ctx) {
        const origin = originOf(ctx?.source ?? 'script');
        if (nativeHistory) {
          if (readonly) return {result: callOrThrow(info.name, input, origin)};
          const before = historyPos();
          const result = callOrThrow(info.name, input, origin);
          if (historyPos() <= before) return {result};
          return {result, undo: () => {callOrThrow('edit.undo', {}, 'editor');}};
        }
        const before = !readonly && undoSpec ? callOrThrow(undoSpec.read, {}) : undefined;
        const result = callOrThrow(info.name, input, origin);
        if (before === undefined || !undoSpec) return {result};
        return {result, undo: () => {callOrThrow(undoSpec.write, before);}};
      },
    });
    added.push(info.name);
  }
  return added;
}
