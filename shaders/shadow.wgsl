// 해 그림자 지도 (C3a 183): 그림자를 드리우는 것의 깊이를 아틀라스(RGBA16F) 한 칸에 쓴다.
// 입력: 정점 버퍼 slot 0: location 0 위치만 (도시 stride 36, 노드 stride 44 — 파이프라인이 둘).
//       group(0) binding(0) 유니폼(동적 오프셋): clip = 단계 정사영 × 카메라 상대 모델 행렬.
// 깊이는 빛에 가까울수록 크다(reverse). 깊이 버퍼는 Greater로 가장 가까운 것만 남긴다.
// 출력: r + g/1024 = 깊이 (반정밀 한 칸은 10비트라 둘로 나눠 20비트쯤 지킨다). pbr.wgsl의 shadow_depth와 짝.

struct Uniforms {
  clip: mat4x4<f32>,
}

@group(0) @binding(0) var<uniform> u: Uniforms;

struct VsOut {
  @builtin(position) position: vec4<f32>,
}

@vertex
fn vs_main(@location(0) position: vec3<f32>) -> VsOut {
  var out: VsOut;
  out.position = u.clip * vec4<f32>(position, 1.0);
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let k = clamp(in.position.z, 0.0, 1.0) * 1024.0;
  let hi = floor(k);
  return vec4<f32>(hi / 1024.0, k - hi, 0.0, 1.0);
}
