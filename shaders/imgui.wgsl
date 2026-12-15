// 에디터 UI(Dear ImGui) 그리기. 화면 좌표(픽셀, 왼쪽 위 원점)를 NDC로 옮기고 텍스처 × 정점색으로 칠한다.
// 입력: 정점 버퍼 slot 0 (stride 20, ImDrawVert): location 0 위치(vec2), 1 텍스처 좌표(vec2), 2 색(unorm8x4).
//       group(0) binding(0) 유니폼: scale·translate (NDC = 위치 * scale + translate).
//       group(0) binding(1) 텍스처(글꼴 아틀라스나 뷰포트 그림), binding(2) 샘플러.
// 출력: 곧은 알파 색. 파이프라인이 알파로 섞는다. 타깃은 RGBA8 unorm이라 색을 그대로 쓴다.

struct Uniforms {
  scale: vec2<f32>,
  translate: vec2<f32>,
}

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var tex: texture_2d<f32>;
@group(0) @binding(2) var samp: sampler;

struct VsIn {
  @location(0) position: vec2<f32>,
  @location(1) uv: vec2<f32>,
  @location(2) color: vec4<f32>,
}

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) uv: vec2<f32>,
  @location(1) color: vec4<f32>,
}

@vertex
fn vs_main(in: VsIn) -> VsOut {
  var out: VsOut;
  out.position = vec4<f32>(in.position * u.scale + u.translate, 0.0, 1.0);
  out.uv = in.uv;
  out.color = in.color;
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  return in.color * textureSample(tex, samp, in.uv);
}
