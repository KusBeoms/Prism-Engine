// 재질 셰이더 (C2b): 노드 메시를 PBR로 칠하되 재질 그림(바탕색·법선)과 UV를 쓴다. 빛 식은 pbr.wgsl과 똑같다.
// 입력: 정점 버퍼 slot 0 (stride 44): location 0 위치, 1 법선, 2 색(선형 RGB), 3 UV.
//       group(0) binding(0) 유니폼 블록(256바이트): 앞 224바이트는 pbr.wgsl과 같고, maps·uv가 뒤에 붙는다.
//       binding(1) 환경 텍스처, binding(2) 샘플러(선형, 되풀이, 밉 선형), binding(3) DFG LUT — pbr.wgsl과 같다
//         (샘플러가 되풀이라 환경·LUT 좌표는 가장자리 반 텍셀 안으로 묶는다).
//       binding(4) 바탕색 그림(sRGB 값, 셰이더에서 선형으로 푼다), binding(5) 법선 그림(탄젠트 공간, rg = xy, z는 다시 구한다).
//       그림이 없는 슬롯에도 흰 1×1과 평평한 법선 1×1을 묶어 둔다(늘 같은 길로 읽는다).
//       binding(6) 해 그림자 아틀라스, binding(8) 프레임 유니폼(광원 블록) — pbr.wgsl의 binding(4)·(8)과 같은 내용.
//       binding(12) 앞 프레임 HDR 장면(화면 반사), binding(13) 평면 반사 그림 — pbr.wgsl의 binding(6)·(7)과 같은 내용.
//       binding(17) 두 몫: 거칠기·AO·금속도 그림(R 가림, G 거칠기, B 금속도, 선형. 없으면 흰 1×1)이고, fs_refract에서만 유리 뒤 장면이다
//         (텍스처 열두 장을 넘기지 않으려고 같이 쓴다. 굴절하는 유리의 거칠기·금속도는 CPU가 그림 평균을 곱해 준다).
// 탄젠트는 정점에 없다: 화면 미분(dpdx·dpdy)으로 위치와 UV에서 그 자리 틀을 세운다(cotangent frame).
// 출력: location 0 색(선형 HDR), 알파는 카메라까지 거리(m). fs_decal과 fs_blend(반투명)는 알파에 덮는 정도를 낸다. 유리(fs_tint·fs_glass·fs_refract)는 대상의 알파를 건드리지 않는다.

struct Uniforms {
  view_proj: mat4x4<f32>,
  model: mat4x4<f32>,
  sun_dir: vec4<f32>,    // xyz: 빛이 오는 쪽(정규화), w: classic 세기(여기서는 쓰지 않음)
  tint: vec4<f32>,       // rgb: 바탕색에 곱한다, a: classic 하늘빛 세기
  params: vec4<f32>,     // x: 보기 방식(0 빛, 1 빛 없이, 2 선, 3 법선), y: 1이면 정점색 대신 tint만, w: 가지마다 다른 흔들림 (0..1)
  sun_color: vec4<f32>,  // rgb: 해 복사 휘도(세기를 곱한 값), w: 환경광 세기
  material: vec4<f32>,   // x: 거칠기, y: 금속도, z: 비금속 반사율(0.5 → f0 0.04), w: 평면 반사 거울 번호 + 1 (0 아님)
  emissive: vec4<f32>,   // rgb: 스스로 내는 빛(선형), w: 바람에 흔들림 세기 (자연현상 6단계, 0 끔)
  maps: vec4<f32>,       // x: 바탕색 그림 쓰기(0/1), y: 법선 그림 쓰기(0/1), z: 법선 세기, w: 오려 내기 문턱(0 끔). 반투명은 자르는 수면 높이(카메라 상대)
  uv: vec4<f32>,         // xy: 되풀이 배수, z: 가림(AO) 그림 세기, w: 비트 (1 안개를 스스로 섞는다, 2 수면 위만, 4 수면 아래만 — 반투명·유리)
}

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var env_map: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var dfg_lut: texture_2d<f32>;
@group(0) @binding(4) var base_map: texture_2d<f32>;
@group(0) @binding(5) var normal_map: texture_2d<f32>;
@group(0) @binding(6) var shadow_map: texture_2d<f32>;  // 그림자 아틀라스: 해 단계 + 점·스포트·면광 칸 (r + g/1024 = 깊이)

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
  @invariant @builtin(position) position: vec4<f32>,  // fs_depth로 먼저 그린 깊이와 똑같아야 한다
  @location(0) normal: vec3<f32>,
  @location(1) color: vec3<f32>,
  @location(2) bary: vec3<f32>,
  @location(3) rel: vec3<f32>,
  @location(4) uv: vec2<f32>,
}

fn sway_hash(c: vec3<f32>) -> f32 {
  var q = fract(c * 0.1031);
  q = q + dot(q, q.zyx + 31.32);
  return fract((q.x + q.y) * q.z);
}

fn sway_noise(p: vec3<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  let a = mix(sway_hash(i), sway_hash(i + vec3<f32>(1.0, 0.0, 0.0)), w.x);
  let b = mix(sway_hash(i + vec3<f32>(0.0, 1.0, 0.0)), sway_hash(i + vec3<f32>(1.0, 1.0, 0.0)), w.x);
  let c = mix(sway_hash(i + vec3<f32>(0.0, 0.0, 1.0)), sway_hash(i + vec3<f32>(1.0, 0.0, 1.0)), w.x);
  let d = mix(sway_hash(i + vec3<f32>(0.0, 1.0, 1.0)), sway_hash(i + vec3<f32>(1.0, 1.0, 1.0)), w.x);
  return mix(mix(a, b, w.y), mix(c, d, w.y), w.z);
}

// 가지마다 다른 흔들림 (params.w = 메시의 wind_branches): 가운데 줄기에서 먼 정점일수록 더, 가까운 정점끼리는 비슷한 때로 움직인다.
// 모양 안을 2~3칸으로 나눈 부드러운 잡음이 때(위상)와 크기를 정한다. 진동수는 어디나 같다 (다르면 시간이 갈수록 면이 찢어진다).
fn branch_sway(p: vec3<f32>, piv: vec3<f32>, dir: vec3<f32>, speed: f32, t: f32, h: f32) -> vec3<f32> {
  let reach = 0.5 * max(length(u.model[0].xyz), length(u.model[2].xyz));
  let arm = clamp(length(p.xz) * 2.0, 0.0, 1.0);
  let cell = p * vec3<f32>(2.0, 3.0, 2.0) + fract(piv * 0.137) * 37.0;
  let ph = sway_noise(cell) * 7.0;
  let power = 0.4 + 1.2 * sway_noise(cell + vec3<f32>(17.0, 5.0, 11.0));
  let slow = sin(t * 2.1 + ph) + 0.5 * sin(t * 3.7 + ph * 1.7);
  let lift = sin(t * 2.6 + ph * 1.3 + 1.1);
  let leaf = sin(t * 9.3 + sway_noise(cell * 2.0) * 8.0) * 0.08;  // 잔가지·잎의 잔떨림
  let side = vec3<f32>(-dir.z, 0.0, dir.x);
  let amp = u.emissive.w * u.params.w * min(speed / 12.0, 1.5) * 0.11 * reach * arm * sqrt(arm) * smoothstep(0.05, 0.35, h) * power;
  return (dir * (0.6 * slow + leaf) + vec3<f32>(0.0, 0.7 * lift + leaf, 0.0) + side * 0.35 * sin(t * 1.9 + ph * 0.8)) * amp;
}

@vertex
fn vs_main(in: VsIn) -> VsOut {
  var out: VsOut;
  var world = u.model * vec4<f32>(in.position, 1.0);
  // 바람에 흔들림 (자연현상 6단계, emissive.w = 세기): 모양 밑(로컬 y -0.5)은 붙어 있고 위로 갈수록 제곱으로 더 움직인다.
  // 바람 쪽으로 밀리고, 자리마다 다른 때로 흔들린다 (돌풍처럼 두 진동수)
  if (u.emissive.w > 0.0) {
    let wv = frame.wind.xyz;
    let speed = length(wv);
    if (speed > 0.01) {
      let h = clamp(in.position.y + 0.5, 0.0, 1.0);
      let tall = length(u.model[1].xyz);
      let piv = u.model[3].xyz + frame.wet2.xyz * vec3<f32>(1.0, 0.0, 1.0);
      let ph = dot(piv, vec3<f32>(0.37, 0.0, 0.61));
      let t = frame.wind.w;
      let sway = 0.6 + 0.3 * sin(t * 1.7 + ph) + 0.15 * sin(t * 4.3 + ph * 2.1 + in.position.x * 3.0);
      let amp = u.emissive.w * min(speed / 12.0, 1.5) * 0.08 * tall * h * h;
      world = vec4<f32>(world.xyz + wv / speed * amp * sway, 1.0);
      if (u.params.w > 0.0) { world = vec4<f32>(world.xyz + branch_sway(in.position, piv, wv / speed, speed, t, h), 1.0); }
    }
  }
  out.position = u.view_proj * world;
  out.rel = world.xyz;
  out.normal = (u.model * vec4<f32>(in.normal, 0.0)).xyz;
  out.color = mix(in.color, vec3<f32>(1.0), u.params.y) * u.tint.rgb;
  let corner = in.index % 3u;
  out.bary = vec3<f32>(f32(corner == 0u), f32(corner == 1u), f32(corner == 2u));
  out.uv = in.uv * u.uv.xy;
  return out;
}

// 같은 메시를 한 번에 여러 곳에 (자동 묶기): 인스턴스마다 묶음 원점 기준 3×4 행렬(행 우선, location 5~7). u.model은 묶음의 자리다.
// 바람에 흔들리는 노드는 묶지 않으므로 흔들림은 없다.
@vertex
fn vs_instanced(in: VsIn, @location(5) r0: vec4<f32>, @location(6) r1: vec4<f32>, @location(7) r2: vec4<f32>) -> VsOut {
  var out: VsOut;
  let p = vec4<f32>(in.position, 1.0);
  let n = vec4<f32>(in.normal, 0.0);
  let world = u.model * vec4<f32>(dot(r0, p), dot(r1, p), dot(r2, p), 1.0);
  out.position = u.view_proj * world;
  out.rel = world.xyz;
  out.normal = (u.model * vec4<f32>(dot(r0, n), dot(r1, n), dot(r2, n), 0.0)).xyz;
  out.color = mix(in.color, vec3<f32>(1.0), u.params.y) * u.tint.rgb;
  let corner = in.index % 3u;
  out.bary = vec3<f32>(f32(corner == 0u), f32(corner == 1u), f32(corner == 2u));
  out.uv = in.uv * u.uv.xy;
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

// 유리(fs_glass)가 빛을 보내는 몫: 그만큼 확산이 준다
var<private> glass_pass: f32 = 0.0;
var<private> blend_lit: bool = false;  // fs_blend가 켠다: 픽셀 GI에 없는 면이라 둘레 빛을 제 광선으로 구한다
var<private> shade_n: vec3<f32> = vec3<f32>(0.0, 1.0, 0.0);  // shade가 쓴 법선 (법선 그림·젖음까지). fs_refract가 읽는다

// 바탕색·법선 그림을 입힌 면
struct Base {
  n: vec3<f32>,
  albedo: vec3<f32>,
  orm: vec3<f32>,  // 가림·거칠기·금속도 그림 값 (재질 값에 곱한다)
}

fn base_surface(in: VsOut, front: bool, base_tex: vec4<f32>, nrm_tex: vec4<f32>, orm: vec3<f32>, dp1: vec3<f32>, dp2: vec3<f32>,
                duv1: vec2<f32>, duv2: vec2<f32>) -> Base {
  var n = normalize(in.normal);
  if (!front) { n = -n; }
  if (u.maps.y > 0.5) {
    var t = vec3<f32>(nrm_tex.xy * 2.0 - 1.0, 0.0);
    t.z = sqrt(max(1.0 - dot(t.xy, t.xy), 0.0));
    t = vec3<f32>(t.xy * u.maps.z, t.z);
    n = perturb(n, dp1, dp2, duv1, duv2, normalize(t));
  }
  let tex = select(vec3<f32>(1.0), srgb_to_linear(base_tex.rgb), u.maps.x > 0.5);
  return Base(n, in.color * tex, orm);
}

// 젖음·웅덩이 (5단계)와 눈 덮임: 바탕색·거칠기·법선을 바꾼다
fn covered(in: VsOut, b: Base) -> SnowSurface {
  return snow_surface(in.rel, b.n, wet_surface(in.rel, b.n, b.albedo, clamp(u.material.x * b.orm.g, MIN_ROUGHNESS, 1.0), clamp(u.material.y * b.orm.b, 0.0, 1.0)));
}

fn shade(in: VsOut, front: bool, b: Base) -> vec4<f32> {
  let mode = u32(u.params.x + 0.5);
  if (mode != 0u) { return plain_view(in, b, mode); }
  return lit(in, front, b.orm, covered(in, b).w);
}

// 눈 깊이가 있는 프레임 (frame.snow2.w > 0): shade에 벽 밑에 쌓인 눈과 자국을 더한다
fn shade_snow(in: VsOut, front: bool, b: Base) -> vec4<f32> {
  let mode = u32(u.params.x + 0.5);
  if (mode != 0u) { return plain_view(in, b, mode); }
  return lit(in, front, b.orm, snow_relief(in.rel, b.n, covered(in, b)));
}

// 빛 없이·선·법선 보기
fn plain_view(in: VsOut, b: Base, mode: u32) -> vec4<f32> {
  let dist = length(in.rel);
  if (mode == 1u) {
    return vec4<f32>(b.albedo, dist);
  }
  if (mode == 3u) {
    return vec4<f32>(b.n * 0.5 + 0.5, dist);
  }
  let w = fwidth(in.bary) * 1.2;
  let edge = smoothstep(vec3<f32>(0.0), w, in.bary);
  let line = 1.0 - min(min(edge.x, edge.y), edge.z);
  return vec4<f32>(mix(in.color * 0.12, mix(in.color, vec3<f32>(1.0), 0.5), line), dist);
}

fn lit(in: VsOut, front: bool, orm: vec3<f32>, ws: WetSurface) -> vec4<f32> {
  let dist = length(in.rel);
  let v = -in.rel / max(dist, 1e-6);
  let metallic = clamp(u.material.y * orm.b, 0.0, 1.0);
  let n = ws.n;
  shade_n = n;
  let base = ws.base;
  let roughness = clamp(ws.rough, MIN_ROUGHNESS, 1.0);
  let a = roughness * roughness;
  let reflectance = u.material.z;
  let diffuse_color = base * (1.0 - metallic) * (1.0 - glass_pass);
  let f0 = mix(vec3<f32>(0.16 * reflectance * reflectance), base, metallic);
  let NoV = max(dot(n, v), 1e-4);
  let half_texel = 0.5 / 32.0;
  let lut_uv = clamp(vec2<f32>(NoV, roughness), vec2<f32>(half_texel), vec2<f32>(1.0 - half_texel));
  let dfg = textureSampleLevel(dfg_lut, lin, lut_uv, 0.0).xy;
  let comp = 1.0 + f0 * (1.0 / max(dfg.y, 1e-4) - 1.0);

  var color = vec3<f32>(0.0);
  // 해 (그림자 단계가 있으면 그림자)
  let l = normalize(u.sun_dir.xyz);
  let r = reflect(-v, n);
  if (dot(n, l) > 0.0) {
    let sun = (spec_term(n, v, l, NoV, a, f0, comp) + diffuse_term(n, l, diffuse_color)) * u.sun_color.rgb;
    var sh = vec3<f32>(1.0);
    if ((ray_bits() & 1u) != 0u) {
      let uu = vec2<f32>(rt_noise(in.position.xy, frame.rt0.w), rt_noise(in.position.yx, frame.rt0.w + 7.0));
      sh = rt_sun_visible(in.rel, n, l, frame.rt0.z, uu);
    } else if (frame.sky.w > 0.5) {
      sh = sun_shadow(in.rel, n, l);
    }
    color += sun * sh * cloud_sun(in.rel) * water_light(in.rel, n);
  }
  // 점·스포트·방향·면광 (C3a)
  ls_normal = normalize(select(-in.normal, in.normal, front));
  ls_noise = vec2<f32>(rt_noise(in.position.xy, frame.rt0.w + 3.0), rt_noise(in.position.yx, frame.rt0.w + 11.0));
  color += local_lights(in.rel, n, v, r, NoV, a, f0, diffuse_color, comp);
  // 하늘 환경광 (하늘 광원이 있으면 그 색을 곱한다)
  // 프로브 볼륨 안이면 하늘 조도 대신 프로브 조도(가림·튕긴 빛)를 쓰고, 하늘 대비 비율로 주변 반사도 줄인다 (C4 186)
  let env_k = u.sun_color.w * frame.sky.rgb;
  var irr = max(sh_irradiance(n), vec3<f32>(0.0)) * env_k;
  var spec_env = env_radiance(r, roughness) * mix(vec3<f32>(dfg.x), vec3<f32>(dfg.y), f0) * comp * env_k;
  let gi = probe_irradiance(in.rel, n, false);
  if (gi.w > 0.5) {
    let lw = vec3<f32>(0.2126, 0.7152, 0.0722);
    let occ = clamp(dot(gi.rgb, lw) / max(dot(irr, lw), 1e-4), 0.0, 1.0);
    spec_env = spec_env * mix(1.0, occ, 0.8);
    irr = gi.rgb;
  }
  let spec_k = mix(vec3<f32>(dfg.x), vec3<f32>(dfg.y), f0) * comp;
  // 반사 (4R): 거울이면 평면 반사 그림, 아니면 화면 반사. 레이트레이싱 반사가 켜져 있으면 rt_ambient가 다시 정한다
  let pr = planar_reflection(in.position.xy);
  if (pr.w > 0.5) {
    spec_env = pr.rgb * spec_k;
  } else {
    let ss = ssr_trace(in.rel, r, roughness, in.position.xy);
    spec_env = mix(spec_env, ss.rgb * spec_k, ss.w);
  }
  let rta = rt_ambient(in.rel, n, r, in.position.xy, roughness, spec_k, irr, spec_env, l, u.sun_color.rgb, env_k);
  // 가림 그림은 둘레 빛에만 곱한다 (해·전등은 그대로). 반사는 거칠기와 보는 각에 맞춰 덜 가린다 (Lagarde, Frostbite)
  let ao = mix(1.0, orm.r, u.uv.z);
  let spec_ao = clamp(pow(NoV + ao, exp2(-16.0 * roughness - 1.0)) - 1.0 + ao, 0.0, 1.0);
  color += rta.spec * spec_ao + diffuse_color * rta.irr * ao / PI;
  color += u.emissive.rgb;
  return vec4<f32>(color, dist);
}

// ── 광원·그림자 (C3a): binding 8 프레임 블록 (scene::FrameLightBlock과 같은 배치) ──
struct Light {
  pos: vec4<f32>,    // xyz 카메라 상대 위치, w 닿는 거리
  color: vec4<f32>,  // rgb 색 × 세기, w 종류 (0 점, 1 스포트, 2 방향, 3 사각 면광, 4 원판 면광)
  dir: vec4<f32>,    // xyz 빛이 나가는 쪽, w 바깥 원뿔 cos(반각)
  shape: vec4<f32>,  // x 안쪽 원뿔 cos(반각), y 반 가로(원판은 반지름), z 반 세로, w 0이면 그림자 단계를 쓴다(-1 안 씀)
  right: vec4<f32>,  // xyz 면광 가로 쪽
}

struct Frame {
  info: vec4<f32>,    // x 광원 수, y 그림자 단계 수(0 끔), z 그림자 세기, w 아틀라스 한 칸 크기(px)
  splits: vec4<f32>,  // 단계마다 끝 거리(m)
  texel: vec4<f32>,   // 단계마다 그림자 텍셀의 월드 크기(m)
  sky: vec4<f32>,     // rgb 하늘 환경광에 곱하는 색, w 1이면 해가 그림자 단계를 쓴다
  probe0: vec4<f32>,  // 프로브 GI (C4 186): xyz 첫 프로브(카메라 상대), w 1이면 켬
  probe1: vec4<f32>,  // xyz 축마다 프로브 수, w 세기
  probe2: vec4<f32>,  // xyz 프로브 간격(m), w 법선 쪽으로 미는 거리(m)
  rt0: vec4<f32>,     // 레이트레이싱 (C6): x 켬 비트(1 해 그림자, 2 반사, 4 가림, 8 픽셀 GI, 16 광원 그림자), y 반사 거리(m), z 해 원반 반각(rad), w 프레임 번호
  rt1: vec4<f32>,     // x 가림 반지름(m), y 가림 광선 수, z 반사하는 거칠기 한계, w 픽셀 GI 해상도 배율 (켬 비트 8)
  cascades: array<mat4x4<f32>, 4>,
  lights: array<Light, 128>,
  // 반사 (자연현상 4R)
  refl_view_proj: mat4x4<f32>,  // 카메라 상대 지금 자리 → 앞 프레임 장면 클립
  refl0: vec4<f32>,  // x 화면 반사 켬(1), y 걸음 수, z 거칠기 한계, w 두께 비율
  refl1: vec4<f32>,  // xy 장면 크기(px), z 평면 반사 켬(1), w 반사 그림을 그린 거울 번호 + 1
  refl2: vec4<f32>,  // xyz 눈 이동 (지금 눈 - 앞 눈), w 레이트레이싱 반사를 이어 가는 수 (1..16)
  clip: vec4<f32>,   // 반사 그리기에서 버릴 면: dot(xyz, p) + w < 0 (xyz가 0이면 끔)
  refl3: vec4<f32>,  // x 화면 반사 잡음 씨앗 (프레임마다 바뀐다), yzw 0
  wet: vec4<f32>,    // 젖음 (자연현상 5단계): x 젖음, y 웅덩이 물 높이, z 1/웅덩이 크기, w 내리는 것 세기
  wet2: vec4<f32>,   // xz 눈 자리 (웅덩이 되풀이 길이로 접음), w 시각 (초)
  snow: vec4<f32>,   // 눈 덮임 (자연현상 6단계): x 덮임 0..1. yz 연기 그림자 지도 밀기(m), w 1/그 지도 한 변(0이면 끔)
  wind: vec4<f32>,   // xyz 땅 가까운 바람 (m/s), w 시각 (초, 흔들림)
  water: vec4<f32>,  // 물 (자연현상 7단계): x 바다 수면 높이 (카메라 상대), y 바다 있음, z 시각, w 물빛 무늬 세기
  water2: vec4<f32>, // xy 눈 xz (1024 m로 접음), z 해빛이 1 m에 줄어드는 정도
  cloud0: vec4<f32>, // xy 해 xz / 해 y, z 1/구름 그림자 지도 한 변(0이면 끔), w 구름 위의 비율
  cloud1: vec4<f32>, // xy 칸 맞춤 밀기(m), z 구름 밑면(카메라 상대), w 1/구름 두께
  rain0: vec4<f32>,  // xy 높이 1 m에 비가 밀리는 길이, z 1/비 가림 지도 한 변(0이면 끔), w 깊이 1까지의 높이(m)
  rain1: vec4<f32>,  // xy 칸 맞춤 밀기(m), z 깊이 0의 높이(카메라 상대)
  local_tiles: array<vec4<f32>, 48>,  // 점·스포트·면광 그림자 칸 (광원 8개 × 면 6개): xy 자리(px), z 크기(px, 0 없음), w 반각의 cot
  snow2: vec4<f32>,  // 눈 위 자국 (비 가림 지도의 b): xy 자국 지도 밀기(m), z 1/그 지도 한 변(0이면 끔), w 눈 깊이(m)
  // 안개 (fog.wgsl과 같은 값): 안개 패스 뒤에 그리는 반투명·유리가 제 거리만큼 스스로 섞는다 (uv.w의 1)
  fog_sun: vec4<f32>,      // rgb 해 직사광, w 가장 짙은 가림
  fog_ambient: vec4<f32>,  // rgb 하늘빛 평균 휘도, w 거리 안개 시작(m)
  fog_albedo: vec4<f32>,   // rgb 안개 색, w 안개 켜짐(1)
  fog_dens: vec4<f32>,     // x 거리 소광, y 높이 소광(1/m), z 눈 높이 - 기준 높이(m), w H(m)
  fog_aerial: vec4<f32>,   // rgb 공기 소광(1/m), w HG g
}
// ── 젖음 (자연현상 5단계): 젖은 면은 어둡고 매끈해지고, 평평한 위 면에는 웅덩이가 고여 거울처럼 비춘다 ──
struct WetSurface {
  base: vec3<f32>,
  rough: f32,
  n: vec3<f32>,
  puddle: f32,
}

// 광선 코드를 넣은 판인가. 빌드가 이 한 줄을 false로 바꾼 래스터 판(<이름>_raster)도 만들어 레이트레이싱을 끈 화면에 쓴다 (cmake/RasterShader.cmake)
const RAYS: bool = true;
fn ray_bits() -> u32 {
  if (!RAYS) { return 0u; }
  return u32(frame.rt0.x + 0.5);
}

// 칸 번호를 256으로 접어 되풀이 (눈 자리를 그 길이로 접어도 이음매가 없다)
fn wet_hash(c: vec2<f32>) -> f32 {
  let p = c - 256.0 * floor(c / 256.0);
  let q = fract(vec3<f32>(p.xyx) * 0.1031);
  let r = q + dot(q, q.yzx + 33.33);
  return fract((r.x + r.y) * r.z);
}

fn wet_noise(p: vec2<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  return mix(mix(wet_hash(i), wet_hash(i + vec2<f32>(1.0, 0.0)), w.x),
             mix(wet_hash(i + vec2<f32>(0.0, 1.0)), wet_hash(i + vec2<f32>(1.0, 1.0)), w.x), w.y);
}

// 빗방울 물결: 0.4 m 칸마다 고리 하나가 퍼진다. 반환은 법선에 더할 xz
fn wet_ripple(xz: vec2<f32>, t: f32) -> vec2<f32> {
  let cell = floor(xz / 0.4);
  let local = xz / 0.4 - cell;
  let h = wet_hash(cell + vec2<f32>(3.0, 7.0));
  let center = vec2<f32>(wet_hash(cell + vec2<f32>(11.0, 2.0)), wet_hash(cell + vec2<f32>(5.0, 13.0))) * 0.6 + 0.2;
  let phase = fract(t * 1.3 + h);
  let d = local - center;
  let dl = max(length(d), 1e-4);
  let x = dl - phase * 0.45;
  let ring = sin(x * 50.0) * exp(-x * x * 300.0) * (1.0 - phase);
  return d / dl * ring;
}

fn wet_surface(p: vec3<f32>, n: vec3<f32>, base: vec3<f32>, rough: f32, metal: f32) -> WetSurface {
  var w: WetSurface;
  w.base = base;
  w.rough = rough;
  w.n = n;
  w.puddle = 0.0;
  let wet = frame.wet.x;
  if (wet <= 0.0 && frame.wet.y <= 0.0) { return w; }
  let open = rain_open(p, n);
  if (open <= 0.0) { return w; }
  // 위를 볼수록 물이 오래 남는다. 쇠는 물을 머금지 않아 덜 어두워진다
  let up = clamp((n.y - 0.2) / 0.7, 0.0, 1.0);
  let k = wet * open * mix(0.6, 1.0, up);
  w.base = base * mix(1.0, 0.5, k * (1.0 - metal));
  w.rough = mix(rough, min(rough, 0.15), k);
  if (frame.wet.y > 0.0 && n.y > 0.9) {
    let q = (p.xz + frame.wet2.xz) * frame.wet.z;
    let h = wet_noise(q) * 0.7 + wet_noise(q * 2.3 + vec2<f32>(7.0, 3.0)) * 0.3;
    let lvl = 1.0 - frame.wet.y * open;
    let m = smoothstep(lvl - 0.04, lvl + 0.04, h) * smoothstep(0.0, 0.5, open);
    w.puddle = m;
    w.base = mix(w.base, w.base * 0.3, m);
    w.rough = mix(w.rough, 0.02, m);
    var nn = mix(n, vec3<f32>(0.0, 1.0, 0.0), m);
    if (frame.wet.w > 0.0) {
      let rp = wet_ripple(p.xz + frame.wet2.xz, frame.wet2.w) * frame.wet.w * 0.35 * m;
      nn = nn + vec3<f32>(rp.x, 0.0, rp.y);
    }
    w.n = normalize(nn);
  }
  return w;
}

// 눌린 정도 (0 새 눈 .. 1 다 눌림, 음수면 둘레에 솟은 눈). q는 카메라 상대 xz (snow_tracks.wgsl이 비 가림 지도의 b에 그린다)
fn snow_pressed(q: vec2<f32>) -> f32 {
  let uv = (q + frame.snow2.xy) * frame.snow2.z + 0.5;
  let edge = max(abs(uv.x - 0.5), abs(uv.y - 0.5));
  if (edge >= 0.5) { return 0.0; }
  return clamp(textureSampleLevel(rain_map, lin, uv, 0.0).b, -0.3, 1.0) * (1.0 - smoothstep(0.42, 0.5, edge));
}

// ── 눈 덮임 (자연현상 6단계): 위를 보는 면부터 하얗고 거칠게. 가장자리는 잡음으로 들쭉날쭉 ──
struct SnowSurface {
  w: WetSurface,
  h: f32,  // 가장자리 잡음 0..1
  m: f32,  // 덮인 정도 0..1
}

fn snow_surface(p: vec3<f32>, n: vec3<f32>, s: WetSurface) -> SnowSurface {
  var w = s;
  let cover = frame.snow.x;
  if (cover <= 0.0) { return SnowSurface(w, 0.0, 0.0); }
  let q = (p.xz + frame.wet2.xz) * 1.7;
  let h = wet_noise(q) * 0.6 + wet_noise(q * 3.1 + vec2<f32>(9.0, 4.0)) * 0.4;
  // 덮임이 클수록 비스듬한 면까지 덮는다
  let slope = smoothstep(1.0 - cover * 0.9, 1.0 - cover * 0.9 + 0.25, n.y + (h - 0.5) * 0.3);
  let m = slope * smoothstep(0.0, 0.15, cover) * rain_open(p, n);
  w.base = mix(w.base, vec3<f32>(0.9, 0.92, 0.95), m);
  w.rough = mix(w.rough, 0.7, m);
  w.puddle = w.puddle * (1.0 - m);
  return SnowSurface(w, h, m);
}

// 눈 깊이와 자국. 눈 깊이가 있을 때만 쓰는 진입점(fs_*snow)에서만 부른다: 갈래로 꺼 두어도 이 코드가 든 것만으로
// 모든 화소가 느려지고(4K에서 도시 패스 8~10%) 셰이더 준비도 길어진다. 늘 쓰는 진입점에서 부르지 않는다
fn snow_relief(p: vec3<f32>, n: vec3<f32>, s: SnowSurface) -> WetSurface {
  var w = s.w;
  let h = s.h;
  let m = s.m;
  let deep = frame.snow2.w * frame.snow.x;  // 쌓인 깊이 (m)
  if (deep <= 0.0 || frame.rain0.z <= 0.0) { return w; }
  if (n.y < 0.7 && n.y > -0.5) {
    // 벽 밑: 바로 앞 바닥에 쌓인 높이까지 묻힌다. 벽에 붙은 눈은 조금 더 높다
    let o = p + n * 0.35;
    let uv = (o.xz - frame.rain0.xy * o.y + frame.rain1.xy) * frame.rain0.z + 0.5;
    if (all(uv > vec2<f32>(0.01)) && all(uv < vec2<f32>(0.99))) {
      let e = textureLoad(rain_map, vec2<i32>(uv * vec2<f32>(textureDimensions(rain_map))), 0);
      let ground = (e.r + e.g / 1024.0) * frame.rain0.w + frame.rain1.z;
      // 그 바닥이 비 그늘(처마 밑, 바람 반대쪽)이라 맨땅이면 벽에도 없다
      let fuv = uv + frame.rain0.xy * (o.y - ground) * frame.rain0.z;
      let fe = textureLoad(rain_map, vec2<i32>(fuv * vec2<f32>(textureDimensions(rain_map))), 0);
      let open = 1.0 - step(0.15, (fe.r + fe.g / 1024.0) * frame.rain0.w + frame.rain1.z - ground);
      let top = ground + deep * (0.9 + 0.7 * h);
      let b = smoothstep(0.0, -0.02, p.y - top) * smoothstep(-0.12, -0.04, p.y - ground) * open;
      w.base = mix(w.base, vec3<f32>(0.9, 0.92, 0.95), b);
      w.rough = mix(w.rough, 0.7, b);
      w.n = normalize(mix(w.n, normalize(n + vec3<f32>(0.0, 1.5, 0.0)), b));
    }
    return w;
  }
  if (frame.snow2.z <= 0.0 || m <= 0.01 || n.y < 0.7) { return w; }
  // 자국: 눈길을 따라 눌린 바닥까지 내려가 (시차) 그 자리의 기울기로 법선을 만든다
  let v = normalize(p);
  let slide = v.xz / max(-v.y, 0.25);
  var at = p.xz;
  var above = snow_pressed(at) * deep;  // 눈길에서 눌린 바닥까지 남은 깊이 (m)
  for (var i = 1; i <= 8; i = i + 1) {
    if (above <= 0.0) { break; }
    let d = deep * f32(i) / 8.0;
    let q = p.xz + slide * d;
    let left = snow_pressed(q) * deep - d;
    at = mix(at, q, above / max(above - min(left, 0.0), 1e-5));  // 지나쳤으면 사이를 잇는다
    above = left;
  }
  let k = snow_pressed(at);
  let t = 1.0 / (frame.snow2.z * f32(textureDimensions(rain_map).x));
  let g = vec2<f32>(snow_pressed(at + vec2<f32>(t, 0.0)) - snow_pressed(at - vec2<f32>(t, 0.0)),
                    snow_pressed(at + vec2<f32>(0.0, t)) - snow_pressed(at - vec2<f32>(0.0, t))) * deep / (2.0 * t);
  w.n = normalize(w.n + vec3<f32>(g.x, 0.0, g.y) * m);
  // 구덩이 안은 하늘을 덜 보고, 해 쪽 벽이 그늘을 드리운다
  let l = u.sun_dir.xyz;
  let wall = k - snow_pressed(at + l.xz / max(l.y, 0.2) * deep * max(k, 0.0) * 0.6);
  w.base = w.base * (1.0 - m * (0.22 * max(k, 0.0) + 0.3 * clamp(wall, 0.0, 1.0)));
  return w;
}


@group(0) @binding(8) var<uniform> frame: Frame;
@group(0) @binding(14) var cloud_map: texture_2d<f32>;  // 구름 그림자 지도 (r 해빛 비율)
@group(0) @binding(15) var rain_map: texture_2d<f32>;   // 비 가림 깊이 지도 (r + g/1024)

// 하늘이 열린 몫 0..1 (비 가림 지도): 0이면 지붕·차양이 비를 막는다. 가장자리는 부드럽게. 자리 식은 gfx/rain_cover.hpp
fn rain_open(rel: vec3<f32>, n: vec3<f32>) -> f32 {
  if (frame.rain0.z <= 0.0) { return 1.0; }
  let p = rel + n * 0.25;  // 벽은 처마 끝에서 떨어져 읽는다
  let uv = (p.xz - frame.rain0.xy * p.y + frame.rain1.xy) * frame.rain0.z + 0.5;
  let edge = max(abs(uv.x - 0.5), abs(uv.y - 0.5));
  if (edge >= 0.49) { return 1.0; }
  let size = vec2<f32>(textureDimensions(rain_map));
  let z = (p.y - frame.rain1.z) / frame.rain0.w;
  let c = uv * size - 0.5;
  let c0 = floor(c);
  let f = c - c0;
  var open = 0.0;
  // 3×3칸 넓이의 부드러운 경계: 4×4칸을 읽어 양 끝 칸은 걸친 만큼만 센다
  for (var y = -1; y <= 2; y = y + 1) {
    let wy = select(select(1.0, f.y, y == 2), 1.0 - f.y, y == -1);
    for (var x = -1; x <= 2; x = x + 1) {
      let wx = select(select(1.0, f.x, x == 2), 1.0 - f.x, x == -1);
      let e = textureLoad(rain_map, vec2<i32>(c0) + vec2<i32>(x, y), 0);
      open += select(0.0, wx * wy / 9.0, z >= e.r + e.g / 1024.0);
    }
  }
  return mix(open, 1.0, smoothstep(0.42, 0.49, edge));
}

// 구름 그림자: 해빛에 곱할 비율 (구름 양만큼 이미 고르게 줄인 해빛 기준, 1이면 그대로). 자리 식은 gfx/cloud_shadow.hpp
fn cloud_sun(p: vec3<f32>) -> f32 {
  var smoke = 1.0;
  if (frame.snow.w > 0.0) {  // 연기 그림자 (smoke_shadow.wgsl): g 두께, b 두께 × 높이. 연기보다 높은 곳은 가리지 않는다
    let q = (p.xz - frame.cloud0.xy * p.y + frame.snow.yz) * frame.snow.w + 0.5;
    if (all(q > vec2<f32>(0.0)) && all(q < vec2<f32>(1.0))) {
      let m = textureSampleLevel(cloud_map, lin, q, 0.0).gb;
      smoke = exp(-m.x * clamp((m.y / max(m.x, 1e-5) - p.y) * 0.5 + 0.5, 0.0, 1.0));
    }
  }
  if (frame.cloud0.z <= 0.0) { return smoke; }
  let uv = (p.xz - frame.cloud0.xy * p.y + frame.cloud1.xy) * frame.cloud0.z + 0.5;
  if (any(uv <= vec2<f32>(0.0)) || any(uv >= vec2<f32>(1.0))) { return smoke; }
  let s = textureSampleLevel(cloud_map, lin, uv, 0.0).r;
  return smoke * mix(s, frame.cloud0.w, clamp((p.y - frame.cloud1.z) * frame.cloud1.w, 0.0, 1.0));
}

// 물빛 무늬 (자연현상 7단계): 바다 밑 면에 해빛이 물결로 모이는 밝은 선. 휘어진 사인 격자를 세 번 겹친다.
// 반환은 해빛에 곱할 값 (물 위면 1). 깊을수록 해빛이 줄고 무늬가 흐려진다
fn water_light(p: vec3<f32>, n: vec3<f32>) -> f32 {
  if (frame.water.y < 0.5 || p.y >= frame.water.x) { return 1.0; }
  let depth = frame.water.x - p.y;
  let t = frame.water.z;
  var q = (p.xz + frame.water2.xy) * 1.6;
  var c = 0.0;
  for (var i = 0; i < 3; i = i + 1) {
    let fi = f32(i);
    q = q + vec2<f32>(sin(q.y * 1.3 + t * 0.7 + fi * 1.7), cos(q.x * 1.1 - t * 0.6 + fi * 2.3)) * 0.45;
    c = c + abs(sin(q.x * 1.7 + q.y * 1.3) * cos(q.y * 1.9 - q.x * 0.7));
  }
  let lines = pow(clamp(1.0 - c / 3.0, 0.0, 1.0), 6.0) * 2.5;
  let k = frame.water.w * smoothstep(0.0, 0.3, depth) * exp(-depth * 0.08) * max(n.y, 0.0);
  return exp(-depth * frame.water2.z) * (1.0 - 0.35 * k + lines * k);
}
@group(0) @binding(12) var prev_scene: texture_2d<f32>;  // 앞 프레임 HDR 장면 (알파 = 거리, 화면 반사)
@group(0) @binding(13) var planar_map: texture_2d<f32>;  // 평면 반사 그림 (거울 하나, 좌우 뒤집힘)

// ── 반사 (자연현상 4R): 화면 반사(앞 프레임 장면을 광선으로 걷기)와 평면 반사(거울 하나) ──
// 화면 반사: 거칠기 한계 아래 면은 반사 광선을 따라 걸으며 앞 프레임 장면의 거리(알파)를 넘는 곳을 찾는다.
// 찾으면 그 색을, 못 찾으면(화면 밖, 하늘) 환경 지도를 쓴다. 가장자리와 먼 곳은 환경 지도로 서서히 넘어간다.
fn ssr_trace(p: vec3<f32>, r: vec3<f32>, roughness: f32, frag: vec2<f32>) -> vec4<f32> {
  if (frame.refl0.x < 0.5 || roughness > frame.refl0.z) { return vec4<f32>(0.0); }
  let size = frame.refl1.xy;
  if (size.x < 1.0) { return vec4<f32>(0.0); }
  let steps = i32(frame.refl0.y);
  let dist0 = length(p);
  // 화소마다 첫 걸음을 흔든다 (걸음 사이 줄무늬를 TAA가 고르게 편다): interleaved gradient noise
  let jit = fract(52.9829189 * fract(dot(frag + vec2<f32>(5.588238 * frame.refl3.x), vec2<f32>(0.06711056, 0.00583715))));
  var t = (0.05 + dist0 * 0.004) * (0.5 + jit);
  var prev_t = 0.0;
  for (var i = 0; i < 64; i = i + 1) {
    if (i >= steps) { break; }
    let q = p + r * t;
    let c = frame.refl_view_proj * vec4<f32>(q, 1.0);
    if (c.w <= 1e-4) { break; }
    let ndc = c.xy / c.w;
    let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    if (any(uv < vec2<f32>(0.0)) || any(uv > vec2<f32>(1.0))) { break; }
    let s = textureLoad(prev_scene, clamp(vec2<i32>(uv * size), vec2<i32>(0), vec2<i32>(size) - 1), 0);
    let qd = length(q + frame.refl2.xyz);  // 앞 프레임 눈에서 거리
    // 이번 걸음에 장면 면을 넘었는가: 걸음 길이만큼의 두께 안에서 뒤로 넘었으면 닿음
    let thick = (t - prev_t) * (1.0 + frame.refl0.w) + 0.05 + qd * 0.004;
    if (s.a < 59000.0 && qd > s.a && qd - s.a < thick) {
      // 거꾸로 반을 여러 번 나눠 닿은 곳을 다듬는다
      var lo = prev_t;
      var hi = t;
      var hit_uv = uv;
      for (var k = 0; k < 6; k = k + 1) {
        let mid = 0.5 * (lo + hi);
        let qm = p + r * mid;
        let cm = frame.refl_view_proj * vec4<f32>(qm, 1.0);
        let um = vec2<f32>(cm.x / cm.w * 0.5 + 0.5, 0.5 - cm.y / cm.w * 0.5);
        let sm = textureLoad(prev_scene, clamp(vec2<i32>(um * size), vec2<i32>(0), vec2<i32>(size) - 1), 0);
        if (length(qm + frame.refl2.xyz) > sm.a) { hi = mid; hit_uv = um; } else { lo = mid; }
      }
      let col = textureLoad(prev_scene, clamp(vec2<i32>(hit_uv * size), vec2<i32>(0), vec2<i32>(size) - 1), 0).rgb;
      let edge = min(min(hit_uv.x, 1.0 - hit_uv.x), min(hit_uv.y, 1.0 - hit_uv.y));
      var w = smoothstep(0.0, 0.08, edge) * (1.0 - smoothstep(0.7, 1.0, f32(i) / f32(max(steps, 1))));
      w = w * (1.0 - smoothstep(frame.refl0.z * 0.6, frame.refl0.z, roughness));
      return vec4<f32>(col, w);
    }
    prev_t = t;
    t = t * 1.18 + 0.05;
  }
  return vec4<f32>(0.0);
}

// 평면 반사: 이 면이 이번 프레임에 반사 그림을 그린 거울(material.w = refl1.w = 거울 번호 + 1)이면
// 화면 자리의 반사 그림 (반사 카메라로 그려 좌우가 뒤집혀 있다)
fn planar_reflection(frag: vec2<f32>) -> vec4<f32> {
  if (frame.refl1.z < 0.5 || frame.refl1.w < 0.5 || abs(u.material.w - frame.refl1.w) > 0.5) { return vec4<f32>(0.0); }
  let size = vec2<f32>(textureDimensions(planar_map));
  let uv = frag / frame.refl1.xy;
  let px = vec2<i32>(vec2<f32>(1.0 - uv.x, uv.y) * size);
  return vec4<f32>(textureLoad(planar_map, clamp(px, vec2<i32>(0), vec2<i32>(size) - 1), 0).rgb, 1.0);
}

// 반사 그리기(거울 뒤 장면)에서 거울 앞쪽 것은 버린다
fn clipped(p: vec3<f32>) -> bool {
  return dot(frame.clip.xyz, frame.clip.xyz) > 0.5 && dot(frame.clip.xyz, p) + frame.clip.w < 0.0;
}
@group(0) @binding(7) var probe_map: texture_2d<f32>;  // 프로브 조도 SH (가로 9·nx, 세로 ny·nz)

// ── SH 프로브 GI (C4 186): 볼륨 안이면 둘레 프로브 8개의 조도를 섞는다 (gfx::sample_probes와 같은 식) ──
fn probe_coef(idx: vec3<i32>, k: i32) -> vec3<f32> {
  let ny = i32(frame.probe1.y + 0.5);
  return textureLoad(probe_map, vec2<i32>(idx.x * 9 + k, idx.z * ny + idx.y), 0).rgb;
}

// 볼륨 밖이면 w = 0. 안이면 rgb 조도(세기 곱함), w = 1
// see: 프로브마다 광선을 쏘아 벽 너머(바깥·벽 속) 프로브를 뺀다. 하나도 안 보이면 w = -1
fn probe_irradiance(p: vec3<f32>, n: vec3<f32>, see: bool) -> vec4<f32> {
  if (frame.probe0.w < 0.5) { return vec4<f32>(0.0); }
  let q = p + n * frame.probe2.w;
  let g = (q - frame.probe0.xyz) / frame.probe2.xyz;
  let cmax = frame.probe1.xyz - 1.0;
  if (any(g < vec3<f32>(0.0)) || any(g > cmax)) { return vec4<f32>(0.0); }
  let base = min(floor(g), max(cmax - 1.0, vec3<f32>(0.0)));
  var b: array<f32, 9>;
  b[0] = 0.282095; b[1] = 0.488603 * n.y; b[2] = 0.488603 * n.z; b[3] = 0.488603 * n.x;
  b[4] = 1.092548 * n.x * n.y; b[5] = 1.092548 * n.y * n.z; b[6] = 0.315392 * (3.0 * n.z * n.z - 1.0);
  b[7] = 1.092548 * n.x * n.z; b[8] = 0.546274 * (n.x * n.x - n.y * n.y);
  var irr = vec3<f32>(0.0);
  var sum = 0.0;
  for (var c = 0; c < 8; c = c + 1) {
    let o = vec3<f32>(f32(c & 1), f32((c >> 1u) & 1), f32((c >> 2u) & 1));
    let idx = min(base + o, cmax);
    let t = g - base;
    let tw = mix(1.0 - t, t, o);
    var w = tw.x * tw.y * tw.z;
    let dv = frame.probe0.xyz + idx * frame.probe2.xyz - q;
    let facing = dot(dv, n) / max(length(dv), 1e-4);
    w = w * ((facing + 1.0) * (facing + 1.0) * 0.25 + 0.2);
    if (see) {
      let far = length(dv);
      w = w - 0.01;  // 몫이 아주 작은 프로브는 재지 않는다 (0으로 이어져 경계가 안 보인다)
      if (w <= 0.0 || rt_trace(q, dv / max(far, 1e-4), far, true).hit) { continue; }
    }
    let ii = vec3<i32>(idx + 0.5);
    var e = vec3<f32>(0.0);
    for (var k = 0; k < 9; k = k + 1) { e += probe_coef(ii, k) * b[k]; }
    irr += w * e;
    sum += w;
  }
  if (sum <= 0.0) { return vec4<f32>(0.0, 0.0, 0.0, -1.0); }
  return vec4<f32>(max(irr / max(sum, 1e-5), vec3<f32>(0.0)) * frame.probe1.w, 1.0);
}

fn spec_term(n: vec3<f32>, v: vec3<f32>, l: vec3<f32>, NoV: f32, a: f32, f0: vec3<f32>, comp: vec3<f32>) -> vec3<f32> {
  let NoL = clamp(dot(n, l), 0.0, 1.0);
  if (NoL <= 0.0) { return vec3<f32>(0.0); }
  let h = normalize(v + l);
  let NoH = clamp(dot(n, h), 0.0, 1.0);
  let LoH = clamp(dot(l, h), 0.0, 1.0);
  return d_ggx(NoH, a) * v_smith_ggx_correlated(NoV, NoL, a) * f_schlick(f0, 1.0, LoH) * comp * NoL;
}

fn diffuse_term(n: vec3<f32>, l: vec3<f32>, diffuse_color: vec3<f32>) -> vec3<f32> {
  return diffuse_color / PI * clamp(dot(n, l), 0.0, 1.0);
}

// 닿는 거리 창 × 거리 제곱 반비례
fn falloff(range: f32, to: vec3<f32>) -> f32 {
  let d2 = max(dot(to, to), 1e-4);
  let q = d2 / max(range * range, 1e-4);
  let w = clamp(1.0 - q * q, 0.0, 1.0);
  return w * w / max(d2, 0.01);
}

// 면광 위 대표점: ray가 면에 닿는 점(없으면 p에서 가장 가까운 면 위 점)을 모양 안으로 묶는다
fn area_point(L: Light, p: vec3<f32>, ray: vec3<f32>, use_ray: bool) -> vec3<f32> {
  let c = L.pos.xyz;
  let nl = L.dir.xyz;
  let rt = L.right.xyz;
  let up = cross(nl, rt);
  var hit = p - nl * dot(p - c, nl);
  let denom = dot(ray, nl);
  if (use_ray && denom < -1e-4) {
    let t = dot(c - p, nl) / denom;
    if (t > 0.0) { hit = p + ray * t; }
  }
  var x = dot(hit - c, rt);
  var y = dot(hit - c, up);
  if (u32(L.color.w + 0.5) == 4u) {
    let k = min(1.0, L.shape.y / max(length(vec2<f32>(x, y)), 1e-6));
    x = x * k;
    y = y * k;
  } else {
    x = clamp(x, -L.shape.y, L.shape.y);
    y = clamp(y, -L.shape.z, L.shape.z);
  }
  return c + rt * x + up * y;
}

// 점·스포트·방향·면광 모두 더한다 (p, v는 카메라 상대)
fn local_lights(p: vec3<f32>, n: vec3<f32>, v: vec3<f32>, r: vec3<f32>, NoV: f32, a: f32, f0: vec3<f32>,
                diffuse_color: vec3<f32>, comp: vec3<f32>) -> vec3<f32> {
  var sum = vec3<f32>(0.0);
  let count = min(u32(frame.info.x + 0.5), 128u);
  for (var i = 0u; i < count; i = i + 1u) {
    let L = frame.lights[i];
    let kind = u32(L.color.w + 0.5);
    var add = vec3<f32>(0.0);
    if (kind == 2u) {
      let l = -L.dir.xyz;
      add = (spec_term(n, v, l, NoV, a, f0, comp) + diffuse_term(n, l, diffuse_color)) * L.color.rgb;
    } else if (kind == 3u || kind == 4u) {
      // 한쪽 면으로만 낸다. 디퓨즈는 가장 가까운 점, 스펙큘러는 반사 광선이 닿는 점 (대표점 근사)
      let pd = area_point(L, p, r, false) - p;
      let ps = area_point(L, p, r, true) - p;
      let ld = normalize(pd);
      let ls = normalize(ps);
      let ed = max(dot(-ld, L.dir.xyz), 0.0) * falloff(L.pos.w, pd);
      let es = max(dot(-ls, L.dir.xyz), 0.0) * falloff(L.pos.w, ps);
      add = (diffuse_term(n, ld, diffuse_color) * ed + spec_term(n, v, ls, NoV, a, f0, comp) * es) * L.color.rgb;
    } else {
      let to = L.pos.xyz - p;
      let l = normalize(to);
      var att = falloff(L.pos.w, to);
      if (kind == 1u) {
        let t = clamp((dot(-l, L.dir.xyz) - L.dir.w) / max(L.shape.x - L.dir.w, 1e-4), 0.0, 1.0);
        att = att * t * t;
      }
      if (att > 0.0) {
        add = (spec_term(n, v, l, NoV, a, f0, comp) + diffuse_term(n, l, diffuse_color)) * L.color.rgb * att;
      }
    }
    if (max(add.r, max(add.g, add.b)) <= 0.0) { continue; }
    // 그림자. 광선을 쏘는 곳은 여기 하나다: 셰이더 컴파일러는 부르는 곳마다 rt_trace를 펼친다 (웹의 소프트웨어 장치에서 몇 배 느려진다)
    var sh = vec3<f32>(1.0);
    if (L.shape.w >= 0.0) {
      let flags = ray_bits();
      if (kind == 2u) {
        if ((flags & 1u) == 0u) { sh = sun_shadow(p, n, -L.dir.xyz); }
      } else if ((flags & 16u) == 0u) {
        sh = local_shadow(L, p);
      }
      if ((flags & select(16u, 1u, kind == 2u)) != 0u) {
        var o = p + n * rt_bias(p);
        var d = -L.dir.xyz;
        var far = 1e6;
        if (kind != 2u) {
          o = p + ls_normal * rt_bias(p);
          let to = light_point(L) - o;
          far = length(to) - 0.05;  // 전구 모양 메시가 제 빛을 막지 않게 끝 5 cm는 보지 않는다
          d = to / max(far + 0.05, 1e-4);
        }
        if (far > 0.0) { sh = mix(vec3<f32>(1.0), rt_visible(o, d, far), select(frame.info.z, 1.0, kind == 2u)); }
      }
    }
    sum += add * sh;
  }
  return sum;
}

fn shadow_depth(c: vec2<i32>) -> f32 {
  let e = textureLoad(shadow_map, c, 0);
  return e.r + e.g / 1024.0;
}

// 그림자 지도의 색유리: b 가장 가까운 유리의 깊이, a 유리 색(4·4·3비트, 0 없음. shadow.wgsl fs_glass와 짝). z는 받는 자리의 깊이
fn shadow_tint(e: vec4<f32>, z: f32) -> vec3<f32> {
  if (e.a < 0.5 || z * 1.0005 + 2e-5 >= e.b) { return vec3<f32>(1.0); }
  let c = u32(e.a + 0.5);
  let q = vec3<f32>(vec3<u32>(c >> 7u, c >> 3u, c) & vec3<u32>(15u, 15u, 7u)) / vec3<f32>(15.0, 15.0, 7.0);
  return q * q;
}

// ── 점·스포트·면광 그림자 (local_shadows.hpp): 광원마다 칸 6개(면 축은 local_shadow_axes와 같다). 다 밝으면 1 ──
var<private> ls_noise: vec2<f32> = vec2<f32>(0.5);        // 화소 잡음 (면광의 부드러운 그림자)
var<private> ls_normal: vec3<f32> = vec3<f32>(0.0);       // 면의 원래 법선 (법선 그림·물결 전)

// 그림자 광선이 겨누는 점: 면광은 면 위 한 점을 화소마다 다르게 고른다 (TAA가 섞는다)
fn light_point(L: Light) -> vec3<f32> {
  let kind = u32(L.color.w + 0.5);
  let up = cross(L.dir.xyz, L.right.xyz);
  if (kind == 3u) {
    return L.pos.xyz + L.right.xyz * ((ls_noise.x * 2.0 - 1.0) * L.shape.y) + up * ((ls_noise.y * 2.0 - 1.0) * L.shape.z);
  }
  if (kind == 4u) {
    let q = 6.28318530718 * ls_noise.y;
    return L.pos.xyz + (L.right.xyz * cos(q) + up * sin(q)) * (L.shape.y * sqrt(ls_noise.x));
  }
  return L.pos.xyz;
}

fn local_shadow(L: Light, p: vec3<f32>) -> vec3<f32> {
  if (L.shape.w < 0.0) { return vec3<f32>(1.0); }
  let kind = u32(L.color.w + 0.5);
  let area = kind == 3u || kind == 4u;
  let up = cross(L.dir.xyz, L.right.xyz);
  let n = ls_normal;
  let first = u32(L.shape.w + 0.5);
  if (first + 5u >= 48u) { return vec3<f32>(1.0); }
  // 광원 틀에서 본 자리와 법선. 텍셀 크기만큼 법선 쪽으로 밀어 스스로 드리우는 그림자를 막는다
  let rel = p - L.pos.xyz;
  let one = frame.local_tiles[first + 1u].z < 0.5;  // 좁은 스포트는 칸 하나
  let t0 = frame.local_tiles[first];
  if (t0.z < 0.5) { return vec3<f32>(1.0); }
  let NoL = clamp(-dot(n, rel) / max(length(rel), 1e-4), 0.0, 1.0);
  let push = 2.0 * length(rel) / (t0.w * t0.z) * (1.0 + 2.0 * (1.0 - NoL));
  let q = rel + n * push;
  let c = vec3<f32>(dot(q, L.right.xyz), dot(q, up), dot(q, L.dir.xyz));
  let m = vec3<f32>(dot(n, L.right.xyz), dot(n, up), dot(n, L.dir.xyz));
  var face = 0u;
  var x = c;  // 면 축 (가로, 세로, 앞)
  var nx = m;
  let k = abs(c);
  if (!one) {
    if (k.x > k.y && k.x > k.z) {
      let s = sign(c.x);
      face = select(2u, 1u, c.x > 0.0);
      x = vec3<f32>(c.y, c.z, c.x * s);
      nx = vec3<f32>(m.y, m.z, m.x * s);
    } else if (k.y > k.z) {
      let s = sign(c.y);
      face = select(4u, 3u, c.y > 0.0);
      x = vec3<f32>(c.z, c.x, c.y * s);
      nx = vec3<f32>(m.z, m.x, m.y * s);
    } else if (c.z < 0.0) {
      face = 5u;
      x.z = -c.z;
      nx.z = -m.z;
    }
  }
  let tile = frame.local_tiles[first + face];
  if (tile.z < 0.5 || x.z <= 0.05) { return vec3<f32>(1.0); }
  let half = 0.5 * tile.w * tile.z;  // 탄젠트 1이 몇 px인가
  let mid = tile.xy + vec2<f32>(0.5 * tile.z);
  let lo = tile.xy;
  let hi = tile.xy + vec2<f32>(tile.z - 1.0);
  let tan0 = x.xy / x.z;
  let inv = 1.0 / max(L.pos.w, 0.01);
  let texel = x.z / half;
  var lit = vec3<f32>(0.0);
  if (!area) {
    // 4×4 텍셀, 끝 텍셀은 걸친 만큼만 (3×3 상자를 미끄러지듯 옮긴 것과 같다)
    let at = mid + tan0 * half - 0.5;
    let f = fract(at);
    let d = 1.0 - x.z * inv + 0.5 * texel * inv + 2e-5;
    for (var j = 0; j < 4; j = j + 1) {
      let wy = select(select(1.0, 1.0 - f.y, j == 0), f.y, j == 3);
      for (var i = 0; i < 4; i = i + 1) {
        let wx = select(select(1.0, 1.0 - f.x, i == 0), f.x, i == 3);
        let t = clamp(floor(at) + vec2<f32>(f32(i - 1), f32(j - 1)), lo, hi);
        let e = textureLoad(shadow_map, vec2<i32>(t), 0);
        if (d >= e.r + e.g / 1024.0) { lit += wx * wy * shadow_tint(e, d); }
      }
    }
    return mix(vec3<f32>(1.0), lit / 9.0, frame.info.z);
  }
  // 면광: 막는 것의 평균 거리로 번짐 폭을 정한다 (PCSS). 받는 면의 평면을 따라 견주어 넓게 읽어도 스스로 가리지 않는다
  let size = select(0.5 * (L.shape.y + L.shape.z), L.shape.y, kind == 4u);
  let plane = dot(nx, x);
  let turn = 6.28318530718 * ls_noise.x;
  let find = min(size / x.z, 0.5);
  var sum = 0.0;
  var hits = 0.0;
  for (var i = 0u; i < 12u; i = i + 1u) {
    let g = turn + 2.39996323 * f32(i);
    let tn = tan0 + vec2<f32>(cos(g), sin(g)) * (find * sqrt((f32(i) + 0.5) / 12.0));
    let e = shadow_depth(vec2<i32>(clamp(floor(mid + tn * half), lo, hi)));
    let w = (1.0 - e) / inv;
    let den = dot(nx, vec3<f32>(tn, 1.0));
    if (plane * den > 0.0 && e > 0.0 && w < min(plane / den, x.z * 2.0) - texel) {
      sum += w;
      hits += 1.0;
    }
  }
  if (hits < 0.5) {  // 막는 것이 없다: 유리 색만 본다
    let e = textureLoad(shadow_map, vec2<i32>(clamp(floor(mid + tan0 * half), lo, hi)), 0);
    return mix(vec3<f32>(1.0), shadow_tint(e, 1.0 - x.z * inv), frame.info.z);
  }
  let zb = max(sum / hits, 0.05);
  let wide = clamp(size * max(x.z - zb, 0.0) / (x.z * zb), 1.5 / half, 0.5);
  for (var i = 0u; i < 24u; i = i + 1u) {
    let g = turn + 2.39996323 * f32(i);
    let tn = tan0 + vec2<f32>(cos(g), sin(g)) * (wide * sqrt((f32(i) + 0.5) / 24.0));
    let texel4 = textureLoad(shadow_map, vec2<i32>(clamp(floor(mid + tn * half), lo, hi)), 0);
    let e = texel4.r + texel4.g / 1024.0;
    let w = (1.0 - e) / inv;
    let den = dot(nx, vec3<f32>(tn, 1.0));
    let hit = plane * den > 0.0 && e > 0.0 && w < min(plane / den, x.z * 2.0) - texel;
    if (!hit) { lit += shadow_tint(texel4, 1.0 - x.z * inv); }
  }
  return mix(vec3<f32>(1.0), lit / 24.0, frame.info.z);
}

// 해 그림자 (단계 그림자 지도, 3×3 PCF). 1은 다 밝음.
fn sun_shadow(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>) -> vec3<f32> {
  let count = min(u32(frame.info.y + 0.5), 4u);
  if (count == 0u) { return vec3<f32>(1.0); }
  let dist = length(p);
  var ci = 4u;
  for (var c = 0u; c < count; c = c + 1u) {
    if (ci == 4u && dist < frame.splits[c]) { ci = c; }
  }
  if (ci == 4u) { return vec3<f32>(1.0); }
  // 법선 쪽으로 밀어 스스로 드리우는 그림자(여드름)를 막는다. 비스듬한 면일수록 더 민다.
  let NoL = clamp(dot(n, l), 0.0, 1.0);
  let q = p + n * frame.texel[ci] * (1.0 + 2.0 * (1.0 - NoL)) + l * frame.texel[ci];
  let s = frame.cascades[ci] * vec4<f32>(q, 1.0);
  let tile = frame.info.w;
  let lo = vec2<f32>(f32(ci % 2u), f32(ci / 2u)) * tile;
  let hi = lo + vec2<f32>(tile - 1.0);
  var lit = vec3<f32>(0.0);
  for (var dy = -1; dy <= 1; dy = dy + 1) {
    for (var dx = -1; dx <= 1; dx = dx + 1) {
      let t = clamp(floor(s.xy) + vec2<f32>(f32(dx), f32(dy)), lo, hi);
      let e = textureLoad(shadow_map, vec2<i32>(t), 0);
      if (s.z + 2e-5 >= e.r + e.g / 1024.0) { lit += shadow_tint(e, s.z); }
    }
  }
  lit = lit / 9.0;
  let end = frame.splits[count - 1u];
  let fade = clamp((end - dist) / max(end * 0.1, 1e-3), 0.0, 1.0);
  return mix(vec3<f32>(1.0), lit, frame.info.z * fade);
}

// 깊이만 먼저: 오려 낼 곳만 버린다. 색은 뒤이어 fs_main이 보이는 화소에서만 계산해 덮어쓴다.
@fragment
fn fs_depth(in: VsOut) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  if (u.maps.w > 0.0 && u.maps.x > 0.5 && base_tex.a < u.maps.w) { discard; }
  if (clipped(in.rel)) { discard; }
  return vec4<f32>(0.0);
}

@fragment
fn fs_main(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  // 그림 읽기와 미분은 갈래 앞에서 (늘 같은 흐름)
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  // 오려 내기 (잎·철망): 바탕색 그림 알파가 문턱보다 작으면 버린다
  if (u.maps.w > 0.0 && u.maps.x > 0.5 && base_tex.a < u.maps.w) { discard; }
  let c = shade(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  if (clipped(in.rel)) { discard; }
  return c;
}

// 오려 낼 것도(maps.w) 자를 것도(frame.clip) 없는 불투명한 면. 그림은 fs_main과 같고 discard만 없다:
// GPU가 가려질 화소를 셰이딩 전에 버릴 수 있다 (discard가 든 셰이더는 다 돌려 봐야 가리는지 안다)
@fragment
fn fs_opaque(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  return shade(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
}

// 데칼(204): 같은 빛 식, 알파는 바탕색 그림의 알파 × 불투명도(params.z). 섞기 Over라 대상의 거리 칸은 그대로 남는다.
@fragment
fn fs_decal(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  let c = shade(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  if (clipped(in.rel)) { discard; }
  return decal_over(c, base_tex);
}

// ── 반투명 (섞기): 덮는 몫 = 바탕색 그림 알파 × 불투명도(params.z). 섞기 Over, 깊이는 보기만 한다. 먼 것부터 그리는 차례는 CPU가 정한다 ──
struct FogPart {
  keep: vec3<f32>,  // 눈까지 오는 몫
  add: vec3<f32>,   // 그 사이 안개·공기가 더하는 빛
}

// 눈에서 p까지의 안개와 공기 원근. fog.wgsl의 닫힌 식과 같다 (볼륨 안개의 덩어리와 빛줄기는 뺀다. 공기 빛은 하늘 환경 그림에서 읽는다)
fn fog_part(p: vec3<f32>) -> FogPart {
  var f = FogPart(vec3<f32>(1.0), vec3<f32>(0.0));
  let dist = length(p);
  let d = p / max(dist, 1e-4);
  let air = exp(-frame.fog_aerial.rgb * dist);
  f.keep = air;
  f.add = env_radiance(normalize(vec3<f32>(d.x, max(d.y, 0.0) + 1e-3, d.z)), 0.0) * u.sun_color.w * (vec3<f32>(1.0) - air);
  if (frame.fog_albedo.w > 0.5) {
    let H = max(frame.fog_dens.w, 0.1);
    let k = d.y * dist / H;
    var run = dist;
    if (abs(k) > 1e-3) { run = H * (1.0 - exp(min(-k, 40.0))) / d.y; }
    let tau = frame.fog_dens.x * max(0.0, dist - frame.fog_ambient.w) + frame.fog_dens.y * exp(min(-frame.fog_dens.z / H, 20.0)) * run;
    let amount = min(1.0 - exp(-max(tau, 0.0)), frame.fog_sun.w);
    let g = frame.fog_aerial.w;
    let q = 1.0 + g * g - 2.0 * g * dot(d, normalize(u.sun_dir.xyz));
    let light = frame.fog_albedo.rgb * (frame.fog_sun.rgb * (1.0 - g * g) / (4.0 * PI * q * sqrt(q)) + frame.fog_ambient.rgb);
    f.keep = f.keep * (1.0 - amount);
    f.add = f.add * (1.0 - amount) + light * amount;
  }
  return f;
}

fn blend_bits() -> u32 { return u32(u.uv.w + 0.5); }

// 물에 걸친 것은 수면 아래(물보다 먼저)와 위(물 다음)로 나눠 두 번 그린다
fn blend_cut(p: vec3<f32>) -> bool {
  let bits = blend_bits();
  return ((bits & 2u) != 0u && p.y < u.maps.w) || ((bits & 4u) != 0u && p.y >= u.maps.w);
}

fn blend_over(in: VsOut, c: vec4<f32>, a: f32) -> vec4<f32> {
  if ((blend_bits() & 1u) == 0u) { return vec4<f32>(c.rgb, a); }
  let f = fog_part(in.rel);
  return vec4<f32>(c.rgb * f.keep + f.add, a);
}

@fragment
fn fs_blend(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  rt_ready = rt_touch();
  blend_lit = true;
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  let a = select(1.0, base_tex.a, u.maps.x > 0.5) * clamp(u.params.z, 0.0, 1.0);
  if (a < 0.004 || blend_cut(in.rel) || clipped(in.rel)) { discard; }
  let c = shade(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  return blend_over(in, c, a);
}

// ── 유리. 얇고 매끈한 유리는 두 번 그린다: fs_tint가 뒤 그림에 유리 색을 곱하고(Multiply), fs_glass가 반사를 더한다(Add).
// 속이 찬 유리와 뿌연 유리는 fs_refract가 뒤 그림 복사본을 꺾거나 흐려 읽어 통째로 덮는다. params.z 투과, params.w 두께(m, 0 얇음) ──
@group(0) @binding(17) var aux_map: texture_2d<f32>;  // fs_refract: 유리 뒤 장면 (알파 = 거리), 나머지: 거칠기·AO·금속도 그림

struct Glass {
  keep: vec3<f32>,  // 뒤 빛이 지나오는 몫 (색 포함)
  tint: vec3<f32>,
}

fn glass_of(in: VsOut, base_tex: vec4<f32>, thin: bool) -> Glass {
  let tex = select(vec3<f32>(1.0), srgb_to_linear(base_tex.rgb), u.maps.x > 0.5);
  let nov = abs(dot(normalize(in.normal), normalize(in.rel)));
  let f0 = 0.16 * u.material.z * u.material.z;
  let f = f0 + (1.0 - f0) * pow(1.0 - nov, 5.0);
  var g: Glass;
  g.tint = in.color * tex;
  g.keep = g.tint * (clamp(u.params.z, 0.0, 1.0) * (1.0 - select(f, 2.0 * f / (1.0 + f), thin)));
  return g;
}

@fragment
fn fs_tint(in: VsOut) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  if (clipped(in.rel)) { discard; }
  return vec4<f32>(glass_of(in, base_tex, true).keep, 1.0);
}

@fragment
fn fs_glass(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  glass_pass = clamp(u.params.z, 0.0, 1.0);
  let c = shade(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  if (clipped(in.rel)) { discard; }
  return glass_over(in, c, base_tex);
}

fn decal_over(c: vec4<f32>, base_tex: vec4<f32>) -> vec4<f32> {
  return vec4<f32>(c.rgb, select(1.0, base_tex.a, u.maps.x > 0.5) * clamp(u.params.z, 0.0, 1.0));
}

fn glass_over(in: VsOut, c: vec4<f32>, base_tex: vec4<f32>) -> vec4<f32> {
  if (u32(u.params.x + 0.5) != 0u) {  // 빛 없이·선·법선 보기
    return vec4<f32>(c.rgb * (1.0 - glass_of(in, base_tex, true).keep), 0.0);
  }
  return vec4<f32>(glass_fog(in, c.rgb), 0.0);
}

// 안개 뒤에 그리는 유리: 겉면의 빛만 줄인다 (뒤 그림에는 안개가 이미 섞여 있다)
fn glass_fog(in: VsOut, c: vec3<f32>) -> vec3<f32> {
  if ((blend_bits() & 1u) == 0u) { return c; }
  return c * fog_part(in.rel).keep;
}

// 화면 자리의 뒤 장면 (밖이면 가장자리)
fn glass_load(uv: vec2<f32>) -> vec4<f32> {
  let size = vec2<f32>(textureDimensions(aux_map));
  return textureLoad(aux_map, vec2<i32>(clamp(floor(uv * size), vec2<f32>(0.0), size - 1.0)), 0);
}

// 카메라 상대 자리 → 화면 uv (z < 0이면 카메라 뒤)
fn glass_uv(p: vec3<f32>) -> vec3<f32> {
  let c = u.view_proj * vec4<f32>(p, 1.0);
  if (c.w <= 1e-4) { return vec3<f32>(0.0, 0.0, -1.0); }
  return vec3<f32>(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5, 1.0);
}

// uv 둘레를 px만큼 흐려 읽는다. 유리보다 앞에 있는 것은 뺀다
fn glass_blur(uv: vec2<f32>, px: f32, near: f32, frag: vec2<f32>, fallback: vec3<f32>) -> vec3<f32> {
  if (px < 0.75) {
    let s = glass_load(uv);
    return select(fallback, s.rgb, s.a >= near);
  }
  let size = vec2<f32>(textureDimensions(aux_map));
  let turn = 6.28318530718 * rt_noise(frag, frame.rt0.w + 5.0);
  var sum = vec3<f32>(0.0);
  var w = 0.0;
  for (var i = 0u; i < 16u; i = i + 1u) {
    let a = turn + 2.39996323 * f32(i);
    let q = vec2<f32>(cos(a), sin(a)) * (px * sqrt((f32(i) + 0.5) / 16.0));
    let s = glass_load(uv + q / size);
    if (s.a >= near) {
      sum += min(s.rgb, vec3<f32>(20.0));
      w += 1.0;
    }
  }
  if (w < 0.5) { return fallback; }
  return sum / w;
}

// 광선 버퍼가 찼는가. fs_refract가 맨 앞에서 세 버퍼를 한 번씩 읽는다. 이렇게 하지 않으면 CI의 소프트웨어 Vulkan(lavapipe, Mesa 25.2.8)이
// 유리공에서 죽는다: 저장 버퍼를 갈라진 흐름 안에서 처음 읽으면, 켜진 레인이 없을 때 널 디스크립터를 읽는 버그가 있다
// (Mesa 63b89856에서 고쳐졌다). 그래서 &&가 아니라 &로 묶어 셋을 늘 읽는다
var<private> rt_ready: bool = false;
fn rt_touch() -> bool {
  if (!RAYS) { return false; }
  return (bitcast<u32>(rt_top[0].x) != 0u) & (rt_nodes[0].x <= 1e30) & (rt_tris[0].x <= 1e30);
}

// fs_refract의 색. c는 겉면의 빛(shade), bend_n·bend_p는 화소 하나 사이에 법선과 자리가 바뀐 정도(겉면이 휜 만큼)
fn refract_color(in: VsOut, base_tex: vec4<f32>, c: vec4<f32>, bend_n: f32, bend_p: f32) -> vec4<f32> {
  let thick = u.params.w;
  let d = normalize(in.rel);
  let g = glass_of(in, base_tex, thick <= 0.0);
  if (u32(u.params.x + 0.5) != 0u) {
    return vec4<f32>(c.rgb * (1.0 - g.keep) + glass_load(in.position.xy / vec2<f32>(textureDimensions(aux_map))).rgb * g.keep, 1.0);
  }
  var n = shade_n;
  if (dot(n, d) > -0.02) { n = normalize(n - d * (dot(n, d) + 0.02)); }
  let dist = length(in.rel);
  let size = vec2<f32>(textureDimensions(aux_map));
  let rough = clamp(u.material.x, 0.0, 1.0);
  let env_k = u.sun_color.w * frame.sky.rgb;
  let here = in.position.xy / size;
  let straight = glass_load(here);
  var o = in.rel;
  var dir = d;
  var behind = vec3<f32>(0.0);
  var tint = vec3<f32>(1.0);
  if (thick > 0.0) {
    let k0 = 0.4 * u.material.z;  // 반사율 → 굴절률
    let ior = (1.0 + k0) / max(1.0 - k0, 0.05);
    let t = refract(d, n, 1.0 / ior);
    if (ray_bits() != 0u && rt_ready) {
      // 레이트레이싱: 유리 속을 진짜 광선으로 지나간다 (들어온 뒤 여섯 면까지). 닿은 곳이 화면에 있으면 화면 색을 쓴다
      let uu = vec2<f32>(rt_noise(in.position.xy, frame.rt0.w + 13.0), rt_noise(in.position.yx, frame.rt0.w + 19.0));
      dir = normalize(mix(t, rt_cosine(t, uu), rough * rough));
      o = in.rel - normalize(in.normal) * (0.0005 + 0.00005 * dist);
      var h: RtHit;
      var first = true;
      for (var i = 0u; i < 7u; i = i + 1u) {
        rt_see_glass = i < 6u;
        h = rt_trace(o, dir, 1e4, false);
        rt_see_glass = false;
        if (!h.hit) { break; }
        let q = o + dir * h.t;
        let off = 0.0005 + 0.00005 * length(q);
        if (h.glass <= 0.5) { break; }
        if (h.ior <= 0.0) {
          tint = tint * h.albedo;
          o = q - h.n * off;
          continue;
        }
        if (!h.front) {
          // 바닥에 딱 붙은 유리: 유리 면과 바닥 가운데 어느 쪽이 먼저 닿는지가 화소마다 갈린다. 뒤 장면이 바로 그 자리면 바닥 색을 쓴다
          let at = glass_uv(q);
          let s = glass_load(at.xy);
          let gap = abs(s.a - length(q)) * abs(dot(normalize(q), h.n));  // 면에 수직인 틈 (비스듬하면 화소 하나 사이 거리 차가 크다)
          if (at.z > 0.0 && all(at.xy > vec2<f32>(0.0)) && all(at.xy < vec2<f32>(1.0)) && gap < 0.004 + 0.003 * length(q)) {
            return vec4<f32>(c.rgb + s.rgb * tint * g.keep, 1.0);
          }
        }
        let b = refract(dir, h.n, select(h.ior, 1.0 / h.ior, h.front));
        if (dot(b, b) < 1e-6) {
          dir = reflect(dir, h.n);
          o = q + h.n * off;
          continue;
        }
        if (!h.front) {
          if (!first) { tint = tint * h.albedo; }  // 첫 덩어리의 색은 keep에 있다
          first = false;
        }
        dir = normalize(b);
        o = q - h.n * off;
      }
      let end = o + dir * select(3000.0, h.t, h.hit);
      let at = glass_uv(end);
      let s = glass_load(at.xy);
      let inside = at.z > 0.0 && all(at.xy > vec2<f32>(0.0)) && all(at.xy < vec2<f32>(1.0));
      let far = length(end);
      if (inside && ((h.hit && abs(s.a - far) < 0.03 * far + 0.05) || (!h.hit && s.a > 59000.0))) {
        behind = s.rgb;
      } else if (!h.hit) {
        behind = env_radiance(dir, 0.0) * env_k;
      } else {
        var hirr = max(sh_irradiance(h.n), vec3<f32>(0.0)) * env_k;
        let pg = probe_irradiance(end, h.n, true);
        if (pg.w > 0.5) { hirr = pg.rgb; }
        ls_normal = h.n;
        behind = rt_shade_hit(end, h, normalize(u.sun_dir.xyz), u.sun_color.rgb, hirr) + rt_emit_soft(h.emit) +
                 local_lights(end, h.n, -dir, dir, 1.0, 1.0, vec3<f32>(0.0), h.albedo * (1.0 - h.metal), vec3<f32>(0.0));
      }
      return vec4<f32>(c.rgb + behind * tint * g.keep, 1.0);
    }
    // 래스터: 나가는 면을 짐작한다. 겉면이 휜 만큼 구(두께 = 지름)로, 평평하면 나란한 판으로 본다
    let ball = clamp(bend_n / max(bend_p, 1e-6) * thick * 0.5, 0.0, 1.0);
    let ct = clamp(dot(t, -n), 0.05, 1.0);
    let q = in.rel + t * (thick * mix(1.0 / max(ct, 0.35), ct, ball));
    let out_n = normalize(mix(-n, normalize(q - (in.rel - n * thick * 0.5)), ball));
    let e = refract(t, -out_n, ior);
    o = q;
    dir = select(d, normalize(e), dot(e, e) > 1e-6);
  }
  // 꺾인 광선이 뒤 장면의 어디에 닿는지: 뒤 그림의 거리로 두 번 다가간다
  var uv = here;
  var s = straight;
  var ok = true;
  if (thick > 0.0) {
    for (var i = 0u; i < 2u; i = i + 1u) {
      let to = glass_uv(o + dir * clamp(s.a - length(o), 0.1, 2000.0));
      if (to.z < 0.0) { ok = false; break; }
      uv = to.xy;
      s = glass_load(uv);
      if (s.a < dist) {  // 유리 앞에 있는 물체다
        uv = here;
        s = straight;
        break;
      }
    }
  }
  let focal = length(vec3<f32>(u.view_proj[0].y, u.view_proj[1].y, u.view_proj[2].y)) * 0.5 * size.y;
  let px = min(0.6 * rough * rough * max(s.a - dist, thick) / max(s.a, 0.01) * focal, 0.08 * size.y);
  let sky = env_radiance(dir, rough) * env_k;
  behind = sky;
  if (ok) {
    let edge = smoothstep(vec2<f32>(0.0), vec2<f32>(0.04), min(uv, 1.0 - uv));
    behind = mix(sky, glass_blur(uv, px, dist, in.position.xy, straight.rgb), select(edge.x * edge.y, 1.0, thick <= 0.0));
  }
  return vec4<f32>(c.rgb + behind * g.keep, 1.0);
}

@fragment
fn fs_refract(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  rt_ready = rt_touch();
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let bend_n = length(dpdx(in.normal)) + length(dpdy(in.normal));
  let bend_p = length(dpdx(in.rel)) + length(dpdy(in.rel));
  glass_pass = clamp(u.params.z, 0.0, 1.0);
  let c = shade(in, front, base_surface(in, front, base_tex, nrm_tex, vec3<f32>(1.0), dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  // 닫힌 덩어리의 뒷면과 자르기 상자 밖은 버린다. 버릴 화소의 광선은 쏘지 않는다
  let gone = (u.params.w > 0.0 && dot(in.normal, in.rel) > 0.0) || clipped(in.rel);
  var out = vec4<f32>(0.0);
  if (!gone) { out = refract_color(in, base_tex, vec4<f32>(glass_fog(in, c.rgb), c.a), bend_n, bend_p); }
  if (gone) { discard; }
  return out;
}

// 눈 깊이가 있는 프레임에 fs_main·fs_decal·fs_blend·fs_glass·fs_refract 대신 쓴다 (snow_relief를 더한다)
@fragment
fn fs_snow(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  if (u.maps.w > 0.0 && u.maps.x > 0.5 && base_tex.a < u.maps.w) { discard; }
  let c = shade_snow(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  if (clipped(in.rel)) { discard; }
  return c;
}

@fragment
fn fs_decal_snow(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  let c = shade_snow(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  if (clipped(in.rel)) { discard; }
  return decal_over(c, base_tex);
}

@fragment
fn fs_blend_snow(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  rt_ready = rt_touch();
  blend_lit = true;
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  let a = select(1.0, base_tex.a, u.maps.x > 0.5) * clamp(u.params.z, 0.0, 1.0);
  if (a < 0.004 || blend_cut(in.rel) || clipped(in.rel)) { discard; }
  let c = shade_snow(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  return blend_over(in, c, a);
}

@fragment
fn fs_glass_snow(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let orm = textureSample(aux_map, lin, in.uv).rgb;
  glass_pass = clamp(u.params.z, 0.0, 1.0);
  let c = shade_snow(in, front, base_surface(in, front, base_tex, nrm_tex, orm, dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  if (clipped(in.rel)) { discard; }
  return glass_over(in, c, base_tex);
}

@fragment
fn fs_refract_snow(in: VsOut, @builtin(front_facing) front: bool) -> @location(0) vec4<f32> {
  rt_ready = rt_touch();
  let base_tex = textureSample(base_map, lin, in.uv);
  let nrm_tex = textureSample(normal_map, lin, in.uv);
  let bend_n = length(dpdx(in.normal)) + length(dpdy(in.normal));
  let bend_p = length(dpdx(in.rel)) + length(dpdy(in.rel));
  glass_pass = clamp(u.params.z, 0.0, 1.0);
  let c = shade_snow(in, front, base_surface(in, front, base_tex, nrm_tex, vec3<f32>(1.0), dpdx(in.rel), dpdy(in.rel), dpdx(in.uv), dpdy(in.uv)));
  let gone = (u.params.w > 0.0 && dot(in.normal, in.rel) > 0.0) || clipped(in.rel);
  var out = vec4<f32>(0.0);
  if (!gone) { out = refract_color(in, base_tex, vec4<f32>(glass_fog(in, c.rgb), c.a), bend_n, bend_p); }
  if (gone) { discard; }
  return out;
}

// 레이트레이싱 가림(AO)과 반사 (C6): 하늘 환경광 조도·주변 반사를 고친다. 켜지 않았으면 그대로.
struct RtAmbient {
  irr: vec3<f32>,
  spec: vec3<f32>,
}

fn rt_ambient(p: vec3<f32>, n: vec3<f32>, r: vec3<f32>, frag: vec2<f32>, roughness: f32, spec_k: vec3<f32>,
              irr_in: vec3<f32>, spec_in: vec3<f32>, l: vec3<f32>, sun: vec3<f32>, env_k: vec3<f32>) -> RtAmbient {
  var out: RtAmbient;
  out.irr = irr_in;
  out.spec = spec_in;
  let flags = ray_bits();
  let seed = frame.rt0.w;
  let o = p + n * rt_bias(p);
  // 픽셀 GI (C6b, 켬 비트 8): 화소마다 광선으로 구한 조도 (그림자 칸에 묶인 반 해상도 그림, a = 거리).
  // 3×3 이웃 가운데 이 조각의 평면 위에 있는 것만 섞는다 (이웃 화소의 시선 방향 × 거리로 점을 되살려 평면까지 거리를 본다).
  // 거리만 보면 먼 곳에서 벽 밑 땅이나 지붕의 밝은 조도가 그늘진 벽에 섞인다. 맞는 것이 없으면 프로브·하늘 조도를 쓴다.
  let ray = normalize(p);
  let ray_dx = dpdx(ray);
  let ray_dy = dpdy(ray);
  var gi_used = false;
  if ((flags & 8u) != 0u) {
    let dist = length(p);
    let size = vec2<i32>(textureDimensions(shadow_map));
    let scale = frame.rt1.w;
    let c = vec2<i32>(frag * scale);
    let tol = 0.02 + 3.0 * dist * max(length(ray_dx), length(ray_dy)) / max(scale, 0.1);
    var gsum = vec3<f32>(0.0);
    var gw = 0.0;
    for (var j = -1; j <= 1; j = j + 1) {
      for (var i = -1; i <= 1; i = i + 1) {
        let ip = clamp(c + vec2<i32>(i, j), vec2<i32>(0), size - 1);
        let g = textureLoad(shadow_map, ip, 0);
        let delta = (vec2<f32>(ip) + 0.5) / scale - frag;
        let q = normalize(ray + ray_dx * delta.x + ray_dy * delta.y) * g.w;
        let on_plane = abs(dot(q - p, n)) < tol;
        let w = select(0.0, 1.0 / (1.0 + dot(delta, delta) * scale * scale), g.w > 0.0 && on_plane);
        gsum += g.rgb * w;
        gw += w;
      }
    }
    if (gw > 0.0) {
      let e = gsum / gw;
      let lw = vec3<f32>(0.2126, 0.7152, 0.0722);
      // 주변 반사 가림: 열린 하늘 조도에 대한 비율을 가림으로 보고 Lagarde(Frostbite) 식으로 바꾼다.
      // 들어온 반사에는 프로브 가림이 이미 곱해져 있으므로 그것을 되돌린 뒤 곱한다
      let open_sky = max(dot(max(sh_irradiance(n), vec3<f32>(0.0)) * env_k, lw), 1e-4);
      let probe_occ = mix(1.0, clamp(dot(irr_in, lw) / open_sky, 0.0, 1.0), 0.8);
      let vis = clamp(dot(e, lw) / open_sky, 0.0, 1.0);
      let nov = clamp(dot(r, n), 0.0, 1.0);
      let so = clamp(pow(nov + vis, exp2(-16.0 * roughness - 1.0)) - 1.0 + vis, 0.0, 1.0);
      out.irr = e;
      out.spec = out.spec / max(probe_occ, 1e-3) * so;
      // 거친 면의 반사 잎은 넓어서 하늘보다 둘레(벽·땅)를 더 본다: 광선으로 구한 조도로 옮겨 간다
      out.spec = mix(out.spec, spec_k * e / 3.14159265359, smoothstep(0.3, 0.8, roughness));
      gi_used = true;
    }
  }
  // 반투명한 면은 픽셀 GI 그림에 없다 (그 뒤의 불투명한 면이 담겨 있다): 이 자리에서 광선으로 조도를 구한다
  if ((flags & 8u) != 0u && !gi_used && blend_lit) {
    let rays = clamp(u32(frame.rt1.y + 0.5), 1u, 4u);
    var e = vec3<f32>(0.0);
    for (var i = 0u; i < rays; i = i + 1u) {
      let uu = vec2<f32>(rt_noise(frag + vec2<f32>(3.0), seed + f32(i) * 2.9), rt_noise(frag.yx + vec2<f32>(23.0), seed + f32(i) * 1.3));
      e += rt_irradiance(p, n, l, sun, env_k, uu);
    }
    out.irr = e / f32(rays);
    let lw = vec3<f32>(0.2126, 0.7152, 0.0722);
    let open_sky = max(dot(max(sh_irradiance(n), vec3<f32>(0.0)) * env_k, lw), 1e-4);
    out.spec = out.spec * clamp(dot(out.irr, lw) / open_sky, 0.0, 1.0);
    gi_used = true;
  }
  if ((flags & 4u) != 0u && !gi_used) {  // 픽셀 GI가 있으면 가림 광선은 쏘지 않는다 (하늘 가림을 이미 담았다)
    let rays = clamp(u32(frame.rt1.y + 0.5), 1u, 16u);
    var open = 0.0;
    for (var i = 0u; i < rays; i = i + 1u) {
      let uu = vec2<f32>(rt_noise(frag, seed + f32(i) * 3.1), rt_noise(frag.yx + vec2<f32>(17.0), seed + f32(i) * 1.7));
      // 가까이 막힐수록 어둡게 (아무거나 닿기의 거리로 부드럽게: 반지름 끝에서 막힌 것은 거의 안 가린다)
      let ah = rt_trace(o, rt_cosine(n, uu), frame.rt1.x, true);
      open += select(1.0, smoothstep(0.0, 1.0, ah.t / frame.rt1.x), ah.hit);
    }
    let ao = open / f32(rays);
    out.irr = out.irr * ao;
    out.spec = out.spec * ao;
  }
  if ((flags & 2u) != 0u && roughness < frame.rt1.z) {
    var rd = r;
    if (roughness > 0.05) {
      let uu = vec2<f32>(rt_noise(frag + vec2<f32>(31.0), seed), rt_noise(frag.yx + vec2<f32>(5.0), seed + 2.3));
      let g = normalize(mix(r, rt_cosine(r, uu), roughness * roughness));
      rd = select(r, g, dot(g, n) > 0.0);
    }
    // 반사를 따라간다 (4R): 매끈한 금속(거울)에 닿으면 그 면에서 다시 비춰 이어 간다 (refl2.w번까지).
    // 닿을 때마다 그 면 색(반사율 × 거울 색)을 곱하니, 마주 본 거울 속 겹은 갈수록 어둡고 짙은 색이 된다
    let bounces = clamp(u32(frame.refl2.w + 0.5), 1u, 16u);
    var ro = o;
    var through = vec3<f32>(1.0);
    var acc = vec3<f32>(0.0);
    var got = false;
    var through_water = true;
    var mirrors = 0u;
    var panes = 0u;
    for (var b = 0u; b < 24u; b = b + 1u) {
      if (mirrors >= bounces) { break; }
      rt_see_water = through_water;
      rt_see_glass = panes < 6u;
      let h = rt_trace(ro, rd, frame.rt0.y, false);
      rt_see_water = false;
      rt_see_glass = false;
      if (!h.hit) {
        if (b > 0u) {  // 거울 속에서 하늘로 나갔다 (첫 광선이 못 닿으면 앞에서 구한 환경 반사를 그대로 둔다)
          acc += through * env_radiance(rd, 0.0) * env_k;
          got = true;
        }
        break;
      }
      let hp = ro + rd * h.t;
      if (h.water > 0.0) {
        if (!h.front) {  // 물속 면의 반사가 수면 밑에 닿았다: 그대로 지나간다
          through_water = false;
          ro = hp - h.n * rt_bias(hp);
          continue;
        }
        acc += through * rt_shade_water(hp, rd, h, l, sun, env_k);
        got = true;
        break;
      }
      if (h.glass > 0.5) {  // 반사 속 유리: 하늘을 조금 비추고 나머지는 지나간다 (속이 찬 유리는 꺾인다)
        panes = panes + 1u;
        got = true;
        let thin = h.ior <= 0.0;
        let f0 = select(pow((h.ior - 1.0) / (h.ior + 1.0), 2.0), 0.08, thin);
        let gf = f0 + (1.0 - f0) * pow(1.0 - clamp(dot(h.n, -rd), 0.0, 1.0), 5.0);
        let bent = refract(rd, h.n, select(h.ior, 1.0 / max(h.ior, 1.0), h.front));
        if (!thin && dot(bent, bent) < 1e-6) {  // 전반사
          rd = reflect(rd, h.n);
          ro = hp + h.n * 0.001;
          continue;
        }
        if (h.front || thin) {
          acc += through * gf * env_radiance(reflect(rd, h.n), h.rough) * env_k;
          through = through * (1.0 - gf);
        }
        if (thin || !h.front) { through = through * h.albedo; }
        if (!thin) { rd = normalize(bent); }
        ro = hp - h.n * 0.001;
        continue;
      }
      // 닿은 곳 조도: 프로브 볼륨 안이면 보이는 프로브만 (벽 너머 바깥 프로브의 빛이 새면 거울 속 벽이 하얘진다),
      // 볼륨 밖이면 하늘. 전구·면광은 화면의 직접광과 같은 식
      var hirr = max(sh_irradiance(h.n), vec3<f32>(0.0)) * env_k;
      let pg = probe_irradiance(hp, h.n, true);
      if (pg.w > 0.5) {
        hirr = pg.rgb;
      } else if (pg.w < 0.0) {
        let hu = vec2<f32>(rt_noise(frag + vec2<f32>(47.0), seed + f32(b)), rt_noise(frag.yx + vec2<f32>(13.0), seed + f32(b) + 4.1));
        hirr = rt_irradiance(hp, h.n, l, sun, env_k, hu);
      }
      ls_normal = h.n;
      acc += through * (rt_shade_hit(hp, h, l, sun, hirr) + select(rt_emit_soft(h.emit), h.emit, roughness < 0.15) +
                        local_lights(hp, h.n, -rd, rd, 1.0, 1.0, vec3<f32>(0.0), h.albedo * (1.0 - h.metal), vec3<f32>(0.0)));
      got = true;
      let hr = reflect(rd, h.n);
      if (h.metal < 0.5 || h.rough > 0.15 || mirrors + 1u >= bounces) {
        // 여기서 끝: 금속 면은 환경을 비춘 것으로 마무리한다 (마지막 겹도 까맣지 않게)
        acc += through * h.albedo * h.metal * env_radiance(hr, h.rough) * env_k;
        break;
      }
      through = through * h.albedo;
      mirrors = mirrors + 1u;
      rd = hr;
      ro = hp + h.n * rt_bias(hp);
    }
    if (got) {
      let w = 1.0 - smoothstep(frame.rt1.z * 0.5, frame.rt1.z, roughness);
      out.spec = mix(out.spec, acc * spec_k, w);
    }
  }
  return out;
}

@group(0) @binding(16) var rt_atlas: texture_2d<f32>;  // 광선 그림 아틀라스 (raytrace.wgsl과 같은 칸)
// 닿은 곳의 바탕색 그림 알파 (광선 아틀라스)
fn rt_tile_alpha(tx: vec4<f32>, tile: u32, b: vec2<f32>) -> f32 {
  let w = vec3<f32>(1.0 - b.x - b.y, b.x, b.y);
  let uv = unpack2x16float(bitcast<u32>(tx.x)) * w.x + unpack2x16float(bitcast<u32>(tx.y)) * w.y +
           unpack2x16float(bitcast<u32>(tx.z)) * w.z;
  let cell = vec2<f32>(f32(tile % 32u), f32(tile / 32u));
  let at = (cell + (vec2<f32>(0.5) + fract(uv) * 63.0) / 64.0) / 32.0;
  return textureSampleLevel(rt_atlas, lin, at, 0.0).a;
}

// 오려 내기 재질(잎·풀): 삼각형 칸 말(4번째 vec4의 w) 위 8비트가 문턱(0 끔). 닿은 곳 아틀라스 알파가 문턱보다
// 작으면 광선이 지나간다 (래스터의 discard와 같은 모양으로 G-버퍼·GI·경로 추적이 잎 사이를 본다).
// 반투명 재질은 그 8비트가 불투명도다: 알파 × 불투명도만큼의 확률로 닿는다 (표본을 쌓으면 섞은 그림이 된다)
fn rt_alpha_ok(ti: u32, b: vec2<f32>) -> bool {
  let tx = rt_tris[ti * 4u + 3u];
  let word = bitcast<u32>(tx.w);
  if ((word & RT_WATER_BIT) != 0u) { return rt_see_water; }
  if ((word & RT_GLASS_BIT) != 0u && !rt_see_glass) {
    if (rt_tinting) {
      let m = unpack4x8unorm(bitcast<u32>(rt_tris[ti * 4u + 1u].w));
      let c = unpack4x8unorm(bitcast<u32>(rt_tris[ti * 4u].w)).rgb * m.z;
      rt_tint = rt_tint * select(sqrt(c), c, m.w <= 0.0);  // 속이 찬 유리는 들어갈 때와 나올 때 반씩
    }
    return false;
  }
  let cut = (word >> 16u) & 0xffu;
  let tile = word & 0xffffu;
  let blend = (word & RT_BLEND_BIT) != 0u;
  var a = 1.0;
  if (tile == 0xffffu) {
    if (!blend) { return true; }
  } else {
    if (cut == 0u && !blend) { return true; }
    a = rt_tile_alpha(tx, tile, b);
  }
  if (!blend) { return a >= f32(cut) / 255.0; }
  a = a * f32(cut) / 255.0;
  if (rt_tinting && a < 0.99) {  // 그림자 광선: 덮지 않은 몫만 남기고 지나간다
    rt_tint = rt_tint * (1.0 - a);
    return false;
  }
  if (rt_blend != 0u) { return a > select(0.5, 0.99, rt_blend == 1u); }
  return rt_dither(ti, b) < a;
}

// ── rt begin: 레이트레이싱 (C6). pbr.wgsl·material.wgsl·raytrace.wgsl에 똑같이 들어 있다 (시험이 같은지 본다) ──
// engine/include/prism/gfx/raytrace.hpp의 GPU 배치(두 층 BVH)를 읽어 광선을 소프트웨어로 추적한다.
// 하드웨어 광선 추적 확장 없이 Vulkan(MoltenVK 포함)과 WebGPU에서 똑같이 돈다. 위치는 모두 카메라 상대.
// 광선 질의(VK_KHR_ray_query)를 받는 장치에서는 같은 원문에서 만든 하드웨어 판이 rt_trace의 순회만 대신한다.
@group(0) @binding(9) var<storage, read> rt_nodes: array<vec4<f32>>;
@group(0) @binding(10) var<storage, read> rt_tris: array<vec4<f32>>;
@group(0) @binding(11) var<storage, read> rt_top: array<vec4<f32>>;

// 물 면을 볼지: 보통 광선(그림자·가림·GI)은 물을 지나가고, 반사와 경로 추적 광선만 켜고 쏜다 (rt_alpha_ok가 본다)
var<private> rt_see_water: bool = false;
const RT_WATER_BIT: u32 = 0x1000000u;
// 유리도 보통 광선은 지나간다 (창 안으로 해와 하늘빛이 든다). 경로 추적의 보는 광선만 켜고 쏜다
var<private> rt_see_glass: bool = false;
const RT_GLASS_BIT: u32 = 0x2000000u;
// 반투명 재질(섞기)을 광선이 어떻게 보나: 0 덮는 몫만큼의 확률로 닿음, 1 다 덮은 곳만 닿음 (픽셀 GI), 2 반 넘게 덮은 곳만 닿음 (거르기 길잡이)
var<private> rt_blend: u32 = 0u;
const RT_BLEND_BIT: u32 = 0x4000000u;
// 색유리: 그림자 광선이 지나온 유리의 색을 곱해 모은다 (rt_visible만 켠다, rt_alpha_ok가 곱한다)
var<private> rt_tinting: bool = false;
var<private> rt_tint: vec3<f32> = vec3<f32>(1.0);

struct RtHit {
  hit: bool,
  t: f32,
  n: vec3<f32>,       // 월드 법선 (광선 쪽으로 뒤집음)
  albedo: vec3<f32>,  // 선형 바탕색 (그림이 있으면 그 칸 평균을 곱한 값)
  rough: f32,
  metal: f32,
  uv: vec2<f32>,      // 닿은 곳의 그림 좌표 (재질 되풀이 곱함)
  tile: u32,          // 광선 그림 아틀라스 칸 (0xffff 없음)
  orm: u32,           // 거칠기·금속도 그림의 아틀라스 칸 + 1 (0 없음). rough·metal은 그 칸 평균을 곱한 값
  water: f32,         // 물 면이면 보이는 깊이(m), 아니면 0. albedo는 깊은 물 색
  slope: f32,         // 물 면: 물결 기울기 (0..1)
  front: bool,        // 앞면(물은 위쪽)에 닿았다
  emit: vec3<f32>,    // 스스로 내는 빛 (선형, 물 면은 0)
  glass: f32,         // 유리가 빛을 보내는 몫 (0 불투명)
  ior: f32,           // 유리 굴절률 (0이면 얇은 판)
}

fn rt_inv(d: vec3<f32>) -> vec3<f32> {
  let tiny = select(vec3<f32>(1e-20), vec3<f32>(-1e-20), d < vec3<f32>(0.0));
  return 1.0 / select(d, tiny, abs(d) < vec3<f32>(1e-20));
}

// 상자에 들어가는 t (닿지 않거나 tmax 밖이면 1e30)
fn rt_box(lo: vec4<f32>, hi: vec4<f32>, o: vec3<f32>, inv: vec3<f32>, tmax: f32) -> f32 {
  let a = (lo.xyz - o) * inv;
  let b = (hi.xyz - o) * inv;
  let mn = min(a, b);
  let mx = max(a, b);
  let t0 = max(max(max(mn.x, mn.y), mn.z), 0.0);
  let t1 = min(min(min(mx.x, mx.y), mx.z), tmax);
  return select(1e30, t0, t0 <= t1);
}

// 반투명 면에 닿을지 정하는 0..1 난수: 광선이 닿은 자리와 프레임마다 다르다 (씨앗을 넘겨받지 않아도 된다)
fn rt_dither(ti: u32, b: vec2<f32>) -> f32 {
  var h = (bitcast<u32>(b.x) * 747796405u) ^ (bitcast<u32>(b.y) * 2891336453u) ^ (ti * 277803737u + u32(frame.rt0.w) * 26699u);
  h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
  return f32(((h >> 22u) ^ h) >> 8u) / 16777216.0;
}

// 가장 가까운 닿음 (any면 아무거나 하나 닿으면 바로 멈춘다: 그림자·가림)
fn rt_trace(o: vec3<f32>, d: vec3<f32>, tmax: f32, any_hit: bool) -> RtHit {
  var h: RtHit;
  h.hit = false;
  h.t = tmax;
  h.n = vec3<f32>(0.0, 1.0, 0.0);
  h.albedo = vec3<f32>(0.0);
  h.rough = 1.0;
  h.metal = 0.0;
  h.uv = vec2<f32>(0.0);
  h.tile = 0xffffu;
  h.orm = 0u;
  h.water = 0.0;
  h.slope = 0.0;
  h.front = true;
  h.emit = vec3<f32>(0.0);
  h.glass = 0.0;
  h.ior = 0.0;
  let head = rt_top[0];
  let tlas = bitcast<u32>(head.x);
  if (tlas == 0u) { return h; }
  let ibase = bitcast<u32>(head.z);
  var best_tri = 0u;
  var best_inst = 0u;
  var best_b = vec2<f32>(0.0);
  // ── rt sw begin (하드웨어 광선 질의 판은 여기부터 rt sw end까지를 rt_query.inc.wgsl로 바꾼다)
  let inv = rt_inv(d);
  var st: array<u32, 24>;
  var sp = 1u;
  st[0] = 0u;
  var steps = 0u;
  loop {
    if (sp == 0u || steps > 20000u) { break; }
    steps = steps + 1u;
    sp = sp - 1u;
    let ni = st[sp];
    let lo = rt_top[1u + ni * 2u];
    let hi = rt_top[2u + ni * 2u];
    if (rt_box(lo, hi, o, inv, h.t) >= h.t) { continue; }
    let a = bitcast<u32>(lo.w);
    let cnt = bitcast<u32>(hi.w);
    if (cnt == 0u) {
      // 가까운 아이부터: 먼저 닿은 거리가 먼 상자를 통째로 거른다
      let t0 = rt_box(rt_top[1u + a * 2u], rt_top[2u + a * 2u], o, inv, h.t);
      let t1 = rt_box(rt_top[3u + a * 2u], rt_top[4u + a * 2u], o, inv, h.t);
      let near = select(a, a + 1u, t1 < t0);
      if (max(t0, t1) < h.t && sp < 24u) {
        st[sp] = a + a + 1u - near;
        sp = sp + 1u;
      }
      if (min(t0, t1) < h.t && sp < 24u) {
        st[sp] = near;
        sp = sp + 1u;
      }
      continue;
    }
    for (var k = a; k < a + cnt; k = k + 1u) {
      let ib = ibase + k * 4u;
      let r0 = rt_top[ib];
      let r1 = rt_top[ib + 1u];
      let r2 = rt_top[ib + 2u];
      let lo3 = vec3<f32>(dot(r0.xyz, o) + r0.w, dot(r1.xyz, o) + r1.w, dot(r2.xyz, o) + r2.w);
      let ld = vec3<f32>(dot(r0.xyz, d), dot(r1.xyz, d), dot(r2.xyz, d));
      let linv = rt_inv(ld);
      var bs: array<u32, 40>;
      var bp = 1u;
      bs[0] = bitcast<u32>(rt_top[ib + 3u].x);
      loop {
        if (bp == 0u || steps > 20000u) { break; }
        steps = steps + 1u;
        bp = bp - 1u;
        let bi = bs[bp];
        let bl = rt_nodes[bi * 2u];
        let bh = rt_nodes[bi * 2u + 1u];
        if (rt_box(bl, bh, lo3, linv, h.t) >= h.t) { continue; }
        let ba = bitcast<u32>(bl.w);
        let bc = bitcast<u32>(bh.w);
        if (bc == 0u) {
          let t0 = rt_box(rt_nodes[ba * 2u], rt_nodes[ba * 2u + 1u], lo3, linv, h.t);
          let t1 = rt_box(rt_nodes[ba * 2u + 2u], rt_nodes[ba * 2u + 3u], lo3, linv, h.t);
          let near = select(ba, ba + 1u, t1 < t0);
          if (max(t0, t1) < h.t && bp < 40u) {
            bs[bp] = ba + ba + 1u - near;
            bp = bp + 1u;
          }
          if (min(t0, t1) < h.t && bp < 40u) {
            bs[bp] = near;
            bp = bp + 1u;
          }
          continue;
        }
        for (var ti = ba; ti < ba + bc; ti = ti + 1u) {
          let v0 = rt_tris[ti * 4u];
          let e1 = rt_tris[ti * 4u + 1u].xyz;
          let e2 = rt_tris[ti * 4u + 2u].xyz;
          // Möller–Trumbore (양면)
          let p = cross(ld, e2);
          let det = dot(e1, p);
          if (abs(det) < 1e-12) { continue; }
          let id = 1.0 / det;
          let s = lo3 - v0.xyz;
          let bu = dot(s, p) * id;
          if (bu < 0.0 || bu > 1.0) { continue; }
          let q = cross(s, e1);
          let bv = dot(ld, q) * id;
          if (bv < 0.0 || bu + bv > 1.0) { continue; }
          let t = dot(e2, q) * id;
          if (t > 0.0 && t < h.t && rt_alpha_ok(ti, vec2<f32>(bu, bv))) {
            h.t = t;
            h.hit = true;
            best_tri = ti;
            best_inst = ib;
            best_b = vec2<f32>(bu, bv);
            if (any_hit) { return h; }
          }
        }
      }
    }
  }
  // ── rt sw end
  if (h.hit) {
    let v0 = rt_tris[best_tri * 4u];
    let e1 = rt_tris[best_tri * 4u + 1u];
    let e2 = rt_tris[best_tri * 4u + 2u];
    let tx = rt_tris[best_tri * 4u + 3u];
    let no = cross(e1.xyz, e2.xyz);
    let r0 = rt_top[best_inst].xyz;
    let r1 = rt_top[best_inst + 1u].xyz;
    let r2 = rt_top[best_inst + 2u].xyz;
    var n = normalize(r0 * no.x + r1 * no.y + r2 * no.z);
    h.front = dot(n, d) <= 0.0;
    if (!h.front) { n = -n; }
    h.n = n;
    h.albedo = unpack4x8unorm(bitcast<u32>(v0.w)).rgb;
    let m = unpack4x8unorm(bitcast<u32>(e1.w));
    h.metal = m.x;
    h.rough = m.y;
    h.tile = bitcast<u32>(tx.w) & 0xffffu;
    if ((bitcast<u32>(tx.w) & RT_WATER_BIT) != 0u) {
      h.water = e2.w;
      h.slope = m.z;
    } else {
      let em = bitcast<u32>(e2.w);  // 8비트 셋 + 함께 쓰는 지수 (gfx::rt_pack_emission)
      if (em != 0u) { h.emit = vec3<f32>(vec3<u32>(em, em >> 8u, em >> 16u) & vec3<u32>(255u)) / 255.0 * exp2(f32(em >> 24u) - 64.0); }
      if ((bitcast<u32>(tx.w) & RT_GLASS_BIT) != 0u) {
        h.glass = m.z;
        h.ior = select(0.0, 1.0 + (m.w * 255.0 - 1.0) / 254.0 * 1.5, m.w > 0.0);
      } else {
        h.orm = bitcast<u32>(e1.w) >> 16u;
      }
    }
    if (h.tile != 0xffffu || h.orm != 0u) {
      let w = vec3<f32>(1.0 - best_b.x - best_b.y, best_b.x, best_b.y);
      h.uv = unpack2x16float(bitcast<u32>(tx.x)) * w.x + unpack2x16float(bitcast<u32>(tx.y)) * w.y +
             unpack2x16float(bitcast<u32>(tx.z)) * w.z;
    }
  }
  return h;
}

// 화소·프레임마다 다른 0..1 잡음 (interleaved gradient noise)
fn rt_noise(p: vec2<f32>, k: f32) -> f32 {
  let q = p + vec2<f32>(5.588238, 5.588238) * k;
  return fract(52.9829189 * fract(dot(q, vec2<f32>(0.06711056, 0.00583715))));
}

// n 둘레 틀
fn rt_basis(n: vec3<f32>) -> mat3x3<f32> {
  let up = select(vec3<f32>(0.0, 1.0, 0.0), vec3<f32>(1.0, 0.0, 0.0), abs(n.y) > 0.9);
  let t = normalize(cross(up, n));
  let b = cross(n, t);
  return mat3x3<f32>(t, b, n);
}

// 코사인 가중 반구 방향 (u: 0..1 두 개)
fn rt_cosine(n: vec3<f32>, u: vec2<f32>) -> vec3<f32> {
  let r = sqrt(u.x);
  let phi = 6.28318530718 * u.y;
  return normalize(rt_basis(n) * vec3<f32>(r * cos(phi), r * sin(phi), sqrt(max(1.0 - u.x, 0.0))));
}

// 표면에서 광선을 쏠 때 밀어 내는 거리 (멀수록 float 정밀도가 떨어져 더 민다)
fn rt_bias(p: vec3<f32>) -> f32 {
  return 0.02 + 0.0005 * length(p);
}

// o에서 d 쪽 far까지 빛이 지나오는 몫: 막히면 0, 유리만 있으면 그 색
fn rt_visible(o: vec3<f32>, d: vec3<f32>, far: f32) -> vec3<f32> {
  rt_tint = vec3<f32>(1.0);
  rt_tinting = true;
  let hit = rt_trace(o, d, far, true).hit;
  rt_tinting = false;
  return select(rt_tint, vec3<f32>(0.0), hit);
}

// 해 쪽이 열려 있으면 1 (cone > 0이면 해 원반 안에서 흔든다: 부드러운 그림자, TAA가 섞는다)
fn rt_sun_visible(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>, cone: f32, u: vec2<f32>) -> vec3<f32> {
  var dir = l;
  if (cone > 0.0) {
    let r = tan(cone) * sqrt(u.x);
    let phi = 6.28318530718 * u.y;
    let bt = rt_basis(l);
    dir = normalize(l + bt[0] * (r * cos(phi)) + bt[1] * (r * sin(phi)));
  }
  let o = p + n * rt_bias(p);
  return rt_visible(o, dir, 1e6);
}

// 그 자리에 닿는 해빛 비율: 그림자 광선 × 구름 그림자
fn rt_sun_light(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>, half_angle: f32, u: vec2<f32>) -> vec3<f32> {
  return rt_sun_visible(p, n, l, half_angle, u) * cloud_sun(p);
}

// 광선이 닿은 곳의 빛 (해 + 하늘 환경광, 디퓨즈만). irr는 그 자리 조도(프로브나 하늘 SH, 세기 곱함)
fn rt_shade_hit(p: vec3<f32>, h: RtHit, l: vec3<f32>, sun: vec3<f32>, irr: vec3<f32>) -> vec3<f32> {
  var direct = vec3<f32>(0.0);
  let nl = dot(h.n, l);
  if (nl > 0.0) {
    direct = sun * nl * rt_sun_light(p, h.n, l, 0.0, vec2<f32>(0.0));
  }
  let diffuse = h.albedo * (1.0 - h.metal);
  return diffuse / 3.14159265359 * (direct + irr);
}

// 흩어진 광선이 닿은 곳의 센 빛을 묶는다: 전구 알처럼 작고 센 면(그런 빛은 광원 노드가 맡는다)과
// 광원에 바싹 붙은 면은 드물게 맞아 흰 점과 얼룩으로 튄다
fn rt_emit_soft(e: vec3<f32>) -> vec3<f32> {
  return e * min(1.0, 2.0 / max(max(e.r, max(e.g, e.b)), 1e-4));
}

// 닿은 곳의 조도를 코사인 광선 하나로 (하늘이 보이면 하늘, 막히면 그 면의 빛): 프로브가 없는 실내가 하늘빛으로 밝아지지 않게
fn rt_irradiance(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>, sun: vec3<f32>, env_k: vec3<f32>, u: vec2<f32>) -> vec3<f32> {
  let o = p + n * rt_bias(p);
  let d = rt_cosine(n, u);
  let h = rt_trace(o, d, 1e4, false);
  if (!h.hit) { return env_radiance(d, 0.6) * env_k * 3.14159265359; }
  return (rt_shade_hit(o + d * h.t, h, l, sun, vec3<f32>(0.0)) + rt_emit_soft(h.emit)) * 3.14159265359;
}

// 물이 1 m에 빛을 줄이는 정도 (water.wgsl sigma_of와 같다)
fn rt_water_sigma(color: vec3<f32>, clarity: f32) -> vec3<f32> {
  let base = 3.0 / max(clarity, 0.2);
  let lum = dot(color, vec3<f32>(0.2126, 0.7152, 0.0722));
  return base * (vec3<f32>(1.25) - color) / max(1.25 - lum, 0.05);
}

// 물 안에서 흩어져 나오는 빛 (water.wgsl scatter_light와 같다, open은 닿는 해빛 비율)
fn rt_water_scatter(color: vec3<f32>, l: vec3<f32>, sun: vec3<f32>, sky: vec3<f32>, open: f32) -> vec3<f32> {
  return color * (sky + sun * max(l.y, 0.0) * 0.5 * open) / 3.14159265359;
}

// 반사 광선이 본 수면: 하늘 반사 + 물 밑(광선 하나 더) × 흡수 + 산란. env_k는 하늘 환경광 세기
fn rt_shade_water(p: vec3<f32>, d: vec3<f32>, h: RtHit, l: vec3<f32>, sun: vec3<f32>, env_k: vec3<f32>) -> vec3<f32> {
  rt_see_water = false;
  let sky = max(sh_irradiance(vec3<f32>(0.0, 1.0, 0.0)), vec3<f32>(0.0)) * env_k;
  var body = rt_water_scatter(h.albedo, l, sun, sky, rt_sun_light(p, h.n, l, 0.0, vec2<f32>(0.0)).y);
  let dd = refract(d, h.n, 1.0 / 1.33);
  let b = rt_trace(p - h.n * rt_bias(p), dd, h.water * 2.0, false);
  if (b.hit) {
    let tr = exp(-rt_water_sigma(h.albedo, h.water) * b.t);
    let q = p + dd * b.t;
    body = mix(body, rt_shade_hit(q, b, l, sun, max(sh_irradiance(b.n), vec3<f32>(0.0)) * env_k), tr);
  }
  let f = 0.02 + 0.98 * pow(1.0 - clamp(dot(h.n, -d), 0.0, 1.0), 5.0);
  return mix(body, env_radiance(reflect(d, h.n), 0.1) * env_k, f);
}
// ── rt end ──
