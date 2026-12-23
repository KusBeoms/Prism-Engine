// 물결 (자연현상 7단계): 물을 지나는 배·사람·물에 떨어진 것이 미는 물의 파동. 카메라 둘레 네모 격자에서 파동 방정식을 1/60초씩 푼다.
// 칸은 월드에 맞춰 두고 카메라가 움직이면 칸 단위로 옮겨 읽는다. 격자 가장자리는 파도를 삼킨다 (되튀지 않게).
// 입력: binding(0) 유니폼 Ripple, binding(6) 앞 걸음 격자 (칸마다 x 높이 m, y 빠르기 m/s, z 거품 0..1), binding(8) 물을 미는 것 목록 (하나에 vec4 셋).
// 출력: binding(7) 이번 걸음 격자, binding(10) 물결 지도 (x 높이, y ∂높이/∂x, z ∂높이/∂z, w 거품. 가장자리에서 0).
// 진입점: cs_step (걸음마다) → cs_resolve (프레임에 한 번, binding(6)이 마지막 걸음).

struct Ripple {
  a: vec4<f32>,  // x 한 변 칸 수 N, y 칸 크기(m), z 걸음(초), w 이번 걸음에 넣는 것의 수
  b: vec4<f32>,  // xy 앞 격자보다 옮긴 칸 수 (x, z), z 1이면 앞 격자를 버린다, w 파동 빠르기(m/s)
}

@group(0) @binding(0) var<uniform> r: Ripple;
@group(0) @binding(6) var<storage, read_write> before: array<vec4<f32>>;
@group(0) @binding(7) var<storage, read_write> after: array<vec4<f32>>;
@group(0) @binding(8) var<storage, read_write> pushes: array<vec4<f32>>;
@group(0) @binding(10) var ripple_map: texture_storage_2d<rgba16float, write>;

fn cell(p: vec2<i32>) -> vec4<f32> {
  let n = i32(r.a.x);
  if (p.x < 0 || p.y < 0 || p.x >= n || p.y >= n || r.b.z > 0.5) { return vec4<f32>(0.0); }
  return before[u32(p.y * n + p.x)];
}

// 물에 잠긴 것의 자리: 안은 1, 둘레에서 0으로 (half = 앞뒤·옆 반 길이). 안이 평평해 움직이면 앞머리와 뒤꽁무니에서만 물이 오르내린다
fn hull(p: vec2<f32>, at: vec2<f32>, dir: vec2<f32>, half: vec2<f32>) -> f32 {
  let d = p - at;
  let q = vec2<f32>(dot(d, dir), dir.x * d.y - dir.y * d.x) / half;
  return 1.0 - smoothstep(0.6, 1.25, length(q));
}

@compute @workgroup_size(8, 8)
fn cs_step(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = u32(r.a.x);
  if (id.x >= n || id.y >= n) { return; }
  let p = vec2<i32>(id.xy) + vec2<i32>(r.b.xy);
  let s = cell(p);
  let around = cell(p + vec2<i32>(1, 0)).x + cell(p - vec2<i32>(1, 0)).x + cell(p + vec2<i32>(0, 1)).x + cell(p - vec2<i32>(0, 1)).x;
  let c = r.b.w / r.a.y;
  let dt = r.a.z;
  var v = (s.y + dt * c * c * (around - 4.0 * s.x)) * exp(-0.35 * dt);
  var h = (s.x + dt * v) * exp(-0.25 * dt);
  // 거품은 옅게 퍼지며 사라진다
  let spread = cell(p + vec2<i32>(1, 0)).z + cell(p - vec2<i32>(1, 0)).z + cell(p + vec2<i32>(0, 1)).z + cell(p - vec2<i32>(0, 1)).z;
  var foam = mix(s.z, spread * 0.25, 0.02) * exp(-0.35 * dt);
  // 물을 미는 것: 있던 자리의 물은 돌아오고 새 자리의 물은 밀려난다
  let at = (vec2<f32>(id.xy) + 0.5) * r.a.y;
  for (var i = 0u; i < u32(r.a.w); i = i + 1u) {
    let q0 = pushes[i * 3u];
    let q1 = pushes[i * 3u + 1u];
    let q2 = pushes[i * 3u + 2u];
    let now = hull(at, q0.zw, q1.xy, q1.zw);
    h = h + q2.y * now - q2.x * hull(at, q0.xy, q1.xy, q1.zw);
    foam = max(foam, q2.z * smoothstep(0.1, 0.9, now));
  }
  // 가장자리 열두 칸에서 삼킨다
  let e = min(min(id.x, id.y), min(n - 1u - id.x, n - 1u - id.y));
  let keep = 1.0 - 0.15 * (1.0 - smoothstep(0.0, 12.0, f32(e)));
  h = clamp(h, -2.0, 2.0) * keep;
  v = v * keep;
  after[id.y * n + id.x] = vec4<f32>(h, v, foam, 0.0);
}

@compute @workgroup_size(8, 8)
fn cs_resolve(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = u32(r.a.x);
  if (id.x >= n || id.y >= n) { return; }
  let p = vec2<i32>(id.xy);
  let s = cell(p);
  let g = vec2<f32>(cell(p + vec2<i32>(1, 0)).x - cell(p - vec2<i32>(1, 0)).x, cell(p + vec2<i32>(0, 1)).x - cell(p - vec2<i32>(0, 1)).x) / (2.0 * r.a.y);
  let e = min(min(id.x, id.y), min(n - 1u - id.x, n - 1u - id.y));
  let w = smoothstep(0.0, 12.0, f32(e));
  textureStore(ripple_map, p, vec4<f32>(s.x, g, s.z) * w);
}
