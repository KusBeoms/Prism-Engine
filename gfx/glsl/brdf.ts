// BRDF의 GLSL ES 3.0 판. 식은 gfx/brdf.ts(CPU 판)와 한 줄씩 같다. 고치면 둘 다 고친다.
// 번들러 설정 없이 어디서나 불러지도록 .glsl 파일 대신 문자열 모듈로 둔다.
// 쓰는 쪽: ShaderMaterial의 fragmentShader 앞에 BRDF_GLSL을 붙인다. 이름은 모두 prism 접두사로 겹침을 막는다.

export const BRDF_GLSL = /* glsl */ `
#ifndef PRISM_BRDF
#define PRISM_BRDF
#define PRISM_PI 3.14159265359
#define PRISM_MIN_ROUGHNESS 0.045

float prismClampRoughness(float r) { return clamp(r, PRISM_MIN_ROUGHNESS, 1.0); }

float prismD_GGX(float NoH, float a) {
  float a2 = a * a;
  float d = NoH * NoH * (a2 - 1.0) + 1.0;
  return a2 / (PRISM_PI * d * d);
}

float prismV_SmithGGXCorrelated(float NoV, float NoL, float a) {
  float a2 = a * a;
  float gv = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
  float gl = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
  return 0.5 / (gv + gl);
}

vec3 prismF_Schlick(vec3 f0, float f90, float VoH) {
  float m = 1.0 - VoH;
  float m2 = m * m;
  return f0 + (vec3(f90) - f0) * (m2 * m2 * m);
}

float prismF_Schlick1(float f0, float f90, float VoH) {
  float m = 1.0 - VoH;
  float m2 = m * m;
  return f0 + (f90 - f0) * (m2 * m2 * m);
}

float prismFd_Lambert() { return 1.0 / PRISM_PI; }

float prismFd_Burley(float NoV, float NoL, float LoH, float a) {
  float f90 = 0.5 + 2.0 * a * LoH * LoH;
  return prismF_Schlick1(1.0, f90, NoL) * prismF_Schlick1(1.0, f90, NoV) / PRISM_PI;
}

// dfgY: DFG LUT의 y(F=1 단일 산란 반사율). 1을 주면 보정하지 않는다.
vec3 prismEnergyCompensation(vec3 f0, float dfgY) {
  return 1.0 + f0 * (1.0 / max(dfgY, 1e-4) - 1.0);
}

// 표면 한 점의 재질. 금속도·거칠기 작업 흐름에서 prismSurface()로 만든다.
struct PrismSurface {
  vec3 diffuseColor;   // baseColor·(1-metallic)
  vec3 f0;             // 비금속 0.04(반사율 0.5), 금속은 baseColor
  float roughness;     // 지각 거칠기(고정 후)
  float a;             // roughness²
};

// reflectance: 비금속 반사율 0..1 (0.5 → f0 0.04, Filament 규약)
PrismSurface prismSurface(vec3 baseColor, float metallic, float roughness, float reflectance) {
  PrismSurface s;
  s.diffuseColor = baseColor * (1.0 - metallic);
  vec3 dielectric = vec3(0.16 * reflectance * reflectance);
  s.f0 = mix(dielectric, baseColor, metallic);
  s.roughness = prismClampRoughness(roughness);
  s.a = s.roughness * s.roughness;
  return s;
}

// 방향 광 하나의 반사 휘도를 디퓨즈와 스펙큘러로 나눠 더한다(f(l,v)·NoL·광원 휘도). comp는 prismEnergyCompensation 결과.
void prismDirectLightSplit(PrismSurface s, vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 comp, inout vec3 diffuse, inout vec3 specular) {
  float NoL = clamp(dot(n, l), 0.0, 1.0);
  if (NoL <= 0.0) return;
  float NoV = max(dot(n, v), 1e-4);
  vec3 h = normalize(v + l);
  float NoH = clamp(dot(n, h), 0.0, 1.0);
  float LoH = clamp(dot(l, h), 0.0, 1.0);
  vec3 spec = prismD_GGX(NoH, s.a) * prismV_SmithGGXCorrelated(NoV, NoL, s.a) * prismF_Schlick(s.f0, 1.0, LoH) * comp;
  specular += spec * radiance * NoL;
  diffuse += s.diffuseColor * prismFd_Lambert() * radiance * NoL;
}

vec3 prismDirectLight(PrismSurface s, vec3 n, vec3 v, vec3 l, vec3 radiance, vec3 comp) {
  vec3 d = vec3(0.0), sp = vec3(0.0);
  prismDirectLightSplit(s, n, v, l, radiance, comp, d, sp);
  return d + sp;
}
#endif
`;
