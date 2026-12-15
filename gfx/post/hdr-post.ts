// HDR 후처리 사슬: 장면을 half float 타깃에 그리고
//   블룸(13탭 다운샘플 + 텐트 업샘플 밉 사슬) → 노출(수동 EV 또는 로그 평균 휘도 자동 노출) → 톤매핑 → sRGB → FXAA
// 순서로 화면에 낸다. 모든 셰이더는 우리 것이라 r128과 최신 three에서 같은 그림이 나온다(three의 톤매핑·출력 색 공간을 쓰지 않는다).
// GPU를 CPU로 읽지 않는다: 자동 노출의 평균 휘도와 적응 값도 1×1 텍스처로 GPU 안에 둔다.
import {three, planeGeometry} from '../three-compat.js';
import {TONEMAP_GLSL, TONEMAPS, type ToneMap} from './tonemap.js';
import {jitterProjection, restoreProjection, TAA_FRAG, taaJitter} from './taa.js';
import {srgbToLinear} from '../../kit/color-space.js';
import type {createGraphicsMetrics} from '../graphics-metrics.js';

type Metrics = ReturnType<typeof createGraphicsMetrics>;

export const POST_VIEWS = ['final', 'hdr', 'bloom', 'luminance'] as const;
export type PostView = typeof POST_VIEWS[number];

export interface PostSettings {
  toneMap: ToneMap;
  /** 노출 보정(EV). 수동이면 2^ev를 곱하고, 자동이면 자동 노출 결과에 더한다. */
  exposureEV: number;
  autoExposure: boolean;
  /** 자동 노출: 평균 휘도를 이 값(중간 회색)으로 맞춘다 */
  autoKey: number;
  /** 자동 노출 범위(EV, 노출 배율의 log2) */
  autoMinEV: number;
  autoMaxEV: number;
  /** 눈 적응 속도(초당). 밝아질 때와 어두워질 때를 따로 둔다 */
  adaptUp: number;
  adaptDown: number;
  /** 블룸 세기(0 = 끔). 물리 기반이라 문턱값 없이 밝은 곳이 더 많이 번진다 */
  bloomStrength: number;
  /** 블룸 번짐 반경(업샘플 텐트 크기, 0..1) */
  bloomRadius: number;
  fxaa: boolean;
  /** 시간 누적 안티에일리어싱(TAA). 켜면 FXAA보다 먼저, HDR에서 한다 */
  taa: boolean;
  /** TAA 기록 비중(높을수록 매끈하지만 움직일 때 흐리다) */
  taaFeedback: number;
  /** 빛나는 정점색 재질(창문·네온)을 HDR에서 몇 배 밝게 할지. 블룸이 이걸 잡는다 */
  glowBoost: number;
  view: PostView;
}

export const defaultPostSettings = (): PostSettings => ({
  toneMap: 'aces', exposureEV: 0, autoExposure: false, autoKey: 0.18, autoMinEV: -4, autoMaxEV: 6,
  adaptUp: 3, adaptDown: 1, bloomStrength: 0.04, bloomRadius: 0.85, fxaa: true, taa: false, taaFeedback: 0.9, glowBoost: 4, view: 'final',
});

const VERT = /* glsl */ `varying vec2 vUv; void main() { vUv = uv; gl_Position = vec4(position.xy, 0.0, 1.0); }`;

// Jimenez 2014(COD:AW) 13탭 다운샘플. 첫 단계는 Karis 평균으로 반짝이는 점(파이어플라이)을 누른다.
const DOWN = /* glsl */ `
uniform sampler2D src; uniform vec2 texel; uniform bool karis; varying vec2 vUv;
float lum(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
vec3 kw(vec3 c) { return c / (1.0 + lum(c)); }
vec3 t(vec2 o) { return texture2D(src, vUv + o * texel).rgb; }
void main() {
  vec3 a = t(vec2(-2.0, 2.0)), b = t(vec2(0.0, 2.0)), c = t(vec2(2.0, 2.0));
  vec3 d = t(vec2(-2.0, 0.0)), e = t(vec2(0.0)), f = t(vec2(2.0, 0.0));
  vec3 g = t(vec2(-2.0, -2.0)), h = t(vec2(0.0, -2.0)), i = t(vec2(2.0, -2.0));
  vec3 j = t(vec2(-1.0, 1.0)), k = t(vec2(1.0, 1.0)), l = t(vec2(-1.0, -1.0)), m = t(vec2(1.0, -1.0));
  vec3 o;
  if (karis) {
    vec3 g0 = (a + b + d + e) * 0.25, g1 = (b + c + e + f) * 0.25, g2 = (d + e + g + h) * 0.25, g3 = (e + f + h + i) * 0.25, g4 = (j + k + l + m) * 0.25;
    vec3 w0 = kw(g0), w1 = kw(g1), w2 = kw(g2), w3 = kw(g3), w4 = kw(g4);
    float s = 0.125 * (lum(w0) / max(lum(g0), 1e-5) + lum(w1) / max(lum(g1), 1e-5) + lum(w2) / max(lum(g2), 1e-5) + lum(w3) / max(lum(g3), 1e-5)) + 0.5 * lum(w4) / max(lum(g4), 1e-5);
    o = (0.125 * (w0 + w1 + w2 + w3) + 0.5 * w4) / max(s, 1e-5);
  } else {
    o = e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
  }
  gl_FragColor = vec4(max(o, vec3(0.0)), 1.0);
}`;

const UP = /* glsl */ `
uniform sampler2D src; uniform vec2 texel; uniform float radius; varying vec2 vUv;
vec3 t(vec2 o) { return texture2D(src, vUv + o * texel * radius).rgb; }
void main() {
  vec3 s = t(vec2(0.0)) * 4.0 + (t(vec2(-1.0, 0.0)) + t(vec2(1.0, 0.0)) + t(vec2(0.0, -1.0)) + t(vec2(0.0, 1.0))) * 2.0
    + t(vec2(-1.0)) + t(vec2(1.0, -1.0)) + t(vec2(-1.0, 1.0)) + t(vec2(1.0));
  gl_FragColor = vec4(s / 16.0, 1.0);
}`;

// 휘도 로그를 64×64로, 이후 2×2 쌍선형 한 탭으로 1×1까지 줄인다(쌍선형 한 탭 = 2×2 평균).
const LUM = /* glsl */ `
uniform sampler2D src; uniform bool first; varying vec2 vUv;
void main() {
  vec4 c = texture2D(src, vUv);
  float v = first ? log2(max(dot(c.rgb, vec3(0.2126, 0.7152, 0.0722)), 1e-4)) : c.r;
  gl_FragColor = vec4(v, 0.0, 0.0, 1.0);
}`;

const ADAPT = /* glsl */ `
uniform sampler2D avgLog; uniform sampler2D prev; uniform float dt; uniform float key; uniform float minEV; uniform float maxEV;
uniform float up; uniform float down; uniform bool reset; varying vec2 vUv;
void main() {
  float avg = texture2D(avgLog, vec2(0.5)).r;
  float target = clamp(log2(key) - avg, minEV, maxEV);   // 노출 배율의 log2
  float p = reset ? target : texture2D(prev, vec2(0.5)).r;
  float speed = target > p ? up : down;
  gl_FragColor = vec4(p + (target - p) * (1.0 - exp(-dt * speed)), 0.0, 0.0, 1.0);
}`;

const COMPOSITE = /* glsl */ `
uniform sampler2D hdr; uniform sampler2D bloom; uniform sampler2D exposureTex;
uniform float bloomStrength; uniform float exposureEV; uniform bool autoExposure; uniform int toneOp; uniform int view; uniform bool lumaAlpha;
varying vec2 vUv;
${TONEMAP_GLSL}
vec3 heat(float t) { return clamp(vec3(1.5 - abs(4.0 * t - 3.0), 1.5 - abs(4.0 * t - 2.0), 1.5 - abs(4.0 * t - 1.0)), 0.0, 1.0); }
void main() {
  vec3 c = texture2D(hdr, vUv).rgb;
  vec3 b = texture2D(bloom, vUv).rgb;
  c = mix(c, b, bloomStrength);
  float ev = exposureEV + (autoExposure ? texture2D(exposureTex, vec2(0.5)).r : 0.0);
  vec3 outc;
  if (view == 1) outc = prismLinearToSrgb(clamp(c, 0.0, 1.0));
  else if (view == 2) outc = prismLinearToSrgb(prismToneMap(0, b * exp2(ev)));
  else if (view == 3) outc = heat(clamp((log2(max(prismLuminance(c), 1e-4)) + ev + 6.0) / 12.0, 0.0, 1.0));
  else outc = prismLinearToSrgb(prismToneMap(toneOp, c * exp2(ev)));
  gl_FragColor = vec4(outc, lumaAlpha ? dot(outc, vec3(0.299, 0.587, 0.114)) : 1.0);
}`;

// FXAA(Lottes) 간단판: 대각 네 이웃 휘도로 가장자리 방향을 찾아 그 방향으로 두 번 더 읽는다. 입력은 sRGB, 알파에 휘도.
const FXAA = /* glsl */ `
uniform sampler2D src; uniform vec2 texel; varying vec2 vUv;
void main() {
  float nw = texture2D(src, vUv + vec2(-1.0, -1.0) * texel).a, ne = texture2D(src, vUv + vec2(1.0, -1.0) * texel).a;
  float sw = texture2D(src, vUv + vec2(-1.0, 1.0) * texel).a, se = texture2D(src, vUv + vec2(1.0, 1.0) * texel).a;
  vec4 mc = texture2D(src, vUv); float m = mc.a;
  float lo = min(m, min(min(nw, ne), min(sw, se))), hi = max(m, max(max(nw, ne), max(sw, se)));
  if (hi - lo < max(0.0312, hi * 0.125)) { gl_FragColor = vec4(mc.rgb, 1.0); return; }
  vec2 dir = vec2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
  float reduce = max((nw + ne + sw + se) * 0.03125, 1.0 / 128.0);
  dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), -8.0, 8.0) * texel;
  vec3 a = 0.5 * (texture2D(src, vUv + dir * (1.0 / 3.0 - 0.5)).rgb + texture2D(src, vUv + dir * (2.0 / 3.0 - 0.5)).rgb);
  vec3 b = a * 0.5 + 0.25 * (texture2D(src, vUv - dir * 0.5).rgb + texture2D(src, vUv + dir * 0.5).rgb);
  float lb = dot(b, vec3(0.299, 0.587, 0.114));
  gl_FragColor = vec4((lb < lo || lb > hi) ? a : b, 1.0);
}`;

export function createHdrPost(renderer: any, metrics?: Metrics) {
  const T = three();
  const halfOpts = {minFilter: T.LinearFilter, magFilter: T.LinearFilter, format: T.RGBAFormat, type: T.HalfFloatType, depthBuffer: false, generateMipmaps: false};
  const hdr = new T.WebGLRenderTarget(1, 1, {...halfOpts, depthBuffer: true});
  hdr.depthTexture = new T.DepthTexture(1, 1);
  const history = [0, 1].map(() => new T.WebGLRenderTarget(1, 1, halfOpts));
  hdr.texture.name = 'prism-hdr';
  const ldr = new T.WebGLRenderTarget(1, 1, {minFilter: T.LinearFilter, magFilter: T.LinearFilter, format: T.RGBAFormat, type: T.UnsignedByteType, depthBuffer: false, generateMipmaps: false});
  ldr.texture.name = 'prism-ldr';
  const bloom: any[] = [];
  const lum: any[] = [];
  for (let s = 64; s >= 1; s >>= 1) lum.push(new T.WebGLRenderTarget(s, s, {...halfOpts, minFilter: T.LinearFilter}));
  const expo = [0, 1].map(() => new T.WebGLRenderTarget(1, 1, {...halfOpts, minFilter: T.NearestFilter, magFilter: T.NearestFilter}));
  const mat = (frag: string, uniforms: Record<string, any>, extra: Record<string, any> = {}) =>
    new T.ShaderMaterial({vertexShader: VERT, fragmentShader: frag, uniforms, depthTest: false, depthWrite: false, toneMapped: false, ...extra});
  const down = mat(DOWN, {src: {value: null}, texel: {value: new T.Vector2()}, karis: {value: false}});
  const up = mat(UP, {src: {value: null}, texel: {value: new T.Vector2()}, radius: {value: 1}}, {blending: T.AdditiveBlending, transparent: true});
  const lumMat = mat(LUM, {src: {value: null}, first: {value: true}});
  const adapt = mat(ADAPT, {avgLog: {value: null}, prev: {value: null}, dt: {value: 0}, key: {value: 0.18}, minEV: {value: -4}, maxEV: {value: 6},
    up: {value: 3}, down: {value: 1}, reset: {value: true}});
  const composite = mat(COMPOSITE, {hdr: {value: hdr.texture}, bloom: {value: null}, exposureTex: {value: null}, bloomStrength: {value: 0.04},
    exposureEV: {value: 0}, autoExposure: {value: false}, toneOp: {value: 0}, view: {value: 0}, lumaAlpha: {value: true}});
  const taa = mat(TAA_FRAG, {current: {value: hdr.texture}, history: {value: null}, depthTex: {value: hdr.depthTexture},
    invViewProj: {value: new T.Matrix4()}, prevViewProj: {value: new T.Matrix4()}, texel: {value: new T.Vector2()},
    jitterUv: {value: new T.Vector2()}, feedback: {value: 0.9}, clipGamma: {value: 1}, reset: {value: true}});
  const fxaa = mat(FXAA, {src: {value: ldr.texture}, texel: {value: new T.Vector2()}});
  const quadGeo = planeGeometry(2, 2), quad = new T.Mesh(quadGeo, down), screen = new T.Scene(), cam = new T.OrthographicCamera(-1, 1, 1, -1, 0, 1);
  quad.frustumCulled = false;
  screen.add(quad);
  const size = new T.Vector2(), clear = new T.Color();
  let width = 0, height = 0, ping = 0, lastNow = -1, resetExposure = true, disposed = false;
  // TAA 상태: 이번 프레임 흔들림과 흔들림 뺀 시점·투영, 지난 프레임 것, 기록 버퍼 번갈이
  const viewProj = new T.Matrix4(), prevViewProj = new T.Matrix4();
  let taaFrame = 0, taaPing = 0, taaReset = true, jittered = false, jx = 0, jy = 0, lastCamera: any = null;

  function resize() {
    renderer.getDrawingBufferSize(size);
    const w = Math.max(1, size.x), h = Math.max(1, size.y);
    if (w === width && h === height) return;
    width = w; height = h;
    hdr.setSize(w, h); ldr.setSize(w, h);
    // r128의 setSize는 깊이 텍스처 크기를 안 바꾼다: 새로 만든다.
    hdr.depthTexture.dispose();
    hdr.depthTexture = new T.DepthTexture(w, h);
    taa.uniforms.depthTex.value = hdr.depthTexture;
    for (const t of history) t.setSize(w, h);
    taaReset = true;
    for (const t of bloom) t.dispose();
    bloom.length = 0;
    let bw = w, bh = h;
    for (let i = 0; i < 6 && Math.min(bw, bh) > 8; i++) {
      bw = Math.max(1, bw >> 1); bh = Math.max(1, bh >> 1);
      bloom.push(new T.WebGLRenderTarget(bw, bh, halfOpts));
    }
    metrics?.trackTarget('hdr', {width: w, height: h, colorBytes: [8], depthBytes: 4});
    metrics?.trackTarget('ldr', {width: w, height: h, colorBytes: [4]});
    metrics?.trackTarget('taa-history', {width: w, height: h, colorBytes: [8, 8]});
    let bytes = 0;
    for (const b of bloom) bytes += b.width * b.height * 8;
    metrics?.trackTarget('bloom-chain', {width: bytes / 8, height: 1, colorBytes: [8]});
  }
  const draw = (m: any, target: any) => {quad.material = m; renderer.setRenderTarget(target); renderer.render(screen, cam);};

  /** 장면을 HDR 타깃에 그린다. 호출하는 쪽이 metrics.measure('scene', ...)로 감싼다. taa면 투영을 화소 아래로 흔든다. */
  function renderScene(scene: any, camera: any, opts: {taa?: boolean} = {}) {
    if (disposed) return;
    resize();
    jittered = !!opts.taa;
    if (camera !== lastCamera) {lastCamera = camera; taaReset = true;}
    let saved: [number, number, number, number] | null = null;
    if (jittered) {
      [jx, jy] = taaJitter(taaFrame++, 8);
      saved = jitterProjection(camera.projectionMatrix, jx, jy, width, height);
    } else taaReset = true;
    const prevTone = renderer.toneMapping, prevTarget = renderer.getRenderTarget(), prevClear = renderer.getClearColor(new T.Color()), prevAlpha = renderer.getClearAlpha();
    renderer.toneMapping = T.NoToneMapping;
    // 지우기 색(하늘)은 셰이더를 안 거친다. 예전 경로는 화면에 hex를 그대로 냈으므로, 우리 sRGB 인코딩을 거친 뒤 같은 색이 되도록
    // 색 관리가 꺼진 경우(r128, legacy 모드)에는 sRGB → 선형으로 바꿔 둔다. 켜져 있으면 three가 이미 바꿔 준다.
    const managed = !!T.ColorManagement?.enabled && parseInt(T.REVISION, 10) >= 152;
    if (!managed) renderer.setClearColor(clear.setRGB(srgbToLinear(prevClear.r), srgbToLinear(prevClear.g), srgbToLinear(prevClear.b)), prevAlpha);
    try {
      renderer.setRenderTarget(hdr);
      renderer.clear(true, true, true);
      renderer.render(scene, camera);
    } finally {
      if (saved) restoreProjection(camera.projectionMatrix, saved);
      if (jittered) viewProj.multiplyMatrices(camera.projectionMatrix, camera.matrixWorldInverse);
      renderer.toneMapping = prevTone;
      renderer.setClearColor(prevClear, prevAlpha);
      renderer.setRenderTarget(prevTarget);
    }
  }

  /** 블룸, 노출, 톤매핑, FXAA. now는 ms(자동 노출 적응에 쓴다). exposureBias는 게임이 정한 노출(EV)로 설정값에 더한다. */
  function finish(settings: PostSettings, now: number, exposureBias = 0) {
    if (disposed) return;
    const prevTarget = renderer.getRenderTarget(), autoClear = renderer.autoClear;
    renderer.autoClear = false;
    try {
      // TAA: 흔들어 그린 이번 프레임과 기록을 섞어 새 기록을 만든다. 이후 단계는 이 기록을 장면으로 본다.
      let sceneTarget = hdr;
      if (settings.taa && jittered) {
        const t = taa.uniforms, next = history[1 - taaPing];
        t.history.value = history[taaPing].texture;
        t.invViewProj.value.copy(viewProj).invert();
        t.prevViewProj.value.copy(prevViewProj);
        t.texel.value.set(1 / width, 1 / height);
        t.jitterUv.value.set(jx / width, jy / height);
        t.feedback.value = settings.taaFeedback;
        t.reset.value = taaReset;
        draw(taa, next);
        taaPing = 1 - taaPing;
        prevViewProj.copy(viewProj);
        taaReset = false;
        sceneTarget = next;
      } else taaReset = true;
      composite.uniforms.hdr.value = sceneTarget.texture;
      // 블룸: 내려가며 13탭, 올라오며 텐트를 더한다(가산 블렌딩).
      const doBloom = settings.bloomStrength > 0 || settings.view === 'bloom';
      if (doBloom && bloom.length) {
        let src = sceneTarget;
        for (let i = 0; i < bloom.length; i++) {
          down.uniforms.src.value = src.texture;
          down.uniforms.texel.value.set(1 / src.width, 1 / src.height);
          down.uniforms.karis.value = i === 0;
          renderer.setRenderTarget(bloom[i]); renderer.clear(true, false, false);
          draw(down, bloom[i]);
          src = bloom[i];
        }
        up.uniforms.radius.value = 0.5 + settings.bloomRadius;
        for (let i = bloom.length - 1; i > 0; i--) {
          up.uniforms.src.value = bloom[i].texture;
          up.uniforms.texel.value.set(1 / bloom[i].width, 1 / bloom[i].height);
          draw(up, bloom[i - 1]);
        }
      }
      // 자동 노출: 로그 휘도 평균 → 적응
      const dt = lastNow < 0 ? 0 : Math.min(0.25, Math.max(0, (now - lastNow) / 1000));
      lastNow = now;
      if (settings.autoExposure) {
        let src = sceneTarget;
        lum.forEach((t, i) => {lumMat.uniforms.src.value = src.texture; lumMat.uniforms.first.value = i === 0; draw(lumMat, t); src = t;});
        const prev = expo[ping], next = expo[1 - ping];
        adapt.uniforms.avgLog.value = lum[lum.length - 1].texture;
        adapt.uniforms.prev.value = prev.texture;
        adapt.uniforms.dt.value = dt;
        adapt.uniforms.key.value = settings.autoKey;
        adapt.uniforms.minEV.value = settings.autoMinEV;
        adapt.uniforms.maxEV.value = settings.autoMaxEV;
        adapt.uniforms.up.value = settings.adaptUp;
        adapt.uniforms.down.value = settings.adaptDown;
        adapt.uniforms.reset.value = resetExposure;
        draw(adapt, next);
        ping = 1 - ping;
        resetExposure = false;
      } else resetExposure = true;
      const u = composite.uniforms;
      u.bloom.value = bloom.length ? bloom[0].texture : sceneTarget.texture;
      u.bloomStrength.value = bloom.length ? settings.bloomStrength : 0;
      u.exposureTex.value = expo[ping].texture;
      u.exposureEV.value = settings.exposureEV + exposureBias;
      u.autoExposure.value = settings.autoExposure;
      u.toneOp.value = Math.max(0, TONEMAPS.indexOf(settings.toneMap));
      u.view.value = Math.max(0, POST_VIEWS.indexOf(settings.view));
      u.lumaAlpha.value = settings.fxaa;
      if (settings.fxaa) {
        draw(composite, ldr);
        fxaa.uniforms.texel.value.set(1 / width, 1 / height);
        draw(fxaa, prevTarget);
      } else draw(composite, prevTarget);
    } finally {
      renderer.autoClear = autoClear;
      renderer.setRenderTarget(prevTarget);
    }
  }

  function dispose() {
    if (disposed) return;
    disposed = true;
    hdr.depthTexture?.dispose();
    for (const t of [hdr, ldr, ...history, ...bloom, ...lum, ...expo]) t.dispose();
    for (const m of [down, up, lumMat, adapt, composite, fxaa, taa]) m.dispose();
    quadGeo.dispose();
    for (const k of ['hdr', 'ldr', 'taa-history', 'bloom-chain']) metrics?.untrackTarget(k);
  }
  return {renderScene, finish, dispose, state: () => ({width, height, bloomMips: bloom.length, disposed, taaFrame, jitter: [jx, jy]}), resetHistory: () => {taaReset = true;}};
}
