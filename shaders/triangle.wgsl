// 삼각형 하나: 정점 버퍼 없이 vertex_index로 꼭짓점과 색을 고른다.
// 입력: 없음 (draw 3). 출력: location 0 색 (선형 RGB, 알파 1).
// 위쪽 꼭짓점이 빨강, 왼쪽 아래가 초록, 오른쪽 아래가 파랑이다.
// 좌표는 WebGPU 규칙(y 위쪽)이고, 네이티브 SPIR-V는 빌드가 y를 뒤집어 같은 그림이 나온다.

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) color: vec3<f32>,
}

@vertex
fn vs_main(@builtin(vertex_index) index: u32) -> VsOut {
  var positions = array<vec2<f32>, 3>(
    vec2<f32>(0.0, 0.8),
    vec2<f32>(-0.8, -0.8),
    vec2<f32>(0.8, -0.8),
  );
  var colors = array<vec3<f32>, 3>(
    vec3<f32>(1.0, 0.0, 0.0),
    vec3<f32>(0.0, 1.0, 0.0),
    vec3<f32>(0.0, 0.0, 1.0),
  );
  var out: VsOut;
  out.position = vec4<f32>(positions[index], 0.0, 1.0);
  out.color = colors[index];
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  return vec4<f32>(in.color, 1.0);
}
