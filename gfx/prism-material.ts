// PrismMaterial: 엔진 BRDF(gfx/glsl/brdf.ts)로 그리는 ShaderMaterial.
// - 기반색은 정점색(팔레트), 거칠기·금속도·반사율·발광은 팔레트 재질 표(gfx/material-table.ts)에서 칸 번호로 읽는다.
// - 빛은 three의 광원 uniform(방향광, 반구광, 주변광)과 그림자 마스크를 그대로 쓴다. 그래서 장면의 광원·그림자 코드는 그대로다.
// - 주변광: 환경광(gfx/ibl, prism.env)이 켜지면 SH 조도와 사전 필터 환경 지도(split-sum)를, 꺼지면 반구광 근사를 쓴다.
// r128과 최신 three 둘 다에서 돈다: 쓰는 셰이더 조각은 두 버전 모두에 있는 것만 쓰고, 이름이 바뀐 것만 버전으로 가른다.
import {BRDF_GLSL} from './glsl/brdf.js';
import {dfgLutTexture} from './dfg-lut.js';
import {envState, envTexture, ENV_LEVELS, ENV_SIZE} from './ibl/environment.js';
import {ENV_GLSL} from './ibl/prefilter.js';
import {SH_GLSL} from './ibl/sh.js';
import {LIGHT_GRID_GLSL} from './lights/light-grid.js';
import {lightsState, lightTextures} from './lights/lights-state.js';
import {CSM_GLSL, csmUniforms} from './shadows/csm.js';
import {packTable, slotsFromColors, tableVersion, TABLE_SIZE, type SurfaceParams} from './material-table.js';
import {three, threeRevision} from './three-compat.js';

/** 디버그 보기: 0 끔, 1 기반색, 2 법선, 3 거칠기, 4 금속도, 5 디퓨즈만, 6 스펙큘러만, 7 그림자, 8 재질 칸 */
export const DEBUG_VIEWS = ['off', 'baseColor', 'normal', 'roughness', 'metallic', 'diffuse', 'specular', 'shadow', 'slot', 'cascade'] as const;
export type DebugView = typeof DEBUG_VIEWS[number];

const VERTEX = /* glsl */ `
#include <common>
#include <color_pars_vertex>
#include <fog_pars_vertex>
#include <shadowmap_pars_vertex>
attribute float prismMat;
varying float vPrismMat;
varying vec3 vPrismNormal;
varying vec3 vPrismView;
varying vec3 vPrismWorld;
void main() {
  #include <color_vertex>
  #include <beginnormal_vertex>
  #include <defaultnormal_vertex>
  #include <begin_vertex>
  #include <project_vertex>
  #include <worldpos_vertex>
  #include <shadowmap_vertex>
  #include <fog_vertex>
  vPrismMat = prismMat;
  vPrismNormal = transformedNormal;
  vPrismView = -mvPosition.xyz;
  vec4 prismWp = vec4(transformed, 1.0);
  #ifdef USE_INSTANCING
  prismWp = instanceMatrix * prismWp;
  #endif
  vPrismWorld = (modelMatrix * prismWp).xyz;
}
`;

const fragment = (colorspaceChunk: string) => /* glsl */ `
uniform vec4 uPrismTable[${TABLE_SIZE}];
uniform sampler2D uDfgLut;
uniform int uPrismDebug;
uniform float uPrismExposure;
uniform vec4 uPrismOverride; // x ≥ 0이면 표 대신 이 값(갤러리 구처럼 칸이 아닌 물체별 값)
uniform float uPrismEnvOn;
uniform float uPrismEnvIntensity;
varying float vPrismMat;
varying vec3 vPrismNormal;
varying vec3 vPrismView;
varying vec3 vPrismWorld;
#include <common>
#include <packing>
#include <color_pars_fragment>
#include <fog_pars_fragment>
#include <bsdfs>
#include <lights_pars_begin>
#include <shadowmap_pars_fragment>
#include <shadowmask_pars_fragment>
${BRDF_GLSL}
${SH_GLSL}
${ENV_GLSL}
${LIGHT_GRID_GLSL}
${CSM_GLSL}

#ifdef PRISM_LEGACY_LIGHTS
  #define PRISM_LIGHT_SCALE PRISM_PI
#else
  #define PRISM_LIGHT_SCALE 1.0
#endif

void main() {
  vec3 baseColor = vec3(1.0);
  #ifdef USE_COLOR
    baseColor = vColor.rgb;
  #endif
  int slot = int(clamp(floor(vPrismMat + 0.5), 0.0, float(${TABLE_SIZE - 1})));
  vec4 m = uPrismOverride.x >= 0.0 ? uPrismOverride : uPrismTable[slot];
  PrismSurface s = prismSurface(baseColor, m.y, m.x, m.z);
  vec3 n = normalize(vPrismNormal);
  if (!gl_FrontFacing) n = -n;
  vec3 v = normalize(vPrismView);
  float NoV = max(dot(n, v), 1e-4);
  vec2 dfg = texture2D(uDfgLut, vec2(NoV, s.roughness)).xy;
  vec3 comp = prismEnergyCompensation(s.f0, dfg.y);
  float shadow = getShadowMask();
  int csmIndex = -1;
  if (uCsmInfo.w > 0.5) {
    // 캐스케이드 그림자가 켜져 있으면 three의 그림자 지도 대신 쓴다.
    shadow = prismCsmShadow(vPrismWorld, inverseTransformDirection(n, viewMatrix), vPrismView.z);
    csmIndex = vPrismView.z < uCsmInfo.z ? prismCsmIndex(vPrismView.z) : -1;
  }

  vec3 directDiffuse = vec3(0.0), directSpecular = vec3(0.0);
  #if NUM_DIR_LIGHTS > 0
  for (int i = 0; i < NUM_DIR_LIGHTS; i++) {
    // three의 방향광 direction은 시점 공간, 표면에서 광원 쪽을 가리킨다.
    prismDirectLightSplit(s, n, v, directionalLights[i].direction, directionalLights[i].color * PRISM_LIGHT_SCALE, comp, directDiffuse, directSpecular);
  }
  #endif
  directDiffuse *= shadow;
  directSpecular *= shadow;
  // 밤 조명(가로등·창문): 월드 격자 칸의 점광원. 그림자 없음.
  prismPointLights(s, n, v, vPrismWorld, comp, PRISM_LIGHT_SCALE, directDiffuse, directSpecular);

  // 주변광: 반구광 조도(디퓨즈)와, 반사 방향의 반구 색(스펙큘러 근사).
  vec3 irradiance = ambientLightColor;
  vec3 r = reflect(-v, n);
  vec3 specRadiance = ambientLightColor;
  #if NUM_HEMI_LIGHTS > 0
  for (int i = 0; i < NUM_HEMI_LIGHTS; i++) {
    vec3 up = hemisphereLights[i].direction;
    irradiance += mix(hemisphereLights[i].groundColor, hemisphereLights[i].skyColor, 0.5 * dot(n, up) + 0.5);
    specRadiance += mix(hemisphereLights[i].groundColor, hemisphereLights[i].skyColor, 0.5 * dot(r, up) + 0.5);
  }
  #endif
  irradiance *= PRISM_LIGHT_SCALE;
  specRadiance *= PRISM_LIGHT_SCALE;
  // 반구 조도를 휘도로 바꿀 때 π로 나눈다. 거칠수록 주변 스펙큘러가 반사 방향보다 넓게 퍼지므로 조도 쪽으로 섞는다.
  vec3 envRadiance = mix(specRadiance, irradiance, s.roughness) / PRISM_PI;
  if (uPrismEnvOn > 0.5) {
    // 환경광: 월드 방향으로 바꿔 SH 조도와 사전 필터 지도를 읽는다. 환경 값은 이미 광원 단위로 맞춰 구웠다.
    vec3 nW = inverseTransformDirection(n, viewMatrix);
    // 거칠수록 주 반사 방향이 법선 쪽으로 기운다(Filament getSpecularDominantDirection).
    vec3 rW = inverseTransformDirection(normalize(mix(r, n, s.a)), viewMatrix);
    irradiance = max(prismShIrradiance(nW), vec3(0.0)) * uPrismEnvIntensity + ambientLightColor * PRISM_LIGHT_SCALE;
    envRadiance = prismEnvRadiance(rW, s.roughness) * uPrismEnvIntensity;
    // 반사 방향이 면 아래로 들어가면(지평선 가림) 줄인다.
    float horizon = min(1.0 + dot(r, n), 1.0);
    envRadiance *= horizon * horizon;
  }
  vec3 ambientDiffuse = s.diffuseColor * prismFd_Lambert() * irradiance;
  vec3 ambientSpec = mix(vec3(dfg.x), vec3(dfg.y), s.f0) * comp * envRadiance;

  vec3 color = directDiffuse + directSpecular + ambientDiffuse + ambientSpec + baseColor * m.w;
  color *= uPrismExposure;

  if (uPrismDebug == 1) color = baseColor;
  else if (uPrismDebug == 2) color = n * 0.5 + 0.5;
  else if (uPrismDebug == 3) color = vec3(s.roughness);
  else if (uPrismDebug == 4) color = vec3(m.y);
  else if (uPrismDebug == 5) color = (directDiffuse + ambientDiffuse) * uPrismExposure;
  else if (uPrismDebug == 6) color = (directSpecular + ambientSpec) * uPrismExposure;
  else if (uPrismDebug == 7) color = vec3(shadow);
  else if (uPrismDebug == 8) color = vec3(fract(float(slot) * 0.618), fract(float(slot) * 0.371), fract(float(slot) * 0.137));
  else if (uPrismDebug == 9) color = (csmIndex == 0 ? vec3(1.0, 0.3, 0.3) : csmIndex == 1 ? vec3(0.3, 1.0, 0.3) : csmIndex == 2 ? vec3(0.3, 0.4, 1.0) : csmIndex == 3 ? vec3(1.0, 1.0, 0.3) : vec3(0.5)) * (0.4 + 0.6 * shadow);

  gl_FragColor = vec4(color, 1.0);
  #include <tonemapping_fragment>
  #include <${colorspaceChunk}>
  #include <fog_fragment>
}
`;

export interface PrismMaterialHandle {
  material: any;
  /** 표가 바뀌었으면 uniform을 다시 채운다. 프레임당 한 번(값이 같으면 아무것도 안 한다). */
  sync(): void;
  setDebug(view: DebugView): void;
  setExposure(k: number): void;
}

/** three가 옛 광원 단위(색에 π를 곱하지 않은 값)를 쓰는지. 그러면 PrismMaterial과 환경광은 π를 곱한다. */
export function usesLegacyLights(renderer?: any): boolean {
  const rev = threeRevision();
  return rev < 155 || (rev < 165 && !!renderer?.useLegacyLights);
}

/**
 * PrismMaterial 하나를 만든다. renderer는 광원 단위(옛 방식인지)를 정하는 데만 쓴다.
 * override를 주면 표를 보지 않고 그 값으로 그린다(재질 구 갤러리용).
 */
export function createPrismMaterial(renderer?: any, override?: SurfaceParams): PrismMaterialHandle {
  const T = three();
  const legacy = usesLegacyLights(renderer);
  const table = packTable();
  const vecs = Array.from({length: TABLE_SIZE}, (_, i) => new T.Vector4(table[i * 4], table[i * 4 + 1], table[i * 4 + 2], table[i * 4 + 3]));
  const uniforms = T.UniformsUtils.merge([T.UniformsLib.common, T.UniformsLib.fog, T.UniformsLib.lights]);
  Object.assign(uniforms, {
    uPrismTable: {value: vecs},
    uDfgLut: {value: dfgLutTexture()},
    uPrismDebug: {value: 0},
    uPrismExposure: {value: 1},
    uPrismOverride: {value: new T.Vector4(-1, 0, 0, 0)},
    uPrismEnvOn: {value: 0},
    uPrismEnvIntensity: {value: 1},
    uPrismSH: {value: Array.from({length: 9}, () => new T.Vector3())},
    uPrismEnvMap: {value: envTexture()},
    uPrismLights: {value: null},
    uPrismLightGrid: {value: null},
    uPrismGridInfo: {value: new T.Vector4()},
    uPrismGridSize: {value: new T.Vector2(1, 1)},
    uPrismLightCount: {value: 0},
    uPrismLightScale: {value: 0},
  });
  // 캐스케이드 그림자 uniform은 모든 PrismMaterial이 같은 객체를 나눠 쓴다(그림자 패스가 한 번 고치면 모두 따라간다).
  Object.assign(uniforms, csmUniforms());
  const material = new T.ShaderMaterial({
    name: 'PrismMaterial',
    uniforms, vertexShader: VERTEX, fragmentShader: fragment(threeRevision() >= 154 ? 'colorspace_fragment' : 'encodings_fragment'),
    lights: true, fog: true, vertexColors: true,
    defines: {PRISM_ENV_SIZE: ENV_SIZE.toFixed(1), PRISM_ENV_LEVELS: ENV_LEVELS.toFixed(1), ...(legacy ? {PRISM_LEGACY_LIGHTS: ''} : {})},
  });
  if (override) uniforms.uPrismOverride.value.set(override.roughness, override.metallic, override.reflectance, override.emissive);
  material.userData.keep = true;
  material.userData.prism = true;
  let seen = -1, envSeen = -1;
  const syncEnv = () => {
    const e = envState();
    if (envSeen === e.version) return;
    envSeen = e.version;
    uniforms.uPrismEnvOn.value = e.on && e.sky ? 1 : 0;
    uniforms.uPrismEnvIntensity.value = e.intensity;
    uniforms.uPrismSH.value.forEach((v: any, k: number) => v.set(e.sh[k * 3], e.sh[k * 3 + 1], e.sh[k * 3 + 2]));
  };
  let lightsSeen = -1;
  const syncLights = () => {
    const l = lightsState();
    if (lightsSeen === l.version) return;
    lightsSeen = l.version;
    const tex = lightTextures();
    uniforms.uPrismLights.value = tex.lights;
    uniforms.uPrismLightGrid.value = tex.grid;
    uniforms.uPrismGridInfo.value.set(...tex.info);
    uniforms.uPrismGridSize.value.set(...tex.gridSize);
    uniforms.uPrismLightCount.value = l.grid.count;
    uniforms.uPrismLightScale.value = l.scale;
  };
  syncEnv();
  syncLights();
  seen = tableVersion();
  return {
    material,
    sync() {
      syncEnv();
      syncLights();
      if (seen === tableVersion()) return;
      seen = tableVersion();
      packTable(table);
      for (let i = 0; i < TABLE_SIZE; i++) vecs[i].set(table[i * 4], table[i * 4 + 1], table[i * 4 + 2], table[i * 4 + 3]);
    },
    setDebug(view) {uniforms.uPrismDebug.value = Math.max(0, DEBUG_VIEWS.indexOf(view));},
    setExposure(k) {uniforms.uPrismExposure.value = k;},
  };
}

/** 지오메트리에 prismMat(팔레트 칸) 속성을 붙인다. 정점색이 없으면 0(기본값). 이미 있으면 그대로 둔다. */
export function ensureMaterialSlots(geometry: any): void {
  if (geometry.attributes.prismMat) return;
  const T = three(), n = geometry.attributes.position.count, col = geometry.attributes.color;
  const slots = col && col.itemSize === 3 ? slotsFromColors(col.array, n) : new Float32Array(n);
  geometry.setAttribute('prismMat', new T.BufferAttribute(slots, 1));
}

/** 조명을 받는 불투명 정점색 재질(Lambert·Phong·Standard)만 바꾼다. 빛나는 Basic 재질과 투명 재질은 그대로 둔다. */
const swappable = (m: any) => !!m && !Array.isArray(m) && !m.transparent && m.vertexColors &&
  (m.isMeshLambertMaterial || m.isMeshPhongMaterial || m.isMeshStandardMaterial);

/** 트리의 재질을 PrismMaterial로 바꾼다. 원래 재질은 userData에 두어 restore로 되돌린다. 바꾼 메시 수를 돌려준다. */
export function applyPrismMaterial(root: any, handle: PrismMaterialHandle): number {
  let n = 0;
  root.traverse((o: any) => {
    if (!o.isMesh || !swappable(o.material)) return;
    ensureMaterialSlots(o.geometry);
    o.userData.prismOriginalMaterial = o.material;
    o.material = handle.material;
    n++;
  });
  return n;
}

export function restoreMaterials(root: any): number {
  let n = 0;
  root.traverse((o: any) => {
    if (!o.userData?.prismOriginalMaterial) return;
    o.material = o.userData.prismOriginalMaterial;
    delete o.userData.prismOriginalMaterial;
    n++;
  });
  return n;
}
