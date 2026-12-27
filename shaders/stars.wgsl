// 별과 행성: 목록의 별마다 하늘에 붙은 작은 네모 하나를 그려 하늘에 더한다 (밤하늘 패스 안, 장면은 그 뒤에 덮는다).
// 입력: binding(0) 유니폼 Stars (아래). 정점: location 0 J2000 적도 방향(단위), 1 (모서리 번호 0..5, 등급, 색 지수 B−V.
//       색 지수에 10을 더한 것은 행성이라 반짝이지 않는다).
// 출력: location 0 더할 선형 HDR 색, 알파 0. 깊이 없음.

struct Stars {
  view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기, TAA 흔들림 포함)
  rot0: vec4<f32>,         // 적도 방향(J2000) → 월드 방향 (행 셋)
  rot1: vec4<f32>,
  rot2: vec4<f32>,
  look: vec4<f32>,         // x 밝기 배율, y 한계 등급, z 시각(초), w 화소 하나의 각(rad)
  moon: vec4<f32>,         // xyz 달 쪽, w 원반 반지름(rad): 뒤에 있는 별을 가린다
}

@group(0) @binding(0) var<uniform> u: Stars;

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) uv: vec2<f32>,      // 화소 단위
  @location(1) color: vec3<f32>,
}

// 색 지수 → 색: 푸른 흰색(−0.3) .. 흰색(0.3) .. 노랑(0.8) .. 주황(1.6)
fn star_color(bv: f32) -> vec3<f32> {
  let cool = mix(vec3<f32>(1.0, 0.96, 0.92), vec3<f32>(1.0, 0.66, 0.36), smoothstep(0.4, 1.7, bv));
  return mix(vec3<f32>(0.68, 0.8, 1.0), cool, smoothstep(-0.3, 0.45, bv));
}

@vertex
fn vs_main(@builtin(vertex_index) vi: u32, @location(0) dir: vec3<f32>, @location(1) star: vec3<f32>) -> VsOut {
  var out: VsOut;
  let d = vec3<f32>(dot(u.rot0.xyz, dir), dot(u.rot1.xyz, dir), dot(u.rot2.xyz, dir));
  let c = array<u32, 6>(0u, 1u, 2u, 2u, 1u, 3u)[u32(star.x + 0.5)];
  let corner = vec2<f32>(f32(c & 1u), f32(c >> 1u)) * 2.0 - 1.0;
  let mag = star.y;
  let planet = star.z > 5.0;
  let bv = select(star.z, star.z - 10.0, planet);
  // 밝은 별은 눈·렌즈에서 번져 조금 크게 보인다
  let size = 3.0 + clamp(1.5 - mag, 0.0, 6.0) * 0.5;
  let up = select(vec3<f32>(0.0, 1.0, 0.0), vec3<f32>(1.0, 0.0, 0.0), abs(d.y) > 0.99);
  let side = normalize(cross(d, up));
  let p = d + (side * corner.x + cross(side, d) * corner.y) * size * u.look.w;
  out.position = u.view_proj * vec4<f32>(p, 0.0);
  out.position.z = 0.0;
  out.uv = corner * size;
  // 지평선 가까이는 공기가 두꺼워 흐려지고 더 반짝인다
  let air = smoothstep(0.0, 0.25, d.y);
  let id = f32(vi / 6u);
  var twinkle = 1.0;
  if (!planet) {
    twinkle = 1.0 + (0.35 - 0.25 * air) * sin(u.look.z * (9.0 + 5.0 * fract(id * 0.618)) + id * 2.4);
  }
  let flux = pow(10.0, -0.4 * mag) * smoothstep(u.look.y, u.look.y - 0.6, mag);
  out.color = star_color(bv) * flux * twinkle * (0.25 + 0.75 * air) * smoothstep(-0.01, 0.03, d.y) * u.look.x;
  let behind = distance(d, u.moon.xyz) < u.moon.w;
  if (flux <= 0.0 || d.y < -0.01 || behind) { out.position = vec4<f32>(0.0, 0.0, -1.0, 1.0); }
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let r2 = dot(in.uv, in.uv);
  return vec4<f32>(in.color * (exp(-r2 * 0.8) + 0.004 * exp(-r2 * 0.12)), 0.0);
}
