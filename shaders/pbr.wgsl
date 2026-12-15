// PBR 경로의 메시 셰이더: 금속도·거칠기 재질을 해(방향광) 하나와 하늘 환경광(IBL)으로 칠한다.
// BRDF 식은 engine/src/gfx/brdf.cpp(CPU 판, gfx/brdf.ts 이식)와 한 줄씩 같다:
//   스펙큘러 = D_GGX · V_SmithGGX(높이 상관) · F_Schlick · 다중 산란 보정, 디퓨즈 = Lambert
//   환경광: 디퓨즈는 조도 SH 9계수, 스펙큘러는 split-sum(사전 필터 아틀라스 × DFG LUT)
// 입력: 정점 버퍼 slot 0 (stride 36): location 0 위치, 1 법선, 2 색(선형 RGB) — mesh.wgsl과 같다.
//       group(0) binding(0) 유니폼(동적 오프셋) Draw 하나에 블록 하나(224바이트). 앞 176바이트는 mesh.wgsl과 같은 배치.
//       binding(1) 환경 텍스처(RGBA16F, 32 × 193): 거칠기 6단계의 팔면체 지도를 세로로 쌓고, 맨 아래 줄 x 0..8에 조도 SH.
//       binding(2) 샘플러(선형, 가장자리 고정), binding(3) DFG LUT(32×32, rg = x, y; u = NoV, v = 거칠기).
// 출력: location 0 색(선형 HDR), 알파는 카메라까지 거리(m).
// 좌표: model은 카메라 상대 행렬(카메라가 원점). 그래서 보는 방향은 -자리다.

struct Uniforms {
  view_proj: mat4x4<f32>,
  model: mat4x4<f32>,
  sun_dir: vec4<f32>,    // xyz: 빛이 오는 쪽(정규화), w: classic 세기(여기서는 쓰지 않음)
  tint: vec4<f32>,       // rgb: 바탕색에 곱한다, a: classic 하늘빛 세기
  params: vec4<f32>,     // x: 보기 방식(0 빛, 1 빛 없이, 2 선, 3 법선), y: 1이면 정점색 대신 tint만
  sun_color: vec4<f32>,  // rgb: 해 복사 휘도(세기를 곱한 값), w: 환경광 세기
  material: vec4<f32>,   // x: 거칠기, y: 금속도, z: 비금속 반사율(0.5 → f0 0.04)
  emissive: vec4<f32>,   // rgb: 스스로 내는 빛(선형)
}

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var env_map: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var dfg_lut: texture_2d<f32>;

const PI: f32 = 3.14159265359;
const MIN_ROUGHNESS: f32 = 0.045;
const ENV_SIZE: f32 = 32.0;
const ENV_LEVELS: f32 = 6.0;

struct VsIn {
  @builtin(vertex_index) index: u32,
  @location(0) position: vec3<f32>,
  @location(1) normal: vec3<f32>,
  @location(2) color: vec3<f32>,
}

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) normal: vec3<f32>,
  @location(1) color: vec3<f32>,
  @location(2) bary: vec3<f32>,
  @location(3) rel: vec3<f32>,
}

@vertex
fn vs_main(in: VsIn) -> VsOut {
  var out: VsOut;
  let world = u.model * vec4<f32>(in.position, 1.0);
  out.position = u.view_proj * world;
  out.rel = world.xyz;
  out.normal = (u.model * vec4<f32>(in.normal, 0.0)).xyz;
  out.color = mix(in.color, vec3<f32>(1.0), u.params.y) * u.tint.rgb;
  let corner = in.index % 3u;
  out.bary = vec3<f32>(f32(corner == 0u), f32(corner == 1u), f32(corner == 2u));
  return out;
}

fn d_ggx(NoH: f32, a: f32) -> f32 {
  let a2 = a * a;
  let d = NoH * NoH * (a2 - 1.0) + 1.0;
  return a2 / (PI * d * d);
}

fn v_smith_ggx_correlated(NoV: f32, NoL: f32, a: f32) -> f32 {
  let a2 = a * a;
  let gv = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
  let gl = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
  return 0.5 / (gv + gl);
}

fn f_schlick(f0: vec3<f32>, f90: f32, VoH: f32) -> vec3<f32> {
  let m = 1.0 - VoH;
  let m2 = m * m;
  return f0 + (vec3<f32>(f90) - f0) * (m2 * m2 * m);
}

fn oct_encode(dir: vec3<f32>) -> vec2<f32> {
  let d = dir / (abs(dir.x) + abs(dir.y) + abs(dir.z));
  var p = d.xz;
  if (d.y < 0.0) {
    p = (1.0 - abs(p.yx)) * vec2<f32>(select(-1.0, 1.0, p.x >= 0.0), select(-1.0, 1.0, p.y >= 0.0));
  }
  return p * 0.5 + 0.5;
}

fn env_tile(uv: vec2<f32>, lv: f32) -> vec3<f32> {
  // 칸 안에서 반 텍셀 안쪽으로 묶어 옆 칸이 번지지 않게 한다.
  let t = clamp(uv * ENV_SIZE, vec2<f32>(0.5), vec2<f32>(ENV_SIZE - 0.5));
  let height = ENV_SIZE * ENV_LEVELS + 1.0;
  return textureSampleLevel(env_map, lin, vec2<f32>(t.x / ENV_SIZE, (t.y + lv * ENV_SIZE) / height), 0.0).rgb;
}

fn env_radiance(d: vec3<f32>, roughness: f32) -> vec3<f32> {
  let uv = oct_encode(d);
  let lod = clamp(roughness, 0.0, 1.0) * (ENV_LEVELS - 1.0);
  let l0 = floor(lod);
  return mix(env_tile(uv, l0), env_tile(uv, min(l0 + 1.0, ENV_LEVELS - 1.0)), lod - l0);
}

fn sh(k: i32) -> vec3<f32> {
  return textureLoad(env_map, vec2<i32>(k, i32(ENV_SIZE * ENV_LEVELS)), 0).rgb;
}

fn sh_irradiance(n: vec3<f32>) -> vec3<f32> {
  return sh(0) * 0.282095
    + sh(1) * (0.488603 * n.y) + sh(2) * (0.488603 * n.z) + sh(3) * (0.488603 * n.x)
    + sh(4) * (1.092548 * n.x * n.y) + sh(5) * (1.092548 * n.y * n.z)
    + sh(6) * (0.315392 * (3.0 * n.z * n.z - 1.0)) + sh(7) * (1.092548 * n.x * n.z)
    + sh(8) * (0.546274 * (n.x * n.x - n.y * n.y));
}

@fragment
fn fs_main(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  var n = normalize(in.normal);
  if (!front) { n = -n; }
  let dist = length(in.rel);
  let mode = u32(u.params.x + 0.5);
  if (mode == 1u) {
    return vec4<f32>(in.color, dist);
  }
  if (mode == 3u) {
    return vec4<f32>(n * 0.5 + 0.5, dist);
  }
  if (mode == 2u) {
    let w = fwidth(in.bary) * 1.2;
    let edge = smoothstep(vec3<f32>(0.0), w, in.bary);
    let line = 1.0 - min(min(edge.x, edge.y), edge.z);
    return vec4<f32>(mix(in.color * 0.12, mix(in.color, vec3<f32>(1.0), 0.5), line), dist);
  }
  let v = -in.rel / max(dist, 1e-6);
  let base = in.color;
  let metallic = clamp(u.material.y, 0.0, 1.0);
  let roughness = clamp(u.material.x, MIN_ROUGHNESS, 1.0);
  let a = roughness * roughness;
  let reflectance = u.material.z;
  let diffuse_color = base * (1.0 - metallic);
  let f0 = mix(vec3<f32>(0.16 * reflectance * reflectance), base, metallic);
  let NoV = max(dot(n, v), 1e-4);
  let dfg = textureSampleLevel(dfg_lut, lin, vec2<f32>(NoV, roughness), 0.0).xy;
  let comp = 1.0 + f0 * (1.0 / max(dfg.y, 1e-4) - 1.0);

  var color = vec3<f32>(0.0);
  // 해
  let l = normalize(u.sun_dir.xyz);
  let NoL = clamp(dot(n, l), 0.0, 1.0);
  if (NoL > 0.0) {
    let h = normalize(v + l);
    let NoH = clamp(dot(n, h), 0.0, 1.0);
    let LoH = clamp(dot(l, h), 0.0, 1.0);
    let spec = d_ggx(NoH, a) * v_smith_ggx_correlated(NoV, NoL, a) * f_schlick(f0, 1.0, LoH) * comp;
    color += (spec + diffuse_color / PI) * u.sun_color.rgb * NoL;
  }
  // 하늘 환경광
  let r = reflect(-v, n);
  let spec_env = env_radiance(r, roughness) * mix(vec3<f32>(dfg.x), vec3<f32>(dfg.y), f0) * comp;
  let diff_env = diffuse_color * max(sh_irradiance(n), vec3<f32>(0.0)) / PI;
  color += (spec_env + diff_env) * u.sun_color.w;
  color += u.emissive.rgb;
  return vec4<f32>(color, dist);
}
