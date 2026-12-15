// 플러그인 정의와 로더. 플러그인 하나 = 기능 하나.
// 매니페스트(plugin.json과 같은 내용)에 버전, 엔진 API 버전, 의존, 컴포넌트, 시스템의 읽기·쓰기,
// 토픽, 서비스, 명령, 에디터 패널, MCP 도구를 적는다. 로더는 의존 순서와 버전을 확인하고,
// setup에서 실제로 등록한 것이 매니페스트와 같은지 검사한다(매니페스트가 거짓말하지 않게).

import type {MessageBus} from './bus.js';
import type {CommandDef, CommandRegistry, ExecResult} from './commands.js';
import type {World} from './ecs.js';
import type {JobSystem} from './jobs.js';
import type {Profiler} from './profiler.js';
import type {Scheduler, SystemDef} from './schedule.js';
import type {ServiceRegistry} from './services.js';

/** 커널 API 버전. 주 버전이 다른 플러그인은 불러오지 않는다. */
export const KERNEL_API = '1.0.0';

export interface ManifestSystem {name: string; phase: string; reads: string[]; writes: string[]}

export interface PluginManifest {
  name: string;
  version: string;
  /** 필요한 커널 API 범위. 예: ^1.0.0 */
  engineApi: string;
  description: string;
  /** 의존 플러그인 이름 → 버전 범위(^1.2.0, ~1.2.0, 1.2.0, *) */
  dependsOn: Record<string, string>;
  components: string[];
  systems: ManifestSystem[];
  topics: {publishes: string[]; subscribes: string[]};
  services: {provides: string[]; uses: string[]};
  commands: string[];
  editorPanels: string[];
  mcpTools: string[];
}

export interface EditorPanelDef {
  id: string;
  title: string;
  /** 패널을 그린다. 돌려준 함수는 패널을 닫을 때 부른다. DOM이 없는 환경에서는 부르지 않는다. */
  mount(el: HTMLElement, api: EditorApi): (() => void) | void;
}

/** 에디터 패널이 쓰는 API. 상태 변경은 반드시 명령으로 한다. */
export interface EditorApi {
  execute(name: string, input?: unknown): {ok: boolean; result?: unknown; error?: string};
  commands: CommandRegistry;
  bus: MessageBus;
  profiler: Profiler;
}

export interface PluginContext {
  readonly name: string;
  readonly world: World;
  readonly bus: MessageBus;
  readonly services: ServiceRegistry;
  readonly jobs: JobSystem;
  readonly profiler: Profiler;
  /** 게임이 엔진에 넘긴 값(렌더러, 씬 등). 플러그인은 게임 코드를 import하지 않고 이걸로 받는다. */
  readonly host: Readonly<Record<string, unknown>>;
  addSystem(def: SystemDef): void;
  addCommand(def: CommandDef): void;
  addPanel(def: EditorPanelDef): void;
  /**
   * 다른 플러그인의 명령을 부른다. 명령 안에서 부르면 바깥 명령의 되돌리기에 묶인다.
   * 플러그인끼리 import하지 않고 명령으로만 상태를 바꾸게 하는 길이다. 없는 명령이면 ok: false.
   */
  execute<R = unknown>(name: string, input?: unknown): ExecResult<R>;
  log(msg: string): void;
}

export interface PluginDef {
  manifest: PluginManifest;
  /** 돌려준 함수는 엔진을 닫을 때(또는 핫 리로드 때) 부른다. */
  setup(ctx: PluginContext): void | (() => void);
}

export function definePlugin(def: PluginDef): PluginDef {return def;}

// ---- 버전 ----

type V = [number, number, number];
export function parseVersion(v: string): V | null {
  const m = /^(\d+)\.(\d+)\.(\d+)$/.exec(v.trim());
  return m ? [+m[1], +m[2], +m[3]] : null;
}
const cmp = (a: V, b: V) => a[0] - b[0] || a[1] - b[1] || a[2] - b[2];

/** ^, ~, 정확한 버전, * 만 지원한다. */
export function satisfies(version: string, range: string): boolean {
  const v = parseVersion(version);
  if (!v) return false;
  const r = range.trim();
  if (r === '*' || r === '') return true;
  const op = r[0] === '^' || r[0] === '~' ? r[0] : '';
  const base = parseVersion(op ? r.slice(1) : r);
  if (!base) return false;
  if (!op) return cmp(v, base) === 0;
  if (cmp(v, base) < 0) return false;
  if (op === '~') return v[0] === base[0] && v[1] === base[1];
  // ^: 0.x에서는 부 버전까지 고정(semver 관례)
  return base[0] === 0 ? v[0] === 0 && v[1] === base[1] : v[0] === base[0];
}

// ---- 매니페스트 검사 ----

const NAME = /^[a-z][a-z0-9]*(\.[a-z][a-z0-9-]*)+$/;

export function checkManifest(m: PluginManifest): string[] {
  const e: string[] = [];
  if (!NAME.test(m.name)) e.push(`name '${m.name}': 'prism.gfx' 같은 점 구분 소문자여야 한다`);
  if (!parseVersion(m.version)) e.push(`${m.name}: version '${m.version}'이 x.y.z가 아니다`);
  if (!satisfies(KERNEL_API, m.engineApi)) e.push(`${m.name}: 엔진 API ${m.engineApi}가 커널 ${KERNEL_API}와 맞지 않는다`);
  for (const key of ['components', 'commands', 'editorPanels', 'mcpTools'] as const) {
    if (!Array.isArray(m[key])) e.push(`${m.name}: ${key}가 배열이 아니다`);
  }
  if (!Array.isArray(m.systems)) e.push(`${m.name}: systems가 배열이 아니다`);
  if (!m.topics || !Array.isArray(m.topics.publishes) || !Array.isArray(m.topics.subscribes)) e.push(`${m.name}: topics 형식이 틀렸다`);
  if (!m.services || !Array.isArray(m.services.provides) || !Array.isArray(m.services.uses)) e.push(`${m.name}: services 형식이 틀렸다`);
  const tools = new Set(m.mcpTools);
  for (const c of m.commands ?? []) {
    if (!tools.has(c.replace(/\./g, '_'))) e.push(`${m.name}: 명령 ${c}에 맞는 MCP 도구 ${c.replace(/\./g, '_')}가 mcpTools에 없다`);
  }
  return e;
}

/** 의존 순서대로 정렬한다. 빠진 의존, 버전 불일치, 순환을 오류로 낸다. */
export function resolveOrder(plugins: PluginDef[]): PluginDef[] {
  const byName = new Map<string, PluginDef>();
  const errors: string[] = [];
  for (const p of plugins) {
    errors.push(...checkManifest(p.manifest));
    if (byName.has(p.manifest.name)) errors.push(`플러그인 ${p.manifest.name}가 두 번 들어왔다`);
    byName.set(p.manifest.name, p);
  }
  for (const p of plugins) {
    for (const [dep, range] of Object.entries(p.manifest.dependsOn ?? {})) {
      const d = byName.get(dep);
      if (!d) errors.push(`${p.manifest.name}는 ${dep}가 필요한데 없다`);
      else if (!satisfies(d.manifest.version, range)) errors.push(`${p.manifest.name}는 ${dep} ${range}가 필요한데 ${d.manifest.version}이 있다`);
    }
  }
  if (errors.length) throw new Error('플러그인을 불러올 수 없다:\n- ' + errors.join('\n- '));
  const out: PluginDef[] = [];
  const state = new Map<string, 'visiting' | 'done'>();
  const visit = (p: PluginDef, chain: string[]) => {
    const n = p.manifest.name;
    if (state.get(n) === 'done') return;
    if (state.get(n) === 'visiting') throw new Error(`플러그인 의존에 순환이 있다: ${[...chain, n].join(' → ')}`);
    state.set(n, 'visiting');
    for (const dep of Object.keys(p.manifest.dependsOn ?? {})) visit(byName.get(dep)!, [...chain, n]);
    state.set(n, 'done');
    out.push(p);
  };
  for (const p of plugins) visit(p, []);
  return out;
}

/** setup이 등록한 것과 매니페스트가 다르면 이유를 돌려준다. */
export function compareRegistered(m: PluginManifest, got: {systems: SystemDef[]; commands: string[]; panels: string[]}): string[] {
  const e: string[] = [];
  const names = (xs: readonly {name: string}[] = []) => xs.map(x => x.name).sort().join(',');
  for (const s of got.systems) {
    const decl = m.systems.find(x => x.name === s.name);
    if (!decl) { e.push(`시스템 ${s.name}가 매니페스트에 없다`); continue; }
    if (decl.phase !== s.phase) e.push(`시스템 ${s.name}: 단계가 매니페스트(${decl.phase})와 다르다(${s.phase})`);
    if ([...decl.reads].sort().join(',') !== names(s.reads)) e.push(`시스템 ${s.name}: reads가 매니페스트와 다르다`);
    if ([...decl.writes].sort().join(',') !== names(s.writes)) e.push(`시스템 ${s.name}: writes가 매니페스트와 다르다`);
  }
  for (const s of m.systems) if (!got.systems.some(x => x.name === s.name)) e.push(`매니페스트의 시스템 ${s.name}를 등록하지 않았다`);
  const diff = (label: string, declared: string[], actual: string[]) => {
    for (const x of actual) if (!declared.includes(x)) e.push(`${label} ${x}가 매니페스트에 없다`);
    for (const x of declared) if (!actual.includes(x)) e.push(`매니페스트의 ${label} ${x}를 등록하지 않았다`);
  };
  diff('명령', m.commands, got.commands);
  diff('에디터 패널', m.editorPanels, got.panels);
  return e.map(x => `${m.name}: ${x}`);
}
