// 안개와 공기 원근 (C4a 219·218): HDR 장면(알파 = 눈에서 거리 m)을 읽어 안개를 섞은 새 HDR 그림을 낸다. 알파(거리)는 그대로 둔다.
//   공기 원근(물리 하늘일 때): 땅 가까운 공기의 소광 × 배율로 줄이고 그 방향 하늘빛(LUT × 해 조도)을 섞는다. 하늘 화소는 건너뛴다.
//   거리 안개: σd × max(0, 거리 - 시작)
//   높이 안개: 밀도 σh·exp(-(y - 기준)/H)를 시선을 따라 적분한 닫힌 식
//     τ = σh·exp(-(눈 y - 기준)/H)·H·(1 - exp(-dy·거리/H))/dy   (dy ≈ 0이면 σh·exp(..)·거리)
//   안개 빛 = 안개 색 × (해빛 × HG(g) + 하늘빛 평균). 가림 = min(1 - exp(-τ), 최대)
//   하늘 화소(거리 ≥ 59000)는 거리 a4.w(m)로 친다.
// 입력: binding(0) 유니폼(192바이트), binding(1) HDR 장면, binding(2) 쌍선형, binding(3) 하늘 보기 LUT.

struct Fog {
  inv_view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기)의 역
  rect: vec4<f32>,             // 그리는 자리(픽셀)
  sun_dir: vec4<f32>,          // xyz 해(달) 쪽, w HG g
  sun_color: vec4<f32>,        // rgb 해(달) 직사광, w 가장 짙은 가림
  ambient: vec4<f32>,          // rgb 하늘빛 평균 휘도, w 거리 안개 시작(m)
  albedo: vec4<f32>,           // rgb 안개 색, w 안개 켜짐(1)
  dens: vec4<f32>,             // x 거리 소광(1/m), y 높이 소광(1/m), z 눈 높이 - 기준 높이(m), w H(m)
  aerial: vec4<f32>,           // rgb 공기 소광 × 배율(1/m), w 켜짐(1)
  atmo_e: vec4<f32>,           // rgb 하늘 LUT에 곱할 해 조도, w 하늘 화소 거리(m)
}

@group(0) @binding(0) var<uniform> u: Fog;
@group(0) @binding(1) var scene: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var lut: texture_2d<f32>;

const PI: f32 = 3.14159265359;
const LUT_W: f32 = 64.0;
const LUT_H: f32 = 64.0;

struct VsOut {
  @builtin(position) position: vec4<f32>,
}

@vertex
fn vs_full(@builtin(vertex_index) i: u32) -> VsOut {
  var out: VsOut;
  let p = vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u));
  out.position = vec4<f32>(p * 2.0 - 1.0, 0.0, 1.0);
  return out;
}

fn view_dir(ndc: vec2<f32>) -> vec3<f32> {
  let a = u.inv_view_proj * vec4<f32>(ndc, 1.0, 1.0);
  let b = u.inv_view_proj * vec4<f32>(ndc, 1e-4, 1.0);
  return normalize(b.xyz / b.w - a.xyz / a.w);
}

// sky.wgsl의 lut_uv와 같다
fn lut_uv(d: vec3<f32>) -> vec2<f32> {
  let l = asin(clamp(d.y, -1.0, 1.0));
  let v = 0.5 + 0.5 * sign(l) * sqrt(abs(l) / (PI * 0.5));
  let a = length(d.xz);
  let sl = length(u.sun_dir.xz);
  var c = 1.0;
  if (a > 1e-5 && sl > 1e-5) { c = dot(d.xz, u.sun_dir.xz) / (a * sl); }
  let uu = acos(clamp(c, -1.0, 1.0)) / PI;
  return vec2<f32>((uu * (LUT_W - 1.0) + 0.5) / LUT_W, (v * (LUT_H - 1.0) + 0.5) / LUT_H);
}

fn hg(c: f32, g: f32) -> f32 {
  let k = 1.0 + g * g - 2.0 * g * c;
  return (1.0 - g * g) / (4.0 * PI * k * sqrt(k));
}

// 높이 안개 광학 깊이
fn height_tau(dy: f32, dist: f32) -> f32 {
  let H = max(u.dens.w, 0.1);
  let e0 = exp(min(-u.dens.z / H, 20.0));
  let k = dy * dist / H;
  var f = dist;
  if (abs(k) > 1e-3) { f = H * (1.0 - exp(min(-k, 40.0))) / dy; }
  return u.dens.y * e0 * f;
}

@fragment
fn fs_fog(in: VsOut) -> @location(0) vec4<f32> {
  let uv = (in.position.xy - u.rect.xy) / u.rect.zw;
  let src = textureSampleLevel(scene, lin, uv, 0.0);
  let d = view_dir(vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0));
  let sky = src.a >= 59000.0;
  var c = src.rgb;
  var dist = src.a;
  if (sky) { dist = u.atmo_e.w; }
  // 공기 원근 (하늘 화소는 이미 하늘빛이다)
  if (u.aerial.w > 0.5 && !sky) {
    let t = exp(-u.aerial.rgb * dist);
    let up = vec3<f32>(d.x, max(d.y, 0.0), d.z);
    let air = textureSampleLevel(lut, lin, lut_uv(up), 0.0).rgb * u.atmo_e.rgb;
    c = c * t + air * (1.0 - t);
  }
  if (u.albedo.w > 0.5) {
    let tau = u.dens.x * max(0.0, dist - u.ambient.w) + height_tau(d.y, dist);
    let amount = min(1.0 - exp(-max(tau, 0.0)), u.sun_color.w);
    let light = u.albedo.rgb * (u.sun_color.rgb * hg(dot(d, u.sun_dir.xyz), u.sun_dir.w) + u.ambient.rgb);
    c = mix(c, light, amount);
  }
  return vec4<f32>(c, src.a);
}
