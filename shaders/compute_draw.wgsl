// 계산 셰이더 검사의 그리기 (C7 0단계): 계산 셰이더가 저장 버퍼에 적은 꼭짓점을 정점 셰이더가 읽어
// 간접 그리기로 삼각형 하나를 초록으로 칠한다.
// 입력: binding(0) 유니폼(쓰지 않음), binding(1)·(2) 텍스처·샘플러(쓰지 않음), binding(8) 프레임 유니폼(쓰지 않음),
//       binding(9) 꼭짓점 (vec4 셋). 출력: location 0 색.

@group(0) @binding(9) var<storage, read> corners: array<vec4<f32>>;

@vertex
fn vs_main(@builtin(vertex_index) index: u32) -> @builtin(position) vec4<f32> {
  return corners[index];
}

@fragment
fn fs_main() -> @location(0) vec4<f32> {
  return vec4<f32>(0.0, 1.0, 0.0, 1.0);
}
