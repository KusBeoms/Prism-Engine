// 입자 창: 방출기 목록·값 칸, 터뜨리기·다시 시작(particles.*)
import {field, nodePanel, type CustomPanel, type PanelContext} from '@prism/editor';

interface ParticleInfo {emitters: {id: number; name: string; estimate: number; emitting: boolean}[]; count: number; particles_estimate: number; gpu_bytes: number}

export function particlePanel(ctx: PanelContext): CustomPanel {
  const f = field<ParticleInfo>('particle_emitter');
  let count = 100;
  return nodePanel<ParticleInfo>(ctx, {
    component: 'particle_emitter', shape: 'particle_emitter', noun: '입자 방출기', info: 'particles.info',
    items: (i) => i.emitters.map((e) => ({id: e.id, name: e.name, detail: e.emitting ? `입자 ${e.estimate}개쯤` : '멈춤'})),
    summary: (i) => i.count ? `방출기 ${i.count}개 · 산 입자 ${i.particles_estimate}개쯤 · GPU ${(i.gpu_bytes / 1048576).toFixed(1)} MB` : '씬에 입자 방출기가 없음',
    presets: {list: 'particles.presets', apply: 'particles.preset'},
    actions: ({call, state}) => [
      ['터뜨리기', () => call('particles.burst', {ids: state()!.ids, count}), true],
      ['다시 시작', () => call('particles.restart', {ids: state()!.ids}), true],
      ['모두 다시 시작', () => call('particles.restart'), false],
    ],
    sections: [
      ['내기', true, [
        f('enabled', {label: '내기'}),
        {command: 'particles.burst', key: 'count', label: '터뜨릴 수', max: 5000, read: () => count, local: (v) => {count = Number(v);}},
        f('rate', {max: 2000}), f('lifetime', {max: 30}), f('lifetime_jitter'), f('max_particles', {max: 20000})]],
      ['나오는 자리와 움직임', true, [
        f('shape'), f('shape_size', {show: (s) => s.values.shape !== 'point'}), f('direction'), f('spread'),
        f('speed', {max: 50}), f('speed_jitter'), f('gravity', {min: -2, max: 2}), f('drag', {max: 10}), f('wind'), f('spin', {max: 720}),
        f('collide'), f('bounce', {locked: (s) => s.values.collide === false ? '땅에 부딪히기를 켜야 쓴다' : null})]],
      ['모양', true, [
        f('size_start', {max: 10}), f('size_end', {max: 10}), f('size_jitter'), f('color_start'), f('opacity_start'), f('color_end'), f('opacity_end'),
        f('emissive', {max: 50}), f('blend'), f('lit')]],
    ],
  });
}
