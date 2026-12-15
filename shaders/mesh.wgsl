// 정점색 메시를 해 하나와 하늘·땅 반구 빛으로 칠한다. C1의 기본 셰이더(PBR은 C2).
// 입력: 정점 버퍼 slot 0 (stride 36): location 0 위치, 1 법선, 2 색(선형 RGB).
//       group(0) binding(0) 유니폼(동적 오프셋) Draw 하나에 블록 하나(176바이트).
// 출력: location 0 색(선형 RGB), 알파는 카메라까지 거리(m). HDR 타깃(RGBA16F)에서 TAA가 지난 프레임 자리를 되짚는다.
//       톤 매핑·감마는 후처리(post.wgsl)가 한다. classic 경로의 셰이더다(PBR은 pbr.wgsl).
// 좌표: model은 카메라 상대 행렬(카메라가 원점). view_proj는 reverse-Z 투영.

struct Uniforms {
  view_proj: mat4x4<f32>,
  model: mat4x4<f32>,
  sun_dir: vec4<f32>,   // xyz: 빛이 오는 쪽(정규화), w: 세기
  tint: vec4<f32>,      // rgb를 정점색에 곱한다, a: 하늘빛 세기
  params: vec4<f32>,    // x: 보기 방식(0 빛, 1 빛 없이, 2 선, 3 법선), y: 1이면 정점색 대신 tint만
}

@group(0) @binding(0) var<uniform> u: Uniforms;

struct VsIn {
  @builtin(vertex_index) index: u32,
  @location(0) position: vec3<f32>,
  @location(1) normal: vec3<f32>,
  @location(2) color: vec3<f32>,
}

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) normal: vec3<f32>,
  @location(1) color: vec3<f32>,
  @location(2) bary: vec3<f32>,  // 삼각형 안 자리(선 보기). 인덱스 없는 목록이라 정점 번호 % 3이 꼭짓점이다
  @location(3) rel: vec3<f32>,   // 카메라에서 본 자리(카메라 상대 월드)
}

@vertex
fn vs_main(in: VsIn) -> VsOut {
  var out: VsOut;
  let world = u.model * vec4<f32>(in.position, 1.0);
  out.position = u.view_proj * world;
  out.rel = world.xyz;
  // 균일하지 않은 크기 변환은 아직 쓰지 않으므로 model의 3x3으로 법선을 돌린다.
  out.normal = (u.model * vec4<f32>(in.normal, 0.0)).xyz;
  out.color = mix(in.color, vec3<f32>(1.0), u.params.y) * u.tint.rgb;
  let corner = in.index % 3u;
  out.bary = vec3<f32>(f32(corner == 0u), f32(corner == 1u), f32(corner == 2u));
  return out;
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let n = normalize(in.normal);
  let dist = length(in.rel);
  let mode = u32(u.params.x + 0.5);
  if (mode == 1u) {
    return vec4<f32>(in.color, dist);
  }
  if (mode == 3u) {
    return vec4<f32>(n * 0.5 + 0.5, dist);
  }
  if (mode == 2u) {
    // 화면에서 1.2픽셀 두께의 모서리 선. 면은 어둡게 둔다.
    let w = fwidth(in.bary) * 1.2;
    let edge = smoothstep(vec3<f32>(0.0), w, in.bary);
    let line = 1.0 - min(min(edge.x, edge.y), edge.z);
    return vec4<f32>(mix(in.color * 0.12, mix(in.color, vec3<f32>(1.0), 0.5), line), dist);
  }
  let sun = max(dot(n, u.sun_dir.xyz), 0.0) * u.sun_dir.w;
  // 반구 빛: 위를 보는 면은 하늘색, 아래를 보는 면은 땅색에 가깝다.
  let sky = mix(vec3<f32>(0.25, 0.22, 0.20), vec3<f32>(0.55, 0.65, 0.80), n.y * 0.5 + 0.5) * u.tint.a;
  return vec4<f32>(in.color * (sun + sky), dist);
}

// 데칼(204, 예전 경로): 그림 없이 색만, 알파는 불투명도(params.z). 섞기 Over라 대상의 거리 칸은 그대로 남는다.
@fragment
fn fs_decal(in: VsOut) -> @location(0) vec4<f32> {
  let n = normalize(in.normal);
  let sun = max(dot(n, u.sun_dir.xyz), 0.0) * u.sun_dir.w;
  let sky = mix(vec3<f32>(0.25, 0.22, 0.20), vec3<f32>(0.55, 0.65, 0.80), n.y * 0.5 + 0.5) * u.tint.a;
  let lit = select(in.color * (sun + sky), in.color, u32(u.params.x + 0.5) == 1u);
  return vec4<f32>(lit, clamp(u.params.z, 0.0, 1.0));
}
