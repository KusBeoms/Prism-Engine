// 캐스케이드 그림자(CSM): 카메라 앞을 2~4 조각으로 나눠 조각마다 해 방향 깊이 지도를 그리고(아틀라스 한 장),
// PrismMaterial이 월드 위치로 조각을 골라 4×4 쌍선형 PCF로 읽는다. three의 그림자 지도와 따로 돈다.
import {three} from '../three-compat.js';
import {cascadeSplits, fitCascade, sliceCorners, type Cascade, type Vec3} from './csm-math.js';

export interface CsmSettings {
  on: boolean;
  /** 조각 수 1~4 */
  cascades: number;
  /** 조각 하나의 지도 크기(텍셀) */
  size: number;
  /** 그림자를 그리는 가장 먼 거리(m) */
  maxDistance: number;
  /** 0 = 균등 분할, 1 = 로그 분할 */
  lambda: number;
  /** 법선 쪽 밀기(텍셀 수) */
  normalBias: number;
  /** 깊이 비교 여유 */
  depthBias: number;
  /** 조각 경계에서 섞는 폭(조각 길이 비율) */
  blend: number;
  /** 화면 밖 해 쪽 가림막까지 담는 거리(m) */
  pad: number;
}

export const defaultCsmSettings = (): CsmSettings => ({
  on: false, cascades: 4, size: 2048, maxDistance: 250, lambda: 0.8, normalBias: 1.5, depthBias: 0.0004, blend: 0.15, pad: 150,
});

interface State {
  settings: CsmSettings;
  cascades: Cascade[];
  splits: number[];
  renderMs: number;
  renders: number;
  casters: number;
  version: number;
}
const state: State = {settings: defaultCsmSettings(), cascades: [], splits: [], renderMs: 0, renders: 0, casters: 0, version: 0};
let uniforms: Record<string, {value: any}> | null = null;
let target: any = null, depthMat: any = null, cams: any[] = [];
let hidden: any[] = [], hiddenAt = -1e9;

export const csmState = (): Readonly<State> => state;
export function setCsmSettings(next: Partial<CsmSettings>): void {
  Object.assign(state.settings, next);
  state.settings.cascades = Math.max(1, Math.min(4, Math.round(state.settings.cascades)));
  state.version++;
  if (uniforms) uniforms.uCsmInfo.value.w = state.settings.on ? 1 : 0;
}

/** PrismMaterial이 그대로 붙여 쓰는 uniform(같은 객체라 매 프레임 따로 옮기지 않아도 된다). */
export function csmUniforms(): Record<string, {value: any}> {
  if (!uniforms) {
    const T = three();
    uniforms = {
      uCsmMap: {value: null},
      uCsmMatrix: {value: [0, 1, 2, 3].map(() => new T.Matrix4())},
      uCsmSplits: {value: new T.Vector4(1e9, 1e9, 1e9, 1e9)},
      uCsmInfo: {value: new T.Vector4(1, 0.15, 0, state.settings.on ? 1 : 0)},
      uCsmTexel: {value: new T.Vector4(1, 1, 1, 1)},
      uCsmBias: {value: new T.Vector4(1.5, 0.0004, 1, 1)},
    };
  }
  return uniforms;
}

/** 해 방향: 가장 밝은 방향광의 위치 − 대상(표면에서 해 쪽). 없으면 null. */
export function sunDirection(scene: any): Vec3 | null {
  let best: any = null;
  scene.traverse((o: any) => {if (o.isDirectionalLight && o.visible && o.intensity > 0 && (!best || o.intensity > best.intensity)) best = o;});
  if (!best) return null;
  best.updateMatrixWorld?.();
  best.target?.updateMatrixWorld?.();
  const a = best.matrixWorld.elements, b = best.target?.matrixWorld?.elements ?? [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1];
  const d: Vec3 = [a[12] - b[12], a[13] - b[13], a[14] - b[14]];
  const l = Math.hypot(...d);
  return l > 1e-6 ? [d[0] / l, d[1] / l, d[2] / l] : null;
}

/** 카메라와 해 방향에서 조각들을 정하고 uniform을 채운다(그리지는 않는다). */
export function updateCascades(camera: any, sun: Vec3): Cascade[] {
  const s = state.settings;
  if (!camera?.isPerspectiveCamera) return (state.cascades = []);
  camera.updateMatrixWorld?.();
  const near = Math.max(camera.near, 0.1), far = Math.min(s.maxDistance, camera.far);
  state.splits = cascadeSplits(near, far, s.cascades, s.lambda);
  state.cascades = state.splits.map((f, i) => {
    const n = i === 0 ? near : state.splits[i - 1];
    return fitCascade(sliceCorners(camera.matrixWorld.elements, camera.fov, camera.aspect, n, f), sun, s.size, s.pad);
  });
  const u = csmUniforms();
  state.cascades.forEach((c, i) => u.uCsmMatrix.value[i].fromArray(c.shadowMatrix));
  const sp = [...state.splits, 1e9, 1e9, 1e9].slice(0, 4), tx = [...state.cascades.map(c => c.texel), 1, 1, 1].slice(0, 4);
  u.uCsmSplits.value.set(sp[0], sp[1], sp[2], sp[3]);
  u.uCsmTexel.value.set(tx[0], tx[1], tx[2], tx[3]);
  u.uCsmInfo.value.set(s.cascades, s.blend, far, s.on ? 1 : 0);
  u.uCsmBias.value.set(s.normalBias, s.depthBias, 1 / (s.size * s.cascades), 1 / s.size);
  return state.cascades;
}

/** 그림자를 드리우지 않는 것: 투명, 빛나는 재질(조명 무시), 하늘 돔, 점·선. */
const skip = (o: any) => {
  if (o.userData?.prismSky || o.isPoints || o.isLine || o.isSprite) return true;
  if (!o.isMesh) return false;
  const m = Array.isArray(o.material) ? o.material[0] : o.material;
  return !m || m.transparent || m.isMeshBasicMaterial || m.userData?.noShadow;
};

/** 조각을 아틀라스에 그린다. 장면에 방향광이 없거나 카메라가 원근이 아니면 아무것도 안 한다. */
export function renderCascades(renderer: any, scene: any, camera: any, now = typeof performance !== 'undefined' ? performance.now() : 0): boolean {
  const s = state.settings;
  if (!s.on || !renderer?.render) return false;
  const sun = sunDirection(scene);
  if (!sun || !updateCascades(camera, sun).length) return false;
  const t0 = now;
  const T = three(), n = s.cascades, size = s.size, u = csmUniforms();
  if (!target || target.width !== size * n || target.height !== size) {
    target?.dispose();
    target = new T.WebGLRenderTarget(size * n, size, {format: T.RedFormat ?? T.RGBAFormat, depthBuffer: true, stencilBuffer: false});
    target.texture.generateMipmaps = false;
    const dt = new T.DepthTexture(size * n, size);
    dt.type = T.UnsignedIntType;
    dt.minFilter = dt.magFilter = T.NearestFilter;
    target.depthTexture = dt;
  }
  if (!depthMat) {
    depthMat = new T.MeshBasicMaterial({side: T.DoubleSide, colorWrite: false});
    depthMat.polygonOffset = true; depthMat.polygonOffsetFactor = 1; depthMat.polygonOffsetUnits = 1;
  }
  while (cams.length < n) {const c = new T.OrthographicCamera(); c.matrixAutoUpdate = false; cams.push(c);}
  if (now - hiddenAt > 500) {
    hidden = [];
    let casters = 0;
    scene.traverse((o: any) => {if (o.visible && skip(o)) hidden.push(o); else if (o.isMesh) casters++;});
    state.casters = casters;
    hiddenAt = now;
  }
  const prev = {rt: renderer.getRenderTarget(), override: scene.overrideMaterial, bg: scene.background, auto: renderer.autoClear,
    shadow: renderer.shadowMap?.enabled ?? false};
  const vis = hidden.map(o => o.visible);
  try {
    hidden.forEach(o => {o.visible = false;});
    scene.overrideMaterial = depthMat; scene.background = null; renderer.autoClear = false;
    if (renderer.shadowMap) renderer.shadowMap.enabled = false;
    target.scissorTest = false;
    target.viewport.set(0, 0, size * n, size);
    renderer.setRenderTarget(target);
    renderer.clear(true, true, false);
    target.scissorTest = true;
    state.cascades.forEach((c, i) => {
      const cam = cams[i];
      cam.matrix.fromArray(c.lightToWorld);
      cam.matrixWorldNeedsUpdate = true;
      cam.updateMatrixWorld(true);
      cam.projectionMatrix.fromArray(c.projection);
      if (cam.projectionMatrixInverse.invert) cam.projectionMatrixInverse.copy(cam.projectionMatrix).invert();
      else cam.projectionMatrixInverse.getInverse(cam.projectionMatrix);
      target.viewport.set(i * size, 0, size, size);
      target.scissor.set(i * size, 0, size, size);
      renderer.setRenderTarget(target);
      renderer.render(scene, cam);
    });
  } finally {
    hidden.forEach((o, k) => {o.visible = vis[k];});
    target.scissorTest = false;
    scene.overrideMaterial = prev.override; scene.background = prev.bg; renderer.autoClear = prev.auto;
    if (renderer.shadowMap) renderer.shadowMap.enabled = prev.shadow;
    renderer.setRenderTarget(prev.rt);
  }
  u.uCsmMap.value = target.depthTexture;
  state.renders++;
  state.renderMs = (typeof performance !== 'undefined' ? performance.now() : t0) - t0;
  return true;
}

/** 아틀라스 메모리(바이트): 색 1바이트 + 깊이 4바이트. */
export const csmBytes = (s: CsmSettings = state.settings) => s.size * s.size * s.cascades * 5;

export function resetCsm(): void {
  target?.dispose(); target = null;
  depthMat?.dispose(); depthMat = null;
  cams = []; hidden = []; hiddenAt = -1e9;
  // uniform 객체는 남긴다: 이미 만든 PrismMaterial이 같은 객체를 붙들고 있다.
  if (uniforms) {uniforms.uCsmMap.value = null; uniforms.uCsmInfo.value.w = 0;}
  state.settings = defaultCsmSettings(); state.cascades = []; state.splits = []; state.renders = 0; state.renderMs = 0; state.casters = 0; state.version++;
}

export const CSM_GLSL = /* glsl */ `
uniform sampler2D uCsmMap;
uniform mat4 uCsmMatrix[4];
uniform vec4 uCsmSplits;  // 조각마다 먼 끝 시점 깊이
uniform vec4 uCsmInfo;    // 조각 수, 섞는 폭, 최대 거리, 켜짐
uniform vec4 uCsmTexel;   // 조각마다 월드 텍셀 크기
uniform vec4 uCsmBias;    // 법선 밀기(텍셀), 깊이 여유, 1/아틀라스 가로, 1/아틀라스 세로
mat4 prismCsmM(int i) {
  if (i == 0) return uCsmMatrix[0];
  if (i == 1) return uCsmMatrix[1];
  if (i == 2) return uCsmMatrix[2];
  return uCsmMatrix[3];
}
float prismCsmV(vec4 v, int i) { return i == 0 ? v.x : i == 1 ? v.y : i == 2 ? v.z : v.w; }
int prismCsmIndex(float depth) {
  int count = int(uCsmInfo.x + 0.5), idx = 0;
  for (int k = 0; k < 3; k++) if (k < count - 1 && depth > prismCsmV(uCsmSplits, k)) idx = k + 1;
  return idx;
}
// 4×4 텍셀을 쌍선형 가중치로 비교한다(3×3 쌍선형 PCF와 같다).
float prismCsmPcf(vec3 c, float i) {
  float size = 1.0 / uCsmBias.w;
  vec2 t = vec2((c.x + i) * size, c.y * size) - 0.5;
  vec2 base = floor(t), f = t - base;
  float lo = i * size, hi = (i + 1.0) * size - 1.0;
  float sum = 0.0;
  for (int y = -1; y <= 2; y++) {
    float wy = y == -1 ? 1.0 - f.y : (y == 2 ? f.y : 1.0);
    for (int x = -1; x <= 2; x++) {
      float wx = x == -1 ? 1.0 - f.x : (x == 2 ? f.x : 1.0);
      vec2 q = base + vec2(float(x), float(y));
      q = vec2(clamp(q.x, lo, hi), clamp(q.y, 0.0, size - 1.0));
      float d = texture2D(uCsmMap, (q + 0.5) * uCsmBias.zw).r;
      sum += (c.z - uCsmBias.y <= d ? 1.0 : 0.0) * wx * wy;
    }
  }
  return sum / 9.0;
}
float prismCsmOne(int i, vec3 wp, vec3 nW) {
  vec4 c = prismCsmM(i) * vec4(wp + nW * (prismCsmV(uCsmTexel, i) * uCsmBias.x), 1.0);
  if (c.x < 0.0 || c.y < 0.0 || c.x > 1.0 || c.y > 1.0 || c.z > 1.0) return 1.0;
  return prismCsmPcf(c.xyz, float(i));
}
// depth: 시점 깊이(카메라 앞 거리). 조각 경계는 섞고, 마지막 조각 끝은 그림자를 서서히 뺀다.
float prismCsmShadow(vec3 wp, vec3 nW, float depth) {
  int count = int(uCsmInfo.x + 0.5);
  if (depth >= prismCsmV(uCsmSplits, count - 1)) return 1.0;
  int i = prismCsmIndex(depth);
  float s = prismCsmOne(i, wp, nW);
  float far = prismCsmV(uCsmSplits, i), near = i == 0 ? 0.0 : prismCsmV(uCsmSplits, i - 1);
  float band = (far - near) * uCsmInfo.y;
  float t = band > 0.0 ? (depth - (far - band)) / band : 0.0;
  if (t > 0.0) s = mix(s, i < count - 1 ? prismCsmOne(i + 1, wp, nW) : 1.0, clamp(t, 0.0, 1.0));
  return s;
}
`;
