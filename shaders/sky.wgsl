// 하늘 배경: 환경광(IBL)을 구운 것과 같은 해석적 하늘(engine/src/gfx/sky.cpp의 sky_radiance)을 HDR 장면 타깃에 그린다.
// 그래서 반사에 비친 하늘과 보이는 하늘이 같다. 해 원반은 그리지 않는다(TS 하늘 돔과 같다. 직사광이 맡는다).
// 그리기: 정점 버퍼 없이 정점 3개(화면을 덮는 삼각형). 깊이를 쓰지 않는다. 장면 패스보다 먼저 그린다.
// 입력: group(0) binding(0) 유니폼(160바이트).
// 출력: location 0 선형 HDR 색, 알파는 거리(하늘은 60000 m: TAA가 방향으로 다룬다).

struct Sky {
  inv_view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기)의 역
  sun_dir: vec4<f32>,          // xyz 해 쪽, w 하늘 세기(환경광 세기와 같다)
  zenith: vec4<f32>,           // rgb, w 달무리 지수
  horizon: vec4<f32>,          // rgb, w 지평선 날카로움
  ground: vec4<f32>,           // rgb
  halo: vec4<f32>,             // rgb
  rect: vec4<f32>,             // 그리는 자리(픽셀): x, y, 너비, 높이
}

@group(0) @binding(0) var<uniform> s: Sky;

struct VsOut {
  @builtin(position) position: vec4<f32>,
}

@vertex
fn vs_main(@builtin(vertex_index) i: u32) -> VsOut {
  var out: VsOut;
  let p = vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u));
  out.position = vec4<f32>(p * 2.0 - 1.0, 0.0, 1.0);
  return out;
}

fn sky_radiance(d: vec3<f32>) -> vec3<f32> {
  let y = d.y;
  var c: vec3<f32>;
  if (y >= 0.0) {
    c = mix(s.horizon.rgb, s.zenith.rgb, pow(y, s.horizon.w));
  } else {
    c = mix(s.horizon.rgb, s.ground.rgb, min(1.0, pow(-y, 0.35) * 1.4));
  }
  let k = pow(max(0.0, dot(d, s.sun_dir.xyz)), s.zenith.w) * smoothstep(-0.1, 0.15, s.sun_dir.y) * select(0.25, 1.0, y >= 0.0);
  return c + s.halo.rgb * k;
}

// 화면 점(NDC)을 지나는 시선 방향. 가까운 점과 먼 점을 되돌려 뺀다(원근·직교 둘 다 맞다).
fn view_dir(ndc: vec2<f32>) -> vec3<f32> {
  let a = s.inv_view_proj * vec4<f32>(ndc, 1.0, 1.0);
  let b = s.inv_view_proj * vec4<f32>(ndc, 1e-4, 1.0);
  return normalize(b.xyz / b.w - a.xyz / a.w);
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let uv = (in.position.xy - s.rect.xy) / s.rect.zw;
  let d = view_dir(vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0));
  return vec4<f32>(sky_radiance(d) * s.sun_dir.w, 60000.0);
}
