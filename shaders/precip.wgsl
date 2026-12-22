// 비·진눈깨비·눈 (자연현상 5단계): 카메라 둘레 상자 안 빗줄기·눈송이를 네모로 그린다.
// 정점 버퍼 없이 정점 번호로 방울 번호(÷6)와 네모 모서리(%6)를 정한다. 방울은 월드에 머물고(눈 자리를 상자로 접어 빼고)
// 상자 안에서 되풀이되니, 카메라가 움직여도 비가 따라오지 않는다.
// 방울 수 뒤의 정점은 튀는 물방울이다: 가림 지도에서 비가 닿는 높이를 읽어 그 자리에 잠깐 왕관처럼 튀는 네모를 세운다.
// 지붕·차양 밑의 빗줄기는 가림 지도(위에서 본 깊이)로 지운다.
// 입력: binding(0) 유니폼 Precip (아래), binding(1) 비 가림 깊이 지도(r + g/1024), 정점 번호 0 .. (방울 수 + 튀는 물방울 수) × 6.
// 출력: location 0 색(선형 HDR, 알파 = 덮는 정도). 섞기는 Over라 장면 알파(거리)는 그대로 남는다. 깊이는 보기만 한다.

struct Precip {
  view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기, TAA 흔들림 포함)
  box: vec4<f32>,          // xyz 상자 크기(m), w 방울 수
  eye: vec4<f32>,          // xyz 눈 자리를 상자 크기로 접은 값(m), w 시각(초)
  fall: vec4<f32>,         // xyz 떨어지는 속도(m/s, 바람 포함), w 빗줄기 길이(초: 속도 × 이것)
  look: vec4<f32>,         // x 폭(m), y 불투명도, z 종류(0 비 1 진눈깨비 2 눈), w 눈 흔들림(m)
  light: vec4<f32>,        // rgb 방울이 받는 빛 (하늘빛 + 해빛 + 번개), w 0
  cover0: vec4<f32>,       // xy 높이 1 m에 밀리는 길이, z 1/지도 한 변(1/m, 0이면 가림 없음), w 깊이 1까지의 높이(m)
  cover1: vec4<f32>,       // xy 칸 맞춤 밀기(m), z 깊이 0의 높이(카메라 상대, m), w 튀는 물방울 상자 한 변(m)
  splash: vec4<f32>,       // xy 튀는 물방울 상자로 접은 눈 자리(기울인 바닥 좌표, m), z 한 번 튀는 시간(초), w 불투명도
}

@group(0) @binding(0) var<uniform> u: Precip;
@group(0) @binding(1) var cover_map: texture_2d<f32>;

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) uv: vec2<f32>,     // x 폭 쪽 -1..1, y 길이 쪽 0(머리)..1(꼬리)
  @location(1) fade: f32,
  @location(2) life: f32,         // 튀는 물방울의 나이 0..1, 빗줄기는 -1
  @location(3) seed: f32,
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

// 기울인 바닥 좌표 q(= p.xz - k·p.y)에서 비가 처음 닿는 높이 (카메라 상대, m)
fn cover_height(q: vec2<f32>, shift: vec2<i32>) -> f32 {
  let size = vec2<i32>(textureDimensions(cover_map));
  let uv = (q + u.cover1.xy) * u.cover0.z + 0.5;
  let e = textureLoad(cover_map, clamp(vec2<i32>(uv * vec2<f32>(size)) + shift, vec2<i32>(0), size - 1), 0);
  return (e.r + e.g / 1024.0) * u.cover0.w + u.cover1.z;
}

fn splash(i: u32, corner: u32) -> VsOut {
  var out: VsOut;
  // 물방울마다 시작을 어긋나게 하고, 튈 때마다 다른 자리로 옮긴다
  let clock = u.eye.w / u.splash.z + hash11(i * 7u + 5u);
  let turn = u32(floor(clock));
  let life = fract(clock);
  let r0 = hash11(i * 13u + turn * 7919u + 11u);
  let r1 = hash11(i * 17u + turn * 6271u + 23u);
  let r2 = hash11(i * 19u + turn * 4409u + 37u);
  let box = u.cover1.w;
  var q = vec2<f32>(r0, r1) * box - u.splash.xy;
  q = q - box * floor(q / box + 0.5);
  let y = cover_height(q, vec2<i32>(0));
  // 벼랑·벽 끝과 비스듬한 면에서는 튀지 않는다
  let slope = max(abs(cover_height(q, vec2<i32>(1, 0)) - y), abs(cover_height(q, vec2<i32>(0, 1)) - y));
  let base = vec3<f32>(q.x + u.cover0.x * y, y, q.y + u.cover0.y * y);
  let dist = length(base);
  let to_eye = -base / max(dist, 1e-3);
  var side = cross(vec3<f32>(0.0, 1.0, 0.0), to_eye);
  if (dot(side, side) < 1e-6) { side = vec3<f32>(1.0, 0.0, 0.0); }
  side = normalize(side);
  // 내려다보면 네모를 눕혀 그래도 보이게 한다
  let up = normalize(vec3<f32>(0.0, 1.0, 0.0) - to_eye * to_eye.y * 0.8);
  let c = array<u32, 6>(0u, 1u, 2u, 2u, 1u, 3u)[corner];
  let across = f32(c % 2u) * 2.0 - 1.0;
  let along = f32(c / 2u);
  let size = 0.05 + 0.05 * r2;
  let p = base + side * across * size + up * along * size * 1.4 + vec3<f32>(0.0, 0.004, 0.0) + to_eye * 0.01;
  out.position = u.view_proj * vec4<f32>(p, 1.0);
  out.uv = vec2<f32>(across, along);
  let ok = y > u.cover1.z + 0.5 && slope < 0.12;
  out.fade = select(0.0, 1.0 - smoothstep(0.3, 0.5, dist / box), ok) * smoothstep(0.3, 0.8, dist);
  if (out.fade <= 0.0) { out.position = vec4<f32>(0.0, 0.0, -1.0, 1.0); }
  out.life = life;
  out.seed = r2;
  return out;
}

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> VsOut {
  var out: VsOut;
  let i = vi / 6u;
  let corner = vi % 6u;
  if (f32(i) >= u.box.w) { return splash(i - u32(u.box.w), corner); }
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
  out.fade = edge * vert * near;
  out.life = -1.0;
  out.seed = h3;
  // 지붕·차양 밑이면 그리지 않는다 (같은 빗줄기 위의 가장 높은 면보다 머리가 낮으면)
  if (u.cover0.z > 0.0 && head.y < cover_height(head.xz - u.cover0.xy * head.y, vec2<i32>(0))) {
    out.fade = 0.0;
    out.position = vec4<f32>(0.0, 0.0, -1.0, 1.0);
  }
  return out;
}

@fragment
fn fs_main(fin: VsOut) -> @location(0) vec4<f32> {
  var a = 0.0;
  if (fin.life >= 0.0) {
    // 왕관: 크기와 빠르기가 저마다 다른 작은 물방울이 포물선으로 튀고, 맞은 자리에는 얇은 물막이 잠깐 선다
    let s = fin.life;
    for (var k = 0; k < 5; k = k + 1) {
      let h = fract(fin.seed * 7.31 + f32(k) * 0.618);
      let g = fract(fin.seed * 23.7 + f32(k) * 0.377);
      let at = vec2<f32>((h * 2.0 - 1.0) * 0.9 * s, 4.0 * (0.25 + 0.65 * g) * s * (1.0 - s));
      let d = (fin.uv - at) * vec2<f32>(1.0, 0.7) / (0.04 + 0.05 * g);
      a = max(a, 1.0 - dot(d, d));
    }
    let film = vec2<f32>(fin.uv.x / (0.12 + 0.3 * s), fin.uv.y / (0.28 * (1.0 - s) + 0.01));
    a = max(clamp(a, 0.0, 1.0), clamp(1.0 - dot(film, film), 0.0, 1.0) * 0.5 * (1.0 - s));
    a = a * (1.0 - s * s) * u.splash.w * fin.fade;
    if (a <= 0.004) { discard; }
    return vec4<f32>(u.light.rgb * vec3<f32>(0.85, 0.9, 0.95), a);
  }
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
