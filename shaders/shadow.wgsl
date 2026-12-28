// 그림자 지도 (C3a 183): 그림자를 드리우는 것의 깊이를 아틀라스(RGBA16F) 한 칸에 쓴다. 해 단계와 점·스포트·면광이 같이 쓴다.
// 입력: 정점 버퍼 slot 0: location 0 위치만 (도시 stride 36, 노드 stride 44 — 파이프라인이 둘).
//       group(0) binding(0) 유니폼(동적 오프셋): clip = 단계 정사영(또는 광원 면 원근) × 카메라 상대 모델 행렬.
//         params.x: 0이면 해(클립 깊이 그대로), 아니면 1/광원이 닿는 거리 (담는 깊이 = 1 - 면 축 거리 × params.x).
//         cutout: xy 그림 되풀이, z 알파 문턱. vs_cutout·fs_cutout(잎·철망)만 쓴다: location 1 UV, binding(1) 바탕색 그림, (2) 샘플러.
//           w 반투명 재질의 불투명도 (0이면 유리, fs_glass만 본다).
//         tint: rgb 유리 색 × 투과. fs_glass(색유리)만 쓴다: 정점은 vs_cutout, 불투명한 것을 다 그린 뒤 b·a 칸에만 쓴다.
// 깊이는 빛에 가까울수록 크다(reverse). 깊이 버퍼는 Greater로 가장 가까운 것만 남긴다.
// 출력: r + g/1024 = 깊이 (반정밀 한 칸은 10비트라 둘로 나눠 20비트쯤 지킨다). pbr.wgsl의 shadow_depth와 짝.
//       b = 그 자리에서 불투명한 것보다 빛에 가까운 유리의 깊이, a = 유리 색 (4·4·3비트 정수, 0 없음). pbr.wgsl의 shadow_tint와 짝.

struct Uniforms {
  clip: mat4x4<f32>,
  params: vec4<f32>,
  cutout: vec4<f32>,
  tint: vec4<f32>,
}

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var base_map: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) dist: f32,  // 클립 w: 원근이면 면 축 거리(m)
}

@vertex
fn vs_main(@location(0) position: vec3<f32>) -> VsOut {
  var out: VsOut;
  out.position = u.clip * vec4<f32>(position, 1.0);
  out.dist = out.position.w;
  return out;
}

// 자동 묶기의 인스턴스 (material.wgsl의 vs_instanced와 같은 배치)
@vertex
fn vs_instanced(@location(0) position: vec3<f32>, @location(5) r0: vec4<f32>, @location(6) r1: vec4<f32>,
                @location(7) r2: vec4<f32>) -> VsOut {
  var out: VsOut;
  let p = vec4<f32>(position, 1.0);
  out.position = u.clip * vec4<f32>(dot(r0, p), dot(r1, p), dot(r2, p), 1.0);
  out.dist = out.position.w;
  return out;
}

fn pack_depth(z: f32, dist: f32) -> vec4<f32> {
  let depth = select(z, 1.0 - dist * u.params.x, u.params.x > 0.0);
  let k = clamp(depth, 0.0, 1.0) * 1024.0;
  let hi = floor(k);
  return vec4<f32>(hi / 1024.0, k - hi, 0.0, 0.0);
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  return pack_depth(in.position.z, in.dist);
}

struct CutOut {
  @builtin(position) position: vec4<f32>,
  @location(0) dist: f32,
  @location(1) uv: vec2<f32>,
}

@vertex
fn vs_cutout(@location(0) position: vec3<f32>, @location(1) uv: vec2<f32>) -> CutOut {
  var out: CutOut;
  out.position = u.clip * vec4<f32>(position, 1.0);
  out.dist = out.position.w;
  out.uv = uv * u.cutout.xy;
  return out;
}

@fragment
fn fs_cutout(in: CutOut) -> @location(0) vec4<f32> {
  if (textureSample(base_map, lin, in.uv).a < u.cutout.z) { discard; }
  return pack_depth(in.position.z, in.dist);
}

@fragment
fn fs_glass(in: CutOut) -> @location(0) vec4<f32> {
  let t = textureSample(base_map, lin, in.uv);
  let c = t.rgb;
  let tex = select(pow((c + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4)), c / 12.92, c <= vec3<f32>(0.04045));
  // 반투명(섞기): 덮은 몫만큼 빛이 준다. 거의 안 덮은 곳은 뒤에 있는 것의 그림자를 덮어쓰지 않게 버린다
  let cover = u.cutout.w * t.a;
  if (u.cutout.w > 0.0 && cover < 0.02) { discard; }
  let pass_rgb = select(u.tint.rgb * tex, vec3<f32>(1.0 - cover), u.cutout.w > 0.0);
  let q = vec3<u32>(round(sqrt(clamp(pass_rgb, vec3<f32>(0.0), vec3<f32>(1.0))) * vec3<f32>(15.0, 15.0, 7.0)));
  let depth = select(in.position.z, 1.0 - in.dist * u.params.x, u.params.x > 0.0);
  return vec4<f32>(0.0, 0.0, clamp(depth, 0.0, 1.0), f32(max(q.x * 128u + q.y * 8u + q.z, 1u)));
}
