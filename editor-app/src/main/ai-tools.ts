// AI 도구에 에디터의 MCP 서버를 더하기: 도구마다의 설정 자리와 꼴을 한 표에 둔다. 도구를 늘리려면 TOOLS에 한 줄을 더한다.
// 설정 파일을 쓰는 도구는 "prism" 칸 하나만 바꾸고 원본을 옆에 남긴다. 제 명령이 있는 도구(Claude Code, Codex)는 그 명령을
// 터미널 창에서 사람이 보는 채로 돌린다. 여기서는 적힌 결과만 읽는다.
import {chmodSync, copyFileSync, existsSync, readFileSync, realpathSync, renameSync, statSync, writeFileSync, mkdirSync} from 'node:fs';
import * as path from 'node:path';
import type {AiTool} from '../app/platform.js';

export interface McpEntry {server: string; tokenFile: string}
export interface AiPlace {home: string; appData: string; platform: string}

type Json = Record<string, unknown>;
interface Tool {
  id: string;
  name: string;
  /** 이 가운데 하나가 있으면 깔려 있는 것으로 본다 */
  found(p: AiPlace): string[];
  config(p: AiPlace): string;
  /** 설정 파일에서 서버들이 들어가는 칸 */
  key?: string;
  /** 서버 하나의 꼴(기본 {command, args}) */
  entry?: Json;
  /** 제 명령으로 더하고 빼는 도구 */
  cli?: {add(run: string): string; remove: string; /** 이미 있으면 먼저 빼야 더해진다 */ replace: boolean};
  /** 설정이 TOML */
  toml?: boolean;
}

const at = (...rel: string[]) => (p: AiPlace) => path.join(p.home, ...rel);
const TOOLS: Tool[] = [
  {id: 'claude', name: 'Claude Code', found: (p) => [at('.claude.json')(p), at('.claude')(p)], config: at('.claude.json'), key: 'mcpServers',
    cli: {add: (run) => `claude mcp add --scope user prism -- ${run}`, remove: 'claude mcp remove --scope user prism', replace: true}},
  {id: 'codex', name: 'Codex', found: (p) => [at('.codex')(p)], config: at('.codex', 'config.toml'), toml: true,
    cli: {add: (run) => `codex mcp add prism -- ${run}`, remove: 'codex mcp remove prism', replace: false}},
  {id: 'claude-desktop', name: 'Claude 데스크톱', found: (p) => [path.join(p.appData, 'Claude')],
    config: (p) => path.join(p.appData, 'Claude', 'claude_desktop_config.json'), key: 'mcpServers'},
  {id: 'cursor', name: 'Cursor', found: (p) => [at('.cursor')(p)], config: at('.cursor', 'mcp.json'), key: 'mcpServers'},
  {id: 'vscode', name: 'VS Code (Copilot)', found: (p) => [path.join(p.appData, 'Code', 'User')],
    config: (p) => path.join(p.appData, 'Code', 'User', 'mcp.json'), key: 'servers', entry: {type: 'stdio'}},
  {id: 'gemini', name: 'Gemini CLI', found: (p) => [at('.gemini', 'settings.json')(p)], config: at('.gemini', 'settings.json'), key: 'mcpServers'},
  {id: 'antigravity', name: 'Antigravity', found: (p) => [at('.gemini', 'config')(p), at('.gemini', 'antigravity')(p)],
    config: at('.gemini', 'config', 'mcp_config.json'), key: 'mcpServers'},
  {id: 'copilot', name: 'Copilot CLI', found: (p) => [at('.copilot')(p)], config: at('.copilot', 'mcp-config.json'), key: 'mcpServers',
    entry: {type: 'local', tools: ['*']}},
  {id: 'windsurf', name: 'Windsurf', found: (p) => [at('.codeium', 'windsurf')(p)], config: at('.codeium', 'windsurf', 'mcp_config.json'), key: 'mcpServers'},
  {id: 'kiro', name: 'Kiro', found: (p) => [at('.kiro')(p)], config: at('.kiro', 'settings', 'mcp.json'), key: 'mcpServers'},
  {id: 'qwen', name: 'Qwen Code', found: (p) => [at('.qwen')(p)], config: at('.qwen', 'settings.json'), key: 'mcpServers'},
];

const isObject = (v: unknown): v is Json => !!v && typeof v === 'object' && !Array.isArray(v);

/** 설정 파일을 읽는다. 없거나 비었으면 빈 객체. 주석이 든 것처럼 그대로 다시 쓸 수 없는 파일은 건드리지 않는다 */
function readConfig(file: string): {root: Json; text: string} {
  const text = existsSync(file) ? readFileSync(file, 'utf8') : '';
  if (!text.trim()) return {root: {}, text};
  let root: unknown;
  try {root = JSON.parse(text.replace(/^\uFEFF/, ''));} catch { /* 아래에서 알린다 */ }
  if (!isObject(root)) throw new Error(`${file}을(를) 읽지 못해 고치지 않았음(주석이나 틀린 글이 있음). 아래의 설정 글을 복사해 직접 넣으세요`);
  return {root, text};
}

function writeConfig(file: string, root: Json, before: string) {
  mkdirSync(path.dirname(file), {recursive: true});
  const real = existsSync(file) ? realpathSync(file) : file;  // 링크로 둔 설정(dotfiles)은 가리키는 파일을 고친다
  const mode = existsSync(real) ? statSync(real).mode & 0o777 : 0o600;
  if (before.trim()) copyFileSync(real, `${real}.before-prism`);
  const indent = /\n([ \t]+)"/.exec(before)?.[1] ?? 2;
  const temp = `${real}.${process.pid}.tmp`;
  writeFileSync(temp, `${JSON.stringify(root, null, indent)}\n`, {mode});
  if (process.platform !== 'win32') chmodSync(temp, mode);
  renameSync(temp, real);
}

export class AiTools {
  constructor(private place: AiPlace, private mcp: McpEntry) {}

  list(): AiTool[] {
    return TOOLS.map((t) => {
      const file = t.config(this.place), state = this.state(t, file);
      return {id: t.id, name: t.name, state, config: file, ...(t.cli ? {command: this.command(t, state), removeCommand: t.cli.remove} : {})};
    });
  }

  /** 설정 파일을 쓰는 도구에 더하거나 뺀다 */
  set(id: unknown, on: boolean): void {
    const t = TOOLS.find((x) => x.id === id && !x.cli);
    if (!t) throw new Error(`모르는 도구: ${String(id)}`);
    if (!this.installed(t)) throw new Error(`${t.name}이(가) 이 컴퓨터에 없음`);
    const file = t.config(this.place), {root, text} = readConfig(file), key = t.key!;
    if (root[key] !== undefined && !isObject(root[key])) throw new Error(`${file}의 ${key} 칸이 예상과 달라 고치지 않았음`);
    const servers = {...(root[key] as Json | undefined)};
    if (on) servers.prism = {...t.entry, command: 'node', args: [this.mcp.server, '--token-file', this.mcp.tokenFile]};
    else delete servers.prism;
    writeConfig(file, {...root, [key]: servers}, text);
  }

  private installed = (t: Tool) => t.found(this.place).some((f) => existsSync(f));

  private command(t: Tool, state: AiTool['state']): string {
    const add = t.cli!.add(`node "${this.mcp.server}" --token-file "${this.mcp.tokenFile}"`);
    return t.cli!.replace && state === 'old' ? `${t.cli!.remove} && ${add}` : add;
  }

  private state(t: Tool, file: string): AiTool['state'] {
    if (!this.installed(t)) return 'missing';
    try {
      if (t.toml) {
        const s = /^\[mcp_servers\.(?:prism|"prism")\][^\n]*\n((?:(?!\[)[^\n]*(?:\n|$))*)/m.exec(existsSync(file) ? readFileSync(file, 'utf8') : '')?.[1];
        if (s === undefined) return 'none';
        return s.includes(this.mcp.server) || s.includes(JSON.stringify(this.mcp.server).slice(1, -1)) ? 'added' : 'old';
      }
      const servers = readConfig(file).root[t.key!];
      const own = isObject(servers) ? servers.prism : undefined;
      if (!isObject(own)) return 'none';
      return Array.isArray(own.args) && own.args.includes(this.mcp.server) ? 'added' : 'old';
    } catch {
      return 'none';  // 더하기를 누르면 까닭이 나온다
    }
  }
}
