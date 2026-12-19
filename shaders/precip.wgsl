// 비·진눈깨비·눈 (자연현상 5단계): 카메라 둘레 상자 안 빗줄기·눈송이를 네모로 그린다.
// 정점 버퍼 없이 정점 번호로 방울 번호(÷6)와 네모 모서리(%6)를 정한다. 방울은 월드에 머물고(눈 자리를 상자로 접어 빼고)
// 상자 안에서 되풀이되니, 카메라가 움직여도 비가 따라오지 않는다.
// 입력: binding(0) 유니폼 Precip (아래), 정점 번호 0 .. 방울 수 × 6.
// 출력: location 0 색(선형 HDR, 알파 = 덮는 정도). 섞기는 Over라 장면 알파(거리)는 그대로 남는다. 깊이는 보기만 한다.

struct Precip {
  view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기, TAA 흔들림 포함)
  box: vec4<f32>,          // xyz 상자 크기(m), w 방울 수
  eye: vec4<f32>,          // xyz 눈 자리를 상자 크기로 접은 값(m), w 시각(초)
  fall: vec4<f32>,         // xyz 떨어지는 속도(m/s, 바람 포함), w 빗줄기 길이(초: 속도 × 이것)
  look: vec4<f32>,         // x 폭(m), y 불투명도, z 종류(0 비 1 진눈깨비 2 눈), w 눈 흔들림(m)
  light: vec4<f32>,        // rgb 방울이 받는 빛 (하늘빛 + 해빛 + 번개), w 0
}

@group(0) @binding(0) var<uniform> u: Precip;

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) uv: vec2<f32>,     // x 폭 쪽 -1..1, y 길이 쪽 0(머리)..1(꼬리)
  @location(1) fade: f32,
}

fn hash11(n: u32) -> f32 {
  var x = n;
  x ^= x >> 16u;
  x *= 0x7feb352du;
  x ^= x >> 15u;
  x *= 0x846ca68bu;
  x ^= x >> 16u;
  return f32(x) / 4294967296.0;
}

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> VsOut {
  var out: VsOut;
  let i = vi / 6u;
  let corner = vi % 6u;
  let h0 = hash11(i * 4u + 1u);
  let h1 = hash11(i * 4u + 2u);
  let h2 = hash11(i * 4u + 3u);
  let h3 = hash11(i * 4u + 4u);
  let t = u.eye.w;
  let speed = 0.75 + 0.5 * h3;
  var world = vec3<f32>(h0, h1, h2) * u.box.xyz + u.fall.xyz * (t * speed);
  if (u.look.z > 1.5) {  // 눈송이는 흔들리며 떨어진다
    world += vec3<f32>(sin(t * 1.3 + h3 * 6.283), 0.0, cos(t * 1.1 + h0 * 6.283)) * u.look.w;
  }
  // 상자 안으로 접는다 (카메라 상대, -box/2 .. box/2)
  var q = world - u.eye.xyz;
  q = q - u.box.xyz * floor(q / u.box.xyz + 0.5);
  let len = select(u.look.x * 1.5, length(u.fall.xyz) * u.fall.w * speed, u.look.z < 1.5);
  let axis = select(vec3<f32>(0.0, 1.0, 0.0), normalize(u.fall.xyz), u.look.z < 1.5);
  let head = q;
  let tail = q - axis * len;
  let to_eye = -normalize(q);
  var side = cross(axis, to_eye);
  if (dot(side, side) < 1e-8) { side = vec3<f32>(1.0, 0.0, 0.0); }
  side = normalize(side) * (u.look.x * 0.5);
  // 두 세모: (0 1 2) (2 1 3), 모서리 0 머리 왼, 1 머리 오른, 2 꼬리 왼, 3 꼬리 오른
  let c = array<u32, 6>(0u, 1u, 2u, 2u, 1u, 3u)[corner];
  let along = f32(c / 2u);
  let across = f32(c % 2u) * 2.0 - 1.0;
  let p = mix(head, tail, along) + side * across;
  out.position = u.view_proj * vec4<f32>(p, 1.0);
  out.uv = vec2<f32>(across, along);
  // 상자 가장자리와 아주 가까운 것은 옅게 (튀어나오고 사라지는 것이 안 보이게)
  let r = length(q.xz) / (0.5 * u.box.x);
  let edge = 1.0 - smoothstep(0.7, 1.0, r);
  let vert = 1.0 - smoothstep(0.8, 1.0, abs(q.y) / (0.5 * u.box.y));
  let near = smoothstep(0.3, 1.2, length(q));
  out.fade = edge * vert * near * select(1.0, 0.0, f32(i) >= u.box.w);
  return out;
}

@fragment
fn fs_main(fin: VsOut) -> @location(0) vec4<f32> {
  var a = 0.0;
  if (u.look.z > 1.5) {
    // 눈송이: 둥글고 부드럽다
    let d = vec2<f32>(fin.uv.x, fin.uv.y * 2.0 - 1.0);
    a = clamp(1.0 - dot(d, d), 0.0, 1.0);
  } else {
    // 빗줄기: 가운데가 짙고 꼬리로 옅어진다
    a = (1.0 - fin.uv.x * fin.uv.x) * (1.0 - fin.uv.y * 0.7);
  }
  a = a * u.look.y * fin.fade;
  if (a <= 0.002) { discard; }
  let tint = select(vec3<f32>(0.75, 0.8, 0.85), vec3<f32>(0.95), u.look.z > 1.5);
  return vec4<f32>(u.light.rgb * tint, a);
}
