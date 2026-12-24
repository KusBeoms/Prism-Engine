// 인스턴스 그리기 검사: 정점 버퍼(slot 0)의 모양 하나를 인스턴스 버퍼(slot 1)의 자리마다 그린다.
// 입력: location 0 모양의 점 (0..1), location 1 자리 (NDC x, y, 너비, 높이), location 2 색.
// 출력: location 0 색 (선형 RGB, 알파 1).

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) color: vec4<f32>,
}

@vertex
fn vs_main(@location(0) corner: vec2<f32>, @location(1) rect: vec4<f32>, @location(2) color: vec4<f32>) -> VsOut {
  var out: VsOut;
  out.position = vec4<f32>(rect.xy + corner * rect.zw, 0.0, 1.0);
  out.color = color;
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  return in.color;
}
