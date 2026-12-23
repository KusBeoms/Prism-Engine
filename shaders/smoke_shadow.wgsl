// 연기 그림자: 해에서 본 연기 두께 지도. 구름 그림자 지도를 r에 옮기고, 연기 입자를 해 쪽으로 눌러 g·b에 더한다.
// 재질 셰이더의 cloud_sun이 한 텍스처에서 둘 다 읽는다 (r 구름, g 연기 광학 두께, b 두께 × 높이).
// 입력: binding(0) 유니폼 Smoke (아래), binding(1) 구름 그림자 지도, binding(2) 샘플러, binding(9) 입자 버퍼 (particles.wgsl과 같은 배치).
// 출력: location 0 더할 (구름 비율, 두께, 두께 × 높이, 0). 섞기 Add, 깊이 없음.
//   지도 자리 uv = (p.xz - k·p.y + off) / extent + 0.5  (p는 카메라 상대, k = 해 xz / 해 y, gfx/cloud_shadow.hpp와 같은 식)

struct Particle {
  p: vec4<f32>,  // xyz 닻 기준 자리, w 나이 (음수면 죽음)
  v: vec4<f32>,  // w 수명
  r: vec4<f32>,  // x 크기 들쭉
}

struct Smoke {
  anchor: vec4<f32>,  // xyz 닻 - 눈, w 크기 들쭉
  map: vec4<f32>,     // xy 해 xz / 해 y, z 1/지도 한 변, w 세기
  off: vec4<f32>,     // xy 지도 밀기 (m), z 구름 지도가 있음(1)
  look: vec4<f32>,    // x 처음 크기, y 끝 크기, z 처음 불투명도, w 끝 불투명도
}

@group(0) @binding(0) var<uniform> u: Smoke;
@group(0) @binding(1) var cloud_tex: texture_2d<f32>;
@group(0) @binding(2) var samp: sampler;
@group(0) @binding(9) var<storage, read> drawn: array<Particle>;

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) uv: vec2<f32>,
  @location(1) tau: vec2<f32>,  // x 가운데 두께, y 높이 (카메라 상대)
}

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> VsOut {
  var out: VsOut;
  let q = drawn[vi / 6u];
  let c = vi % 6u;
  var corner = vec2<f32>(-1.0, -1.0);
  if (c == 1u) { corner = vec2<f32>(1.0, -1.0); }
  if (c == 2u || c == 4u) { corner = vec2<f32>(1.0, 1.0); }
  if (c == 5u) { corner = vec2<f32>(-1.0, 1.0); }
  if (q.p.w < 0.0 || q.v.w <= 0.0) {
    out.position = vec4<f32>(0.0, 0.0, -1.0, 1.0);
    return out;
  }
  let t = clamp(q.p.w / q.v.w, 0.0, 1.0);
  let r = max(0.0, mix(u.look.x, u.look.y, t) * (1.0 + u.anchor.w * q.r.x)) * 0.5;
  let at = u.anchor.xyz + q.p.xyz;
  // 공을 해 쪽으로 눌러 바닥에 비추면 해 쪽으로 길쭉한 타원이다
  let kl = length(u.map.xy);
  let along = select(vec2<f32>(1.0, 0.0), u.map.xy / max(kl, 1e-6), kl > 1e-4);
  let side = vec2<f32>(-along.y, along.x);
  let m = at.xz - u.map.xy * at.y + u.off.xy + (along * corner.x * sqrt(1.0 + kl * kl) + side * corner.y) * r;
  let ndc = m * u.map.z * 2.0;
  out.position = vec4<f32>(ndc.x, -ndc.y, 0.0, 1.0);
  out.uv = corner;
  let a = clamp(mix(u.look.z, u.look.w, t), 0.0, 0.98);
  out.tau = vec2<f32>(-log(1.0 - a) * 0.6 * u.map.w, at.y);  // 앞으로 흩어지는 빛만큼 옅게
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  var a = clamp(1.0 - length(in.uv), 0.0, 1.0);
  a = a * a * (3.0 - 2.0 * a);
  let tau = in.tau.x * a;
  return vec4<f32>(0.0, tau, tau * in.tau.y, 0.0);
}

// 구름 지도를 그대로 옮긴다 (없으면 1)
@vertex
fn vs_base(@builtin(vertex_index) vi: u32) -> VsOut {
  var out: VsOut;
  let p = vec2<f32>(f32((vi << 1u) & 2u), f32(vi & 2u));
  out.position = vec4<f32>(p * 2.0 - 1.0, 0.0, 1.0);
  out.uv = vec2<f32>(p.x, 1.0 - p.y);
  return out;
}

@fragment
fn fs_base(in: VsOut) -> @location(0) vec4<f32> {
  let c = textureSampleLevel(cloud_tex, samp, in.uv, 0.0).r;
  return vec4<f32>(select(1.0, c, u.off.z > 0.5), 0.0, 0.0, 0.0);
}
