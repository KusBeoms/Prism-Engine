// 번개 줄기: 토막마다 카메라 쪽을 보는 네모 하나. 밝은 심과 옅은 빛무리를 장면에 더한다 (구름·안개 뒤, 후처리 앞).
// 입력: binding(0) 유니폼 Bolt (아래). 정점: location 0 토막 시작 a, 1 끝 b (번개 자리 기준 m),
//       2 (폭 쪽 -1..1, 길이 쪽 0..1, 굵기 배율, 밝기).
// 출력: location 0 더할 선형 HDR 색, 알파 0 (장면 알파 = 거리를 그대로 둔다). 깊이는 보기만 한다.

struct Bolt {
  view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기, TAA 흔들림 포함)
  origin: vec4<f32>,       // xyz 번개 자리(카메라 상대, m), w 거리 1 m에서 화소 하나의 폭(m)
  color: vec4<f32>,        // rgb 심의 휘도, w 안개 소광(1/m)
  size: vec4<f32>,         // x 심 반폭(m), y 심 반폭의 최소(화소), z 구름 밑 높이(m)
}

@group(0) @binding(0) var<uniform> u: Bolt;

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) across: f32,
  @location(1) light: f32,
}

const HALO: f32 = 4.0;  // 네모 반폭 = 심 반폭 × 이것

@vertex
fn vs_main(@location(0) a: vec3<f32>, @location(1) b: vec3<f32>, @location(2) shape: vec4<f32>) -> VsOut {
  var out: VsOut;
  let p = u.origin.xyz + mix(a, b, shape.y);
  let dist = max(length(p), 1.0);
  var side = cross(b - a, p);
  side = side / max(length(side), 1e-4);
  let half = max(u.size.x * shape.z, u.origin.w * dist * u.size.y * max(shape.z, 0.6)) * HALO;
  out.position = u.view_proj * vec4<f32>(p + side * shape.x * half, 1.0);
  out.across = shape.x * HALO;
  // 구름 밑에 닿는 곳은 구름 속으로 사라진다
  let h = mix(a.y, b.y, shape.y);
  out.light = shape.w * exp(-u.color.w * dist) * (1.0 - smoothstep(u.size.z * 0.92, u.size.z, h));
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let r = abs(in.across);
  let core = 1.0 - smoothstep(0.6, 1.2, r);
  let halo = max(1.0 - r / HALO, 0.0);
  return vec4<f32>(u.color.rgb * in.light * (core + 0.04 * halo * halo), 0.0);
}
