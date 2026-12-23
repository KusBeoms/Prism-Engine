// GPU 입자 (자연현상 2단계). 한 파일에 계산과 그리기가 같이 있다.
//
// 계산 cs_main (일 묶음 64): 입자 하나에 실 하나.
//   입력: binding(0) Sim 유니폼 (192바이트, gfx::ParticleSimBlock과 같은 배치)
//   입출력: binding(6) 입자 버퍼 (Particle × 풀 크기)
//   이어 낼 자리(cursor)부터 낼 수만큼의 칸은 새로 내고, 나머지 산 입자는 나이를 먹이고 움직인다.
//   식은 engine/src/gfx/particles.cpp의 particle_step과 같다 (시험이 둘을 견준다).
//
// 그리기 vs_main/fs_main: 입자마다 정점 6개(네모)를 카메라를 보게 세운다. 죽은 입자는 넓이 0.
//   입력: binding(0) Draw 유니폼 (256바이트), binding(1) 구름 그림자 지도, binding(8) 안 쓰는 프레임 블록,
//         binding(9) 입자 버퍼 (읽기만)
//   출력: 선형 HDR 색. 알파 섞기면 (색, 불투명도)를 Over로 (장면 알파 = 거리를 건드리지 않는다),
//         더하기면 (색 × 불투명도, 0)을 Add로.

struct Particle {
  p: vec4<f32>,  // xyz 닻 기준 자리, w 나이 (음수면 죽음)
  v: vec4<f32>,  // xyz 속도, w 수명
  r: vec4<f32>,  // x 크기 무작위, y 처음 각도, z 도는 쪽, w 0
}

struct Sim {
  origin: vec4<f32>,  // xyz 방출기 자리 (닻 기준), w dt
  axis_x: vec4<f32>,
  axis_y: vec4<f32>,
  axis_z: vec4<f32>,
  dir: vec4<f32>,     // xyz 나오는 쪽, w cos(퍼짐)
  life: vec4<f32>,    // 수명, 수명 들쭉, 빠르기, 빠르기 들쭉
  force: vec4<f32>,   // x 아래 가속, y 저항, z 바람 따르기, w 튐
  shape: vec4<f32>,   // x 모양, yzw 반 크기
  wind: vec4<f32>,    // x sin(방위), y 세기, z cos(방위), w 돌풍
  wind2: vec4<f32>,   // x 시각, y 땅 높이 (닻 기준), z 부딪힘, w 바람 씨앗 (u32 비트)
  anchor: vec4<f32>,  // xyz 닻 (월드)
  spawn: vec4<u32>,   // x cursor, y 낼 수, z 풀 크기, w 씨앗
}

const TAU: f32 = 6.28318530718;

fn hash_u32(x0: u32) -> u32 {
  var x = x0;
  x = x ^ (x >> 16u);
  x = x * 0x7feb352du;
  x = x ^ (x >> 15u);
  x = x * 0x846ca68bu;
  x = x ^ (x >> 16u);
  return x;
}

fn rnd(i: u32, k: u32, seed: u32) -> f32 {
  let x = f32(hash_u32(i ^ hash_u32(k ^ hash_u32(seed)))) * (1.0 / 4294967296.0);
  return min(x, 0.99999994);
}

fn hash01(x: i32, y: i32, z: i32, seed: u32) -> f32 {
  let h = hash_u32(bitcast<u32>(x) ^ hash_u32(bitcast<u32>(y) ^ hash_u32(bitcast<u32>(z) ^ hash_u32(seed))));
  return f32(h) * (1.0 / 4294967296.0);
}

fn mixf(a: f32, b: f32, t: f32) -> f32 { return a * (1.0 - t) + b * t; }

fn vnoise(p: vec3<f32>, seed: u32) -> f32 {
  let f = floor(p);
  let i = vec3<i32>(f);
  var t = p - f;
  t = t * t * (3.0 - 2.0 * t);
  let a = mixf(mixf(hash01(i.x, i.y, i.z, seed), hash01(i.x + 1, i.y, i.z, seed), t.x),
               mixf(hash01(i.x, i.y + 1, i.z, seed), hash01(i.x + 1, i.y + 1, i.z, seed), t.x), t.y);
  let b = mixf(mixf(hash01(i.x, i.y, i.z + 1, seed), hash01(i.x + 1, i.y, i.z + 1, seed), t.x),
               mixf(hash01(i.x, i.y + 1, i.z + 1, seed), hash01(i.x + 1, i.y + 1, i.z + 1, seed), t.x), t.y);
  return mixf(a, b, t.z) * 2.0 - 1.0;
}

// ---- 계산 ----

@group(0) @binding(0) var<uniform> sim: Sim;
@group(0) @binding(6) var<storage, read_write> parts: array<Particle>;

// gfx::wind_at과 같은 바람 (float)
fn wind_at(pw: vec3<f32>) -> vec3<f32> {
  let dx = sim.wind.x;
  let dz = sim.wind.z;
  let speed = sim.wind.y;
  let g = sim.wind.w;
  let t = sim.wind2.x;
  let seed = bitcast<u32>(sim.wind2.w);
  let along = pw.x * dx + pw.z * dz - speed * t;
  let across = -pw.x * dz + pw.z * dx;
  let k = 1.0 / 30.0;
  let n1 = vnoise(vec3<f32>(along * k, across * k, pw.y * k), seed) * 0.65 +
           vnoise(vec3<f32>(along * k * 2.3, across * k * 2.3, pw.y * k * 2.3), seed + 1u) * 0.35;
  let n2 = vnoise(vec3<f32>(along * k * 0.7 + 17.3, across * k * 0.7, t * 0.05), seed + 2u);
  let s = speed * max(0.0, 1.0 + g * n1);
  let turn = g * 0.35 * n2;
  let c = cos(turn);
  let sn = sin(turn);
  return vec3<f32>((dx * c + dz * sn) * s, g * speed * 0.08 * n2, (-dx * sn + dz * c) * s);
}

fn integrate(q0: Particle, h: f32) -> Particle {
  var q = q0;
  let pw = sim.anchor.xyz + q.p.xyz;
  let air = wind_at(pw) * sim.force.z;
  var v = q.v.xyz + vec3<f32>(0.0, -sim.force.x, 0.0) * h;
  let k = 1.0 - exp(-sim.force.y * h);
  v = v + (air - v) * k;
  var p = q.p.xyz + v * h;
  if (sim.wind2.z > 0.5 && p.y < sim.wind2.y) {
    p.y = sim.wind2.y;
    v.y = abs(v.y) * sim.force.w;
    v.x = v.x * 0.8;
    v.z = v.z * 0.8;
  }
  q.p = vec4<f32>(p, q.p.w);
  q.v = vec4<f32>(v, q.v.w);
  return q;
}

fn spawn(i: u32, rel: u32) -> Particle {
  let seed = sim.spawn.w;
  var r: array<f32, 8>;
  for (var k = 0u; k < 8u; k = k + 1u) { r[k] = rnd(i, k, seed); }
  let hs = sim.shape.yzw;
  var local = vec3<f32>(0.0);
  let shape = i32(sim.shape.x + 0.5);
  if (shape == 1) {
    let z = r[0] * 2.0 - 1.0;
    let a = r[1] * TAU;
    let rr = pow(r[2], 1.0 / 3.0);
    let sxy = sqrt(max(0.0, 1.0 - z * z));
    local = vec3<f32>(sxy * cos(a) * rr * hs.x, z * rr * hs.y, sxy * sin(a) * rr * hs.z);
  } else if (shape == 2) {
    local = vec3<f32>((r[0] * 2.0 - 1.0) * hs.x, (r[1] * 2.0 - 1.0) * hs.y, (r[2] * 2.0 - 1.0) * hs.z);
  } else if (shape == 3) {
    let a = r[1] * TAU;
    let rr = sqrt(r[2]);
    local = vec3<f32>(cos(a) * rr * hs.x, 0.0, sin(a) * rr * hs.z);
  }
  let pos = sim.origin.xyz + sim.axis_x.xyz * local.x + sim.axis_y.xyz * local.y + sim.axis_z.xyz * local.z;
  let d = sim.dir.xyz;
  let cos_t = 1.0 - (1.0 - sim.dir.w) * r[3];
  let sin_t = sqrt(max(0.0, 1.0 - cos_t * cos_t));
  let phi = r[4] * TAU;
  var up = vec3<f32>(1.0, 0.0, 0.0);
  if (abs(d.y) < 0.99) { up = vec3<f32>(0.0, 1.0, 0.0); }
  let t = normalize(cross(up, d));
  let bt = cross(d, t);
  let vdir = d * cos_t + (t * cos(phi) + bt * sin(phi)) * sin_t;
  let speed = sim.life.z * (1.0 + sim.life.w * (r[5] * 2.0 - 1.0));
  let life = max(0.05, sim.life.x * (1.0 + sim.life.y * (r[6] * 2.0 - 1.0)));
  let age = sim.origin.w * (f32(rel) + 0.5) / f32(max(1u, sim.spawn.y));
  var q: Particle;
  q.p = vec4<f32>(pos, age);
  q.v = vec4<f32>(vdir * speed, life);
  var turn = 1.0;
  if (rnd(i, 9u, seed) < 0.5) { turn = -1.0; }
  q.r = vec4<f32>(r[7] * 2.0 - 1.0, rnd(i, 8u, seed) * TAU, turn, 0.0);
  return integrate(q, age);
}

@compute @workgroup_size(64)
fn cs_main(@builtin(global_invocation_id) gid: vec3<u32>) {
  let i = gid.x;
  let cap = sim.spawn.z;
  if (i >= cap) { return; }
  var q = parts[i];
  let dt = sim.origin.w;
  let rel = (i + cap - (sim.spawn.x % cap)) % cap;
  if (rel < sim.spawn.y) {
    q = spawn(i, rel);
  } else if (q.p.w >= 0.0) {
    q.p.w = q.p.w + dt;
    if (q.p.w >= q.v.w) {
      q.p.w = -1.0;
    } else {
      q = integrate(q, dt);
    }
  }
  parts[i] = q;
}

// ---- 그리기 ----

struct Draw {
  view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기)
  anchor: vec4<f32>,       // xyz 닻 - 눈, w 돌기 (라디안/s)
  right: vec4<f32>,        // xyz 카메라 오른쪽, w 처음 크기
  up: vec4<f32>,           // xyz 카메라 위, w 끝 크기
  c0: vec4<f32>,           // 처음 색 (선형 RGB, 불투명도)
  c1: vec4<f32>,           // 끝 색
  sun_dir: vec4<f32>,      // xyz 해 쪽, w 크기 들쭉
  sun_color: vec4<f32>,    // rgb 해 휘도, w 스스로 빛
  ambient: vec4<f32>,      // rgb 하늘빛 평균 휘도, w 빛 받기(1)
  misc: vec4<f32>,         // x 더하기 섞기(1), yzw 0
  cloud0: vec4<f32>,       // 구름 그림자 지도 자리 (pbr.wgsl의 frame.cloud0·cloud1과 같다)
  cloud1: vec4<f32>,
}

@group(0) @binding(0) var<uniform> u: Draw;
@group(0) @binding(1) var cloud_map: texture_2d<f32>;

// 구름 그림자: 해빛에 곱할 비율 (pbr.wgsl의 cloud_sun). 정점에서 읽으므로 샘플러 없이 네 칸을 손으로 섞는다
fn cloud_sun(p: vec3<f32>) -> f32 {
  if (u.cloud0.z <= 0.0) { return 1.0; }
  let uv = (p.xz - u.cloud0.xy * p.y + u.cloud1.xy) * u.cloud0.z + 0.5;
  if (any(uv < vec2<f32>(0.0)) || any(uv > vec2<f32>(1.0))) { return 1.0; }
  let size = vec2<i32>(textureDimensions(cloud_map));
  let t = uv * vec2<f32>(size) - 0.5;
  let i = vec2<i32>(floor(t));
  let f = fract(t);
  let hi = size - 1;
  let a = textureLoad(cloud_map, clamp(i, vec2<i32>(0), hi), 0).r;
  let b = textureLoad(cloud_map, clamp(i + vec2<i32>(1, 0), vec2<i32>(0), hi), 0).r;
  let c = textureLoad(cloud_map, clamp(i + vec2<i32>(0, 1), vec2<i32>(0), hi), 0).r;
  let d = textureLoad(cloud_map, clamp(i + vec2<i32>(1, 1), vec2<i32>(0), hi), 0).r;
  return mix(mix(mix(a, b, f.x), mix(c, d, f.x), f.y), u.cloud0.w, clamp((p.y - u.cloud1.z) * u.cloud1.w, 0.0, 1.0));
}
@group(0) @binding(9) var<storage, read> drawn: array<Particle>;

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) uv: vec2<f32>,
  @location(1) color: vec4<f32>,
}

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> VsOut {
  var out: VsOut;
  let q = drawn[vi / 6u];
  let c = vi % 6u;
  var corner = vec2<f32>(-1.0, -1.0);
  if (c == 1u) { corner = vec2<f32>(1.0, -1.0); }
  if (c == 2u || c == 4u) { corner = vec2<f32>(1.0, 1.0); }
  if (c == 5u) { corner = vec2<f32>(-1.0, 1.0); }
  if (q.p.w < 0.0 || q.v.w <= 0.0) {
    out.position = vec4<f32>(0.0, 0.0, -1.0, 1.0);
    out.uv = vec2<f32>(0.0);
    out.color = vec4<f32>(0.0);
    return out;
  }
  let t = clamp(q.p.w / q.v.w, 0.0, 1.0);
  let size = max(0.0, mix(u.right.w, u.up.w, t) * (1.0 + u.sun_dir.w * q.r.x)) * 0.5;
  let ang = q.r.y + q.r.z * u.anchor.w * q.p.w;
  let ca = cos(ang);
  let sa = sin(ang);
  let rc = vec2<f32>(corner.x * ca - corner.y * sa, corner.x * sa + corner.y * ca);
  let center = u.anchor.xyz + q.p.xyz;
  let world = center + (u.right.xyz * rc.x + u.up.xyz * rc.y) * size;
  out.position = u.view_proj * vec4<f32>(world, 1.0);
  out.uv = corner;
  var col = mix(u.c0, u.c1, t);
  // 눈 바로 앞은 옅게 (카메라에 붙은 네모가 화면을 덮지 않게)
  col.a = col.a * clamp((length(center) - 0.3) / 1.0, 0.0, 1.0);
  var rgb = col.rgb;
  if (u.ambient.w > 0.5) {
    // 빛 받기: 흩어지는 알갱이 덩어리로 보고 해는 위쪽을 조금 더, 하늘빛은 고르게
    let sun = u.sun_color.rgb * (0.55 + 0.2 * max(0.0, u.sun_dir.y)) / 3.14159265 * cloud_sun(center);
    rgb = col.rgb * (sun + u.ambient.rgb);
  }
  rgb = rgb + col.rgb * u.sun_color.w;
  out.color = vec4<f32>(rgb, col.a);
  return out;
}

@fragment
fn fs_main(fin: VsOut) -> @location(0) vec4<f32> {
  let d = length(fin.uv);
  var a = clamp(1.0 - d, 0.0, 1.0);
  a = a * a * (3.0 - 2.0 * a);
  let alpha = fin.color.a * a;
  if (alpha <= 0.002) { discard; }
  if (u.misc.x > 0.5) {
    return vec4<f32>(fin.color.rgb * alpha, 0.0);
  }
  return vec4<f32>(fin.color.rgb, alpha);
}
