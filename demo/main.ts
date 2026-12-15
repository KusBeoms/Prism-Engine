// 엔진 저장소만으로 도는 시험장. 게임 없이 플러그인·에디터·MCP·벤치·브라우저 테스트를 돌린다.
// 주소 옵션: ?editor=1  ?bench=1  ?color=srgb  ?shot=<id>&time=day|dusk|night (고정 카메라, 테스트용)
import {useThree} from '../gfx/three-compat.js';
import {getColorMode} from '../kit/color-space.js';
import {createEngine} from '../kernel/index.js';
import {builtinPlugins} from '../plugins/index.js';
import {maybeOpenEditor} from '../editor/shell.js';
import {createGraphicsPipeline} from '../gfx/pipeline.js';
import {buildProvingGround, provingGroundBench, SHOTS} from '../kit/proving-ground.js';
import {buildMaterialGallery} from '../kit/material-gallery.js';
import {createPrismMaterial} from '../gfx/prism-material.js';
import {BRDF_GLSL} from '../gfx/glsl/brdf.js';
import * as brdf from '../gfx/brdf.js';
import * as tonemap from '../gfx/post/tonemap.js';
import * as iblPrefilter from '../gfx/ibl/prefilter.js';
import * as iblSh from '../gfx/ibl/sh.js';
import * as iblEnv from '../gfx/ibl/environment.js';

const q = new URLSearchParams(location.search);
// ?three=r128이면 옛 three(0.128)를 불러 같은 장면을 그린다(업그레이드 전후 비교용).
const THREE: any = q.get('three') === 'r128' ? await import('three-r128') : await import('three');
useThree(THREE);
const renderer = new THREE.WebGLRenderer({antialias: true, preserveDrawingBuffer: q.has('shot')});
renderer.setPixelRatio(Math.min(devicePixelRatio, 2));
document.body.append(renderer.domElement);
const scene = new THREE.Scene();
const camera = new THREE.PerspectiveCamera(55, 1, 0.3, 1500);
scene.add(camera);
const pg = buildProvingGround(Number(q.get('seed') ?? 1));
scene.add(pg.root);
// 파이프라인의 그림자는 장면 바로 아래의 방향광을 찾는다.
scene.add(pg.sun, pg.sun.target);
const player = {position: camera.position, pos: camera.position};
const pipeline = createGraphicsPipeline({
  renderer, scene, camera: () => camera, player: () => player, inside: () => false,
  surfaceFinder: () => null, exposure: 1,
});
const bench = provingGroundBench(pg, camera, renderer, scene);
const engine = createEngine({plugins: builtinPlugins, host: {renderer, scene, camera: () => camera, pipeline, bench}});
maybeOpenEditor(engine);

// ?gallery=materials: 거칠기 × 금속도 재질 구를 시험장 남쪽에 세우고 그쪽을 본다.
const gallery = q.get('gallery') === 'materials';
if (gallery) {
  const g = buildMaterialGallery(p => createPrismMaterial(renderer, p).material);
  g.position.set(0, 0, 150);
  scene.add(g);
}
const fixed = SHOTS.find(s => s.id === q.get('shot'));
const time = (q.get('time') ?? 'day') as 'day' | 'dusk' | 'night';
bench.apply(fixed?.id ?? 'oblique', time);
if (gallery) {camera.position.set(0, 8, 176); camera.lookAt(0, 7.5, 150);}

const resize = () => {
  const w = innerWidth, h = innerHeight;
  renderer.setSize(w, h);
  camera.aspect = w / h;
  camera.updateProjectionMatrix();
};
resize();
addEventListener('resize', resize);

// 고정 카메라가 아니면 천천히 돈다(벤치가 돌 때는 벤치가 카메라를 정한다).
let az = 0;
const hud = document.getElementById('hud')!;
let frames = 0;
function tick(now: number) {
  engine.frame(now);
  const st = engine.commands.execute<{running: boolean}>('bench.status');
  if (!fixed && !gallery && !(st.ok && st.result?.running) && q.get('orbit') !== '0') {
    az += 0.002;
    camera.position.set(Math.sin(az) * 130, 60, Math.cos(az) * 130);
    camera.lookAt(0, 0, 0);
  }
  pipeline.updateLighting(now);
  pipeline.render();
  frames++;
  if (frames % 15 === 0) {
    const s = pipeline.snapshot();
    hud.textContent = `three r${THREE.REVISION}  색 ${getColorMode()}\n그리기 ${s.passes.scene.calls}  삼각형 ${s.passes.scene.triangles}\nGPU ${s.gpuTimeMs?.toFixed(2) ?? '측정 불가'} ms`;
  }
  document.body.dataset.frames = String(frames);
  requestAnimationFrame(tick);
}
requestAnimationFrame(tick);
(globalThis as any).prism = {engine, scene, camera, renderer, pipeline, bench, glsl: {BRDF_GLSL}, brdf, tonemap, ibl: {...iblPrefilter, ...iblSh, ...iblEnv}};
