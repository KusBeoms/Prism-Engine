// 명령 층. 엔진 상태를 바꾸는 일은 모두 명령으로 한다.
// 에디터(사람)와 MCP(AI 에이전트)는 같은 명령을 부르고, 되돌리기 기록도 하나를 같이 쓴다.
// 명령 = 이름 + 입력 스키마 + 실행 + (되돌리기). 읽기만 하는 명령은 readonly로 표시한다.

import {validate, type ObjectSchema} from './schema.js';

export type CommandSource = 'editor' | 'mcp' | 'script' | 'engine';

export interface CommandOutcome<R = unknown> {
  /** 부른 쪽에 돌려줄 값(JSON으로 바꿀 수 있어야 MCP로 나간다) */
  result?: R;
  /** 있으면 되돌릴 수 있는 명령이 되어 기록에 들어간다 */
  undo?: () => void;
  /** 기록에 보일 이름(없으면 명령 제목) */
  label?: string;
}

export interface CommandDef<I = any, R = unknown> {
  /** 점으로 나눈 이름. 예: object.transform. MCP 도구 이름은 점을 _로 바꾼 것(object_transform). */
  name: string;
  title: string;
  description: string;
  schema: ObjectSchema;
  /** 상태를 바꾸지 않는 명령. MCP 읽기 전용 모드에서도 열린다. */
  readonly?: boolean;
  /** 연속 편집(슬라이더 끌기)을 한 기록으로 합칠 열쇠. 같은 열쇠가 coalesceMs 안에 오면 합친다. */
  coalesce?: (input: I) => string;
  run(input: I, ctx: {source: CommandSource}): CommandOutcome<R> | void;
}

export interface RegisteredCommand extends CommandDef {plugin: string}

export interface CommandInfo {
  name: string; title: string; description: string; plugin: string; readonly: boolean; schema: ObjectSchema;
}

export type ExecResult<R = unknown> = {ok: true; result: R | undefined; undoable: boolean} | {ok: false; error: string};

interface HistoryEntry {
  name: string;
  input: unknown;
  label: string;
  source: CommandSource;
  undo: () => void;
  key?: string;
  at: number;
}

export interface CommandEvent {name: string; source: CommandSource; ok: boolean; kind: 'execute' | 'undo' | 'redo'; label?: string}

export class CommandRegistry {
  private map = new Map<string, RegisteredCommand>();
  private undoStack: HistoryEntry[] = [];
  private redoStack: HistoryEntry[] = [];
  /** 명령 안에서 부른 명령의 되돌리기를 모으는 곳(바깥 명령 하나로 묶는다). */
  private collectors: (() => void)[][] = [];
  private listeners = new Set<(ev: CommandEvent) => void>();
  coalesceMs = 600;
  limit = 200;

  constructor(private now: () => number = () => Date.now()) {}

  register(plugin: string, def: CommandDef): void {
    if (!/^[a-z][a-zA-Z0-9]*(\.[a-z][a-zA-Z0-9]*)+$/.test(def.name)) {
      throw new Error(`명령 이름 ${def.name}: 'group.action' 형식(영문, 점으로 구분)이어야 한다`);
    }
    if (def.schema.type !== 'object') throw new Error(`명령 ${def.name}: 입력 스키마는 object여야 한다`);
    const prev = this.map.get(def.name);
    if (prev) throw new Error(`명령 ${def.name}는 이미 ${prev.plugin}가 등록했다`);
    this.map.set(def.name, {...def, plugin});
  }

  unregisterPlugin(plugin: string): void {
    for (const [k, v] of this.map) if (v.plugin === plugin) this.map.delete(k);
  }

  has(name: string): boolean {return this.map.has(name);}

  list(): CommandInfo[] {
    return [...this.map.values()].map(c => ({name: c.name, title: c.title, description: c.description,
      plugin: c.plugin, readonly: !!c.readonly, schema: c.schema}));
  }

  onEvent(fn: (ev: CommandEvent) => void): () => void {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  }

  private emit(ev: CommandEvent): void {this.listeners.forEach(fn => fn(ev));}

  execute<R = unknown>(name: string, input: unknown = {}, source: CommandSource = 'script'): ExecResult<R> {
    const cmd = this.map.get(name);
    if (!cmd) return {ok: false, error: `모르는 명령: ${name}`};
    const errors = validate(cmd.schema, input ?? {});
    if (errors.length) return {ok: false, error: `입력이 스키마와 맞지 않는다: ${errors.join('; ')}`};
    let out: CommandOutcome<R> | void, undo: (() => void) | undefined;
    try {
      ({out, undo} = this.runCollecting<R>(cmd, input ?? {}, source));
    } catch (e) {
      this.emit({name, source, ok: false, kind: 'execute'});
      return {ok: false, error: e instanceof Error ? e.message : String(e)};
    }
    if (undo && !cmd.readonly) this.push(cmd, input, source, undo, out?.label);
    this.emit({name, source, ok: true, kind: 'execute', label: out?.label});
    return {ok: true, result: out?.result, undoable: !!undo};
  }

  /**
   * 명령을 돌리면서, 그 안에서 실행된 다른 명령의 되돌리기를 모아 하나로 합친다.
   * 그래서 여러 명령을 부르는 묶음 명령(예: 렌더 경로 바꾸기)도 되돌리기 한 번에 통째로 돌아간다.
   * 실패하면 안에서 이미 바뀐 것을 되돌리고 오류를 다시 던진다.
   */
  private runCollecting<R>(cmd: RegisteredCommand, input: unknown, source: CommandSource): {out: CommandOutcome<R> | void; undo?: () => void} {
    const nested: (() => void)[] = [];
    this.collectors.push(nested);
    let out: CommandOutcome<R> | void;
    try {
      out = cmd.run(input, {source}) as CommandOutcome<R> | void;
    } catch (e) {
      for (let i = nested.length - 1; i >= 0; i--) {try {nested[i]();} catch { /* 되돌리는 중 실패는 원래 오류를 가리지 않게 넘긴다 */ }}
      throw e;
    } finally {
      this.collectors.pop();
    }
    const own = out?.undo;
    if (!nested.length) return {out, undo: own};
    return {out, undo: () => {
      own?.();
      for (let i = nested.length - 1; i >= 0; i--) nested[i]();
    }};
  }

  private push(cmd: RegisteredCommand, input: unknown, source: CommandSource, undo: () => void, label?: string): void {
    const parent = this.collectors[this.collectors.length - 1];
    if (parent) {parent.push(undo); return;}
    const key = cmd.coalesce ? cmd.name + '|' + cmd.coalesce(input) : undefined;
    const top = this.undoStack[this.undoStack.length - 1];
    const t = this.now();
    this.redoStack.length = 0;
    if (key && top && top.key === key && t - top.at <= this.coalesceMs) {
      // 처음 상태로 돌아가는 undo는 그대로 두고, 다시 하기용 입력만 마지막 값으로 바꾼다.
      top.input = input;
      top.at = t;
      return;
    }
    this.undoStack.push({name: cmd.name, input, label: label ?? cmd.title, source, undo, key, at: t});
    if (this.undoStack.length > this.limit) this.undoStack.shift();
  }

  undo(source: CommandSource = 'script'): ExecResult<string> {
    const e = this.undoStack.pop();
    if (!e) return {ok: false, error: '되돌릴 것이 없다'};
    try {e.undo();} catch (err) {return {ok: false, error: err instanceof Error ? err.message : String(err)};}
    this.redoStack.push(e);
    this.emit({name: e.name, source, ok: true, kind: 'undo', label: e.label});
    return {ok: true, result: e.label, undoable: true};
  }

  redo(source: CommandSource = 'script'): ExecResult<string> {
    const e = this.redoStack.pop();
    if (!e) return {ok: false, error: '다시 할 것이 없다'};
    const cmd = this.map.get(e.name);
    if (!cmd) return {ok: false, error: `명령 ${e.name}가 더는 없다`};
    let undo: (() => void) | undefined;
    try {({undo} = this.runCollecting(cmd, e.input, source));} catch (err) {return {ok: false, error: err instanceof Error ? err.message : String(err)};}
    if (undo) this.undoStack.push({...e, undo, at: this.now(), key: undefined});
    this.emit({name: e.name, source, ok: true, kind: 'redo', label: e.label});
    return {ok: true, result: e.label, undoable: !!undo};
  }

  history(): {undo: {label: string; name: string; source: CommandSource}[]; redo: {label: string; name: string; source: CommandSource}[]} {
    const view = (e: HistoryEntry) => ({label: e.label, name: e.name, source: e.source});
    return {undo: this.undoStack.map(view), redo: this.redoStack.map(view)};
  }

  clearHistory(): void {this.undoStack.length = 0; this.redoStack.length = 0;}
}

/** 명령 이름 ⇄ MCP 도구 이름. MCP 클라이언트 다수가 도구 이름에 점을 받지 않아 _로 바꾼다. */
export const toolName = (command: string) => command.replace(/\./g, '_');
