// 재질 셰이더 (C2b): 노드 메시를 PBR로 칠하되 재질 그림(바탕색·법선)과 UV를 쓴다. 빛 식은 pbr.wgsl과 똑같다.
// 입력: 정점 버퍼 slot 0 (stride 44): location 0 위치, 1 법선, 2 색(선형 RGB), 3 UV.
//       group(0) binding(0) 유니폼 블록(256바이트): 앞 224바이트는 pbr.wgsl과 같고, maps·uv가 뒤에 붙는다.
//       binding(1) 환경 텍스처, binding(2) 샘플러(선형, 되풀이, 밉 선형), binding(3) DFG LUT — pbr.wgsl과 같다
//         (샘플러가 되풀이라 환경·LUT 좌표는 가장자리 반 텍셀 안으로 묶는다).
//       binding(4) 바탕색 그림(sRGB 값, 셰이더에서 선형으로 푼다), binding(5) 법선 그림(탄젠트 공간, rg = xy, z는 다시 구한다).
//       그림이 없는 슬롯에도 흰 1×1과 평평한 법선 1×1을 묶어 둔다(늘 같은 길로 읽는다).
// 탄젠트는 정점에 없다: 화면 미분(dpdx·dpdy)으로 위치와 UV에서 그 자리 틀을 세운다(cotangent frame).
// 출력: location 0 색(선형 HDR), 알파는 카메라까지 거리(m). fs_decal은 알파에 덮는 정도를 낸다(데칼).

struct Uniforms {
  view_proj: mat4x4<f32>,
  model: mat4x4<f32>,
  sun_dir: vec4<f32>,    // xyz: 빛이 오는 쪽(정규화), w: classic 세기(여기서는 쓰지 않음)
  tint: vec4<f32>,       // rgb: 바탕색에 곱한다, a: classic 하늘빛 세기
  params: vec4<f32>,     // x: 보기 방식(0 빛, 1 빛 없이, 2 선, 3 법선), y: 1이면 정점색 대신 tint만
  sun_color: vec4<f32>,  // rgb: 해 복사 휘도(세기를 곱한 값), w: 환경광 세기
  material: vec4<f32>,   // x: 거칠기, y: 금속도, z: 비금속 반사율(0.5 → f0 0.04)
  emissive: vec4<f32>,   // rgb: 스스로 내는 빛(선형)
  maps: vec4<f32>,       // x: 바탕색 그림 쓰기(0/1), y: 법선 그림 쓰기(0/1), z: 법선 세기
  uv: vec4<f32>,         // xy: 되풀이 배수, zw: 밀기
}

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var env_map: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var dfg_lut: texture_2d<f32>;
@group(0) @binding(4) var base_map: texture_2d<f32>;
@group(0) @binding(5) var normal_map: texture_2d<f32>;

const PI: f32 = 3.14159265359;
const MIN_ROUGHNESS: f32 = 0.045;
const ENV_SIZE: f32 = 32.0;
const ENV_LEVELS: f32 = 6.0;

struct VsIn {
  @builtin(vertex_index) index: u32,
  @location(0) position: vec3<f32>,
  @location(1) normal: vec3<f32>,
  @location(2) color: vec3<f32>,
  @location(3) uv: vec2<f32>,
}

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) normal: vec3<f32>,
  @location(1) color: vec3<f32>,
  @location(2) bary: vec3<f32>,
  @location(3) rel: vec3<f32>,
  @location(4) uv: vec2<f32>,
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
  out.uv = in.uv * u.uv.xy + u.uv.zw;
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

fn srgb_to_linear(c: vec3<f32>) -> vec3<f32> {
  let lo = c / 12.92;
  let hi = pow((c + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4));
  return select(hi, lo, c <= vec3<f32>(0.04045));
}

// 화면 미분으로 세운 탄젠트 틀 (Schüler, "Followup: Normal Mapping Without Precomputed Tangents")
fn perturb(n: vec3<f32>, dp1: vec3<f32>, dp2: vec3<f32>, duv1: vec2<f32>, duv2: vec2<f32>,
           t: vec3<f32>) -> vec3<f32> {
  let dp2perp = cross(dp2, n);
  let dp1perp = cross(n, dp1);
  let tangent = dp2perp * duv1.x + dp1perp * duv2.x;
  let bitangent = dp2perp * duv1.y + dp1perp * duv2.y;
  let len2 = max(dot(tangent, tangent), dot(bitangent, bitangent));
  if (len2 < 1e-20) {
    return n;  // UV가 늘어지지 않은 곳(모두 같은 UV): 법선 그대로
  }
  let invmax = inverseSqrt(len2);
  return normalize(tangent * invmax * t.x + bitangent * invmax * t.y + n * t.z);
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

fn shade(in: VsOut, front: bool, base_tex: vec4<f32>, nrm_tex: vec4<f32>, dp1: vec3<f32>, dp2: vec3<f32>,
         duv1: vec2<f32>, duv2: vec2<f32>) -> vec4<f32> {
  var n = normalize(in.normal);
  if (!front) { n = -n; }
  if (u.maps.y > 0.5) {
    var t = vec3<f32>(nrm_tex.xy * 2.0 - 1.0, 0.0);
    t.z = sqrt(max(1.0 - dot(t.xy, t.xy), 0.0));
    t = vec3<f32>(t.xy * u.maps.z, t.z);
    n = perturb(n, dp1, dp2, duv1, duv2, normalize(t));
  }
  let tex = select(vec3<f32>(1.0), srgb_to_linear(base_tex.rgb), u.maps.x > 0.5);
  let albedo = in.color * tex;
  let dist = length(in.rel);
  let mode = u32(u.params.x + 0.5);
  if (mode == 1u) {
    return vec4<f32>(albedo, dist);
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
  let base = albedo;
  let metallic = clamp(u.material.y, 0.0, 1.0);
  let roughness = clamp(u.material.x, MIN_ROUGHNESS, 1.0);
  let a = roughness * roughness;
  let reflectance = u.material.z;
  let diffuse_color = base * (1.0 - metallic);
  let f0 = mix(vec3<f32>(0.16 * reflectance * reflectance), base, metallic);
  let NoV = max(dot(n, v), 1e-4);
  let half_texel = 0.5 / 32.0;
  let lut_uv = clamp(vec2<f32>(NoV, roughness), vec2<f32>(half_texel), vec2<f32>(1.0 - half_texel));
  let dfg = textureSampleLevel(dfg_lut, lin, lut_uv, 0.0).xy;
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

@fragment
fn fs_main(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  // 그림 읽기와 미분은 갈래 앞에서 (늘 같은 흐름)
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  return shade(in, front, base_tex, nrm_tex, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv));
}

// 데칼(204): 같은 빛 식, 알파는 바탕색 그림의 알파 × 불투명도(params.z). 섞기 Over라 대상의 거리 칸은 그대로 남는다.
@fragment
fn fs_decal(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let c = shade(in, front, base_tex, nrm_tex, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv));
  let a = select(1.0, base_tex.a, u.maps.x > 0.5) * clamp(u.params.z, 0.0, 1.0);
  return vec4<f32>(c.rgb, a);
}
