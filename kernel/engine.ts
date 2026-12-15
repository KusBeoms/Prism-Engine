// 엔진: 커널 부품을 묶고 플러그인을 의존 순서대로 올린 뒤, 프레임마다 단계를 돈다.
// 게임은 createEngine을 부르고 매 requestAnimationFrame에서 engine.frame(ms)를 부르면 된다.
// 기존 모듈(gfx, city, kit, collision)은 엔진 없이도 예전처럼 직접 import해서 쓸 수 있다.

import {defineTopic, MessageBus} from './bus.js';
import {CommandRegistry, type CommandEvent} from './commands.js';
import {World} from './ecs.js';
import {InlineJobs, type JobSystem} from './jobs.js';
import {compareRegistered, KERNEL_API, resolveOrder, type EditorPanelDef, type PluginContext, type PluginDef} from './plugin.js';
import {Profiler} from './profiler.js';
import {PHASES, Scheduler, type FrameInfo, type SystemDef} from './schedule.js';
import {ServiceRegistry} from './services.js';
import {emptyObject} from './schema.js';

export const CommandTopic = defineTopic<CommandEvent>('kernel/command');

export interface EngineOptions {
  plugins: PluginDef[];
  host?: Record<string, unknown>;
  jobs?: JobSystem;
  /** 'error'면 매니페스트와 실제 등록이 다를 때 멈춘다(개발용 기본값). 'warn'이면 로그만 남긴다. */
  manifestCheck?: 'error' | 'warn';
  log?: (msg: string) => void;
  now?: () => number;
}

export interface Engine {
  readonly world: World;
  readonly bus: MessageBus;
  readonly services: ServiceRegistry;
  readonly commands: CommandRegistry;
  readonly profiler: Profiler;
  readonly scheduler: Scheduler;
  readonly jobs: JobSystem;
  readonly host: Record<string, unknown>;
  readonly panels: readonly (EditorPanelDef & {plugin: string})[];
  readonly plugins: readonly {name: string; version: string; description: string}[];
  /** 한 프레임을 돈다. nowMs는 requestAnimationFrame 시각 */
  frame(nowMs: number): FrameInfo;
  dispose(): void;
}

export function createEngine(opts: EngineOptions): Engine {
  const log = opts.log ?? ((m: string) => console.info('[prism]', m));
  const profiler = new Profiler(opts.now);
  const world = new World();
  const bus = new MessageBus();
  const services = new ServiceRegistry();
  const commands = new CommandRegistry();
  const scheduler = new Scheduler(profiler);
  const jobs = opts.jobs ?? new InlineJobs();
  const host = opts.host ?? {};
  const panels: (EditorPanelDef & {plugin: string})[] = [];
  const teardowns: (() => void)[] = [];
  const ordered = resolveOrder(opts.plugins);
  const check = opts.manifestCheck ?? 'error';

  commands.onEvent(ev => bus.publish(CommandTopic, ev));
  registerKernelCommands(commands);

  for (const plugin of ordered) {
    const m = plugin.manifest;
    const got = {systems: [] as SystemDef[], commands: [] as string[], panels: [] as string[]};
    const ctx: PluginContext = {
      name: m.name, world, bus, services, jobs, profiler, host,
      addSystem(def) { got.systems.push(def); scheduler.add(m.name, def); },
      addCommand(def) { got.commands.push(def.name); commands.register(m.name, def); },
      addPanel(def) { got.panels.push(def.id); panels.push({...def, plugin: m.name}); },
      execute: (name, input) => commands.execute(name, input, 'script'),
      log: msg => log(`${m.name}: ${msg}`),
    };
    const teardown = plugin.setup(ctx);
    if (teardown) teardowns.push(teardown);
    const problems = compareRegistered(m, got);
    if (problems.length) {
      const text = '매니페스트와 실제 등록이 다르다:\n- ' + problems.join('\n- ');
      if (check === 'error') throw new Error(text);
      log(text);
    }
  }

  let start = -1, last = -1, frameNo = 0;
  const info: FrameInfo = {dt: 0, time: 0, frame: 0};

  return {
    world, bus, services, commands, profiler, scheduler, jobs, host, panels,
    plugins: ordered.map(p => ({name: p.manifest.name, version: p.manifest.version, description: p.manifest.description})),
    frame(nowMs: number) {
      if (start < 0) { start = nowMs; last = nowMs; }
      info.dt = Math.min(0.25, Math.max(0, (nowMs - last) / 1000));
      info.time = (nowMs - start) / 1000;
      info.frame = frameNo++;
      last = nowMs;
      const t0 = profiler.now();
      profiler.beginFrame();
      for (const phase of PHASES) {
        scheduler.runPhase(phase, info);
        bus.flush();
      }
      profiler.endFrame(profiler.now() - t0);
      return info;
    },
    dispose() {
      for (const t of teardowns.reverse()) {
        try { t(); } catch (e) { log(`정리 중 오류: ${e instanceof Error ? e.message : e}`); }
      }
      teardowns.length = 0;
      if ('dispose' in jobs && typeof (jobs as {dispose?: () => void}).dispose === 'function') (jobs as {dispose: () => void}).dispose();
    },
  };

  function registerKernelCommands(c: CommandRegistry) {
    c.register('prism.kernel', {
      name: 'history.undo', title: '되돌리기', description: '마지막 편집을 되돌린다. 에디터와 MCP가 같은 기록을 쓴다.',
      // 상태를 바꾸므로 readonly가 아니다(MCP 읽기 전용 모드에서 막힌다). 되돌리기 자체는 기록에 쌓이지 않는다.
      schema: emptyObject,
      run: (_i, {source}) => {
        const r = c.undo(source);
        if (!r.ok) throw new Error(r.error);
        return {result: {undone: r.result}};
      },
    });
    c.register('prism.kernel', {
      name: 'history.redo', title: '다시 하기', description: '되돌린 편집을 다시 한다.',
      schema: emptyObject,
      run: (_i, {source}) => {
        const r = c.redo(source);
        if (!r.ok) throw new Error(r.error);
        return {result: {redone: r.result}};
      },
    });
    c.register('prism.kernel', {
      name: 'history.list', title: '편집 기록', description: '되돌리기·다시 하기 기록을 본다.',
      schema: emptyObject, readonly: true, run: () => ({result: c.history()}),
    });
    c.register('prism.kernel', {
      name: 'engine.info', title: '엔진 정보',
      description: '커널 API 버전, 불러온 플러그인, 시스템 스테이지 계획, 서비스, 토픽 통계, 컴포넌트 수를 본다.',
      schema: emptyObject, readonly: true,
      run: () => ({result: {
        kernelApi: KERNEL_API,
        plugins: ordered.map(p => ({name: p.manifest.name, version: p.manifest.version})),
        stages: scheduler.plan(), services: services.list(), topics: bus.stats(), components: world.componentStats(),
      }}),
    });
    c.register('prism.kernel', {
      name: 'profiler.get', title: '프로파일러', description: '최근 120프레임의 프레임 시간, 시스템·플러그인별 CPU 시간, 패스별 GPU 시간(ms).',
      schema: emptyObject, readonly: true, run: () => ({result: profiler.snapshot()}),
    });
  }
}
