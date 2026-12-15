// 시스템 스케줄러. 시스템은 단계(phase)와, 읽는·쓰는 컴포넌트를 선언한다.
// 같은 단계 안에서 서로 겹치지 않는 시스템은 같은 스테이지로 묶인다.
// 지금 웹 메인 스레드에서는 스테이지를 차례로 돌지만, 이 묶음이 곧 worker·스레드로 나눠 돌릴 수 있는 단위다.

import type {ComponentDef} from './ecs.js';
import type {Profiler} from './profiler.js';

export const PHASES = ['input', 'simulate', 'late', 'render'] as const;
export type Phase = typeof PHASES[number];

export interface FrameInfo {
  /** 지난 프레임부터 지난 시간(초) */
  dt: number;
  /** 엔진 시작부터 지난 시간(초) */
  time: number;
  frame: number;
}

export interface SystemDef {
  name: string;
  phase: Phase;
  reads?: readonly ComponentDef[];
  writes?: readonly ComponentDef[];
  /** 같은 단계에서 이 시스템보다 먼저 돌아야 하는 시스템 이름 */
  after?: readonly string[];
  run(frame: FrameInfo): void;
}

interface Entry extends SystemDef {plugin: string; order: number; slot: ReturnType<Profiler['slot']>}

export interface StagePlan {phase: Phase; stages: string[][]}

const overlaps = (a: readonly ComponentDef[] = [], b: readonly ComponentDef[] = []) => a.some(x => b.includes(x));
export const conflicts = (a: SystemDef, b: SystemDef) =>
  overlaps(a.writes, b.writes) || overlaps(a.writes, b.reads) || overlaps(a.reads, b.writes);

export class Scheduler {
  private systems: Entry[] = [];
  private stages = new Map<Phase, Entry[][]>();
  private dirty = true;
  constructor(private profiler: Profiler) {}

  add(plugin: string, def: SystemDef): void {
    if (!PHASES.includes(def.phase)) throw new Error(`시스템 ${def.name}: 모르는 단계 ${def.phase}`);
    if (this.systems.some(s => s.name === def.name)) throw new Error(`시스템 이름 ${def.name}이 겹친다`);
    this.systems.push({...def, plugin, order: this.systems.length, slot: this.profiler.slot(def.name, plugin)});
    this.dirty = true;
  }

  remove(plugin: string): void {
    this.systems = this.systems.filter(s => s.plugin !== plugin);
    this.dirty = true;
  }

  private build(): void {
    this.stages.clear();
    for (const phase of PHASES) {
      const list = this.systems.filter(s => s.phase === phase);
      const stageOf = new Map<string, number>();
      const remaining = [...list];
      const stages: Entry[][] = [];
      // after 관계를 따라 위상 정렬하면서, 앞 시스템과 충돌하면 뒤 스테이지로 민다.
      let guard = remaining.length * remaining.length + 1;
      while (remaining.length) {
        if (guard-- < 0) throw new Error(`${phase} 단계 시스템의 after 관계에 순환이 있다: ${remaining.map(s => s.name).join(', ')}`);
        const idx = remaining.findIndex(s => (s.after ?? []).every(a => stageOf.has(a) || !list.some(x => x.name === a)));
        if (idx < 0) throw new Error(`${phase} 단계 시스템의 after 관계에 순환이 있다: ${remaining.map(s => s.name).join(', ')}`);
        const s = remaining.splice(idx, 1)[0];
        let stage = 0;
        for (const a of s.after ?? []) if (stageOf.has(a)) stage = Math.max(stage, stageOf.get(a)! + 1);
        for (const [name, st] of stageOf) {
          const other = list.find(x => x.name === name)!;
          if (conflicts(s, other)) stage = Math.max(stage, st + 1);
        }
        stageOf.set(s.name, stage);
        (stages[stage] ??= []).push(s);
      }
      this.stages.set(phase, stages.filter(Boolean));
    }
    this.dirty = false;
  }

  runPhase(phase: Phase, frame: FrameInfo): void {
    if (this.dirty) this.build();
    const now = this.profiler.now;
    for (const stage of this.stages.get(phase)!) {
      for (const s of stage) {
        const t0 = now();
        s.run(frame);
        this.profiler.record(s.slot, now() - t0);
      }
    }
  }

  plan(): StagePlan[] {
    if (this.dirty) this.build();
    return PHASES.map(phase => ({phase, stages: this.stages.get(phase)!.map(st => st.map(s => s.name))}));
  }
}
