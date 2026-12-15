// prism.bench: 기준 측정. host.bench(BenchHost)와 host.pipeline이 있으면 벤치를 돌린다.
// 주소에 ?bench=1이 있으면 첫 프레임에 바로 시작한다. 결과는 bench.result로 받는다.
import {definePlugin, emptyObject, type PluginManifest} from '../../kernel/index.js';
import {h} from '../../editor/forms.js';
import {BenchRunner, compareBench, TIMES, type BenchHost, type BenchResult} from '../../gfx/bench.js';

export const manifest: PluginManifest = {
  name: 'prism.bench',
  version: '0.1.0',
  engineApi: '^1.0.0',
  description: '카메라 자리 × 낮·노을·밤 기준 측정과 결과 비교',
  dependsOn: {},
  components: [],
  systems: [{name: 'bench.sample', phase: 'late', reads: [], writes: []}],
  topics: {publishes: [], subscribes: []},
  services: {provides: [], uses: []},
  commands: ['bench.run', 'bench.status', 'bench.result', 'bench.compare'],
  editorPanels: ['bench.panel'],
  mcpTools: ['bench_run', 'bench_status', 'bench_result', 'bench_compare'],
};

interface Snap {gpuTimeMs: number | null; passes: {scene: {calls: number; triangles: number}}}

export const plugin = definePlugin({
  manifest,
  setup(ctx) {
    const host = ctx.host.bench as BenchHost | undefined;
    const pipeline = ctx.host.pipeline as {snapshot(): Snap} | undefined;
    let runner: BenchRunner | null = null, last: BenchResult | null = null, prevTime = -1;
    const auto = typeof location !== 'undefined' && new URLSearchParams(location.search).get('bench') === '1';

    const start = (warmup?: number, frames?: number) => {
      if (!host) throw new Error('게임이 host.bench(카메라 자리 목록과 apply)를 넘기지 않았다');
      runner = new BenchRunner(host, {warmup, frames, userAgent: typeof navigator === 'undefined' ? '' : navigator.userAgent});
      prevTime = -1;
      return runner.progress;
    };
    if (auto && host) start();

    ctx.addSystem({name: 'bench.sample', phase: 'late', run(f) {
      if (!runner) return;
      const ms = prevTime < 0 ? 0 : (f.time - prevTime) * 1000;
      prevTime = f.time;
      if (ms <= 0) return;
      const s = pipeline?.snapshot();
      runner.step({frameMs: ms, gpuMs: s?.gpuTimeMs ?? null, calls: s?.passes.scene.calls ?? 0, triangles: s?.passes.scene.triangles ?? 0});
      if (runner.done) {last = runner.result; runner = null; ctx.log('벤치 끝');}
    }});

    ctx.addCommand({
      name: 'bench.run', title: '벤치 시작',
      description: `카메라 자리마다 ${TIMES.join('·')}로 바꾸며 데우기 프레임 뒤 측정 프레임의 프레임 간격, GPU 시간, 드로 콜을 잰다. 끝나면 bench.result로 받는다.`,
      schema: {type: 'object', additionalProperties: false, properties: {
        warmup: {type: 'integer', minimum: 0, maximum: 600, default: 30, title: '데우기 프레임'},
        frames: {type: 'integer', minimum: 10, maximum: 2000, default: 120, title: '측정 프레임'},
      }},
      run: ({warmup, frames}: {warmup?: number; frames?: number}) => ({result: start(warmup, frames)}),
    });
    ctx.addCommand({
      name: 'bench.status', title: '벤치 진행', readonly: true, schema: emptyObject,
      description: '돌고 있으면 몇 번째 자리인지, 아니면 마지막 결과가 있는지.',
      run: () => ({result: runner ? {running: true, ...runner.progress} : {running: false, hasResult: !!last}}),
    });
    ctx.addCommand({
      name: 'bench.result', title: '벤치 결과', readonly: true, schema: emptyObject,
      description: '마지막 벤치 결과(JSON). 자리·시간대마다 프레임 간격과 GPU 시간의 평균, p50, p95, 최대.',
      run: () => ({result: last}),
    });
    ctx.addCommand({
      name: 'bench.compare', title: '벤치 비교', readonly: true,
      description: '기준 결과(JSON)와 마지막 결과의 p95를 비교해 느려진 자리를 알려 준다.',
      schema: {type: 'object', additionalProperties: false, required: ['base'], properties: {
        base: {type: 'object', title: '기준 결과', properties: {}}, tolerance: {type: 'number', minimum: 0, maximum: 5, default: 0.1},
      }},
      run({base, tolerance}: {base: BenchResult; tolerance?: number}) {
        if (!last) throw new Error('아직 벤치 결과가 없다');
        return {result: compareBench(base, last, tolerance)};
      },
    });
    ctx.addPanel({id: 'bench.panel', title: '벤치', mount(el, api) {
      const out = h('pre', {class: 'prism-out'});
      const run = h('button', {}, '시작');
      run.onclick = () => { out.textContent = JSON.stringify(api.execute('bench.run', {}), null, 1); };
      const show = h('button', {}, '결과');
      show.onclick = () => { out.textContent = JSON.stringify(api.execute('bench.result', {}), null, 1); };
      el.append(run, show, out);
    }});
  },
});
