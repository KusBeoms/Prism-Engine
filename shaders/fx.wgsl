// 자국(GPU 데칼)과 열 아지랑이 (자연현상 9단계).
//   vs_main·fs_main  자국: 자국마다 상자 하나(정점 36개, 정점 번호로 만든다). 상자 안쪽을 보게 감아 먼 면만 그리고,
//                    화소의 장면 거리(복사본 알파)로 장면 면 자리를 되살려 자국 상자 안이면 무늬를 칠한다.
//                    섞기는 Over: 색 = 장면 × 자국 색 (그을음은 어둡게, 낙엽·물감은 물들게), 알파(거리)는 그대로
//   vs_full·fs_haze  열 아지랑이: 화면 전체. 뜨거운 공 (불·폭발)을 지나는 시선과 먼 땅 위 공기가 위로 흐르는 잡음만큼 장면을 비튼다
// 입력: binding(0) 유니폼 FxU (열 아지랑이, 아래), binding(1) 지금 장면 복사본 (RGBA16F, 알파 = 거리 m), binding(2) 샘플러,
//       binding(8) 프레임 유니폼 FxFrame (보기·투영, 자국 목록).
// 출력: location 0 선형 HDR 색, 알파는 장면 거리 그대로. 깊이 없음.

struct FxU {
  inv_view_proj: mat4x4<f32>,       // 카메라 상대 (투영 × 보기)의 역
  haze: vec4<f32>,                  // x 먼 땅 아지랑이 세기, y 시각(초), z 뜨거운 공 수, w 가장 큰 비틈(px)
  spheres: array<vec4<f32>, 8>,     // xyz 카메라 상대 가운데, w 반지름 (m)
  screen: vec4<f32>,                // xy 장면 크기(px)
}

struct FxFrame {
  view_proj: mat4x4<f32>,           // 카메라 상대 → 클립
  info: vec4<f32>,                  // x 자국 수, y 시각(초), zw 화면 크기(px)
  decals: array<vec4<f32>, 768>,    // 자국 256개 × 3: (가운데 xyz, 반 크기), (가로 축 xyz, 종류), (법선 xyz, 진하기)
}

@group(0) @binding(0) var<uniform> u: FxU;
@group(0) @binding(1) var scene_tex: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(8) var<uniform> ff: FxFrame;

struct DecalOut {
  @builtin(position) position: vec4<f32>,
  @location(0) rel: vec3<f32>,
  @location(1) @interpolate(flat) index: u32,
}

// 상자 모서리 (안쪽을 보게 감는다: 뒤 면 버리기가 카메라 쪽 면을 버리고 먼 면만 남는다)
fn cube_corner(i: u32) -> vec3<f32> {
  var idx = array<u32, 36>(
    0u, 1u, 2u, 2u, 1u, 3u,  4u, 6u, 5u, 5u, 6u, 7u,
    0u, 4u, 1u, 1u, 4u, 5u,  2u, 3u, 6u, 6u, 3u, 7u,
    0u, 2u, 4u, 4u, 2u, 6u,  1u, 5u, 3u, 3u, 5u, 7u);
  let k = idx[i];
  return vec3<f32>(select(-1.0, 1.0, (k & 1u) != 0u), select(-1.0, 1.0, (k & 2u) != 0u), select(-1.0, 1.0, (k & 4u) != 0u));
}

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> DecalOut {
  var out: DecalOut;
  let d = vi / 36u;
  let c = cube_corner(vi % 36u);
  let a = ff.decals[d * 3u];
  let b = ff.decals[d * 3u + 1u];
  let n = ff.decals[d * 3u + 2u];
  let v = cross(n.xyz, b.xyz);
  let p = a.xyz + b.xyz * (c.x * a.w) + n.xyz * (c.y * a.w * 0.5) + v * (c.z * a.w);
  out.rel = p;
  out.index = d;
  out.position = ff.view_proj * vec4<f32>(p, 1.0);
  return out;
}

fn hash2(p: vec2<f32>) -> f32 {
  let q = fract(vec3<f32>(p.xyx) * 0.1031);
  let r = q + dot(q, q.yzx + 33.33);
  return fract((r.x + r.y) * r.z);
}

fn vnoise(p: vec2<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash2(i), hash2(i + vec2<f32>(1.0, 0.0)), w.x), mix(hash2(i + vec2<f32>(0.0, 1.0)), hash2(i + vec2<f32>(1.0, 1.0)), w.x), w.y);
}

fn fbm(p0: vec2<f32>) -> f32 {
  var p = p0;
  var s = 0.0;
  var a = 0.5;
  for (var i = 0; i < 4; i = i + 1) {
    s = s + vnoise(p) * a;
    p = p * 2.07 + vec2<f32>(3.1, 1.7);
    a = a * 0.5;
  }
  return s;
}

// 종류별 무늬: xyz 장면에 곱할 색, w 진하기 (uv −1..1, seed 자국마다 다른 값)
fn pattern(kind: u32, uv: vec2<f32>, seed: f32) -> vec4<f32> {
  let r = length(uv);
  let nz = fbm(uv * 3.0 + vec2<f32>(seed * 17.0, seed * 5.0));
  switch kind {
    case 0u: {  // 그을음: 가운데가 거의 검고 가장자리가 들쭉날쭉
      let a = smoothstep(1.0, 0.25, r + (nz - 0.5) * 0.5);
      return vec4<f32>(mix(vec3<f32>(0.35, 0.32, 0.3), vec3<f32>(0.04, 0.035, 0.03), smoothstep(0.2, 0.9, a)), a);
    }
    case 1u: {  // 검댕: 옅고 넓게
      let a = smoothstep(1.0, 0.45, r + (nz - 0.5) * 0.7) * 0.8;
      return vec4<f32>(0.22, 0.2, 0.19, a);
    }
    case 2u: {  // 젖은 자국: 어둡게
      let a = smoothstep(1.0, 0.6, r + (nz - 0.5) * 0.5) * 0.85;
      return vec4<f32>(0.5, 0.52, 0.56, a);
    }
    case 3u: {  // 금: 휘어진 가는 줄 몇 개
      var q = uv * 2.5 + vec2<f32>(seed * 9.0, 0.0);
      q = q + vec2<f32>(fbm(q * 1.3), fbm(q * 1.3 + 5.0)) * 1.2;
      let line = 1.0 - smoothstep(0.0, 0.08, abs(sin(q.x * 2.0) * cos(q.y * 1.7)));
      return vec4<f32>(0.12, 0.11, 0.1, line * smoothstep(1.0, 0.6, r));
    }
    case 4u: {  // 낙엽: 칸마다 잎 하나 (주황·갈색으로 물든다)
      let g = uv * 2.2;
      let cell = floor(g);
      let h = hash2(cell + seed * 13.0);
      let ctr = cell + 0.5 + (vec2<f32>(hash2(cell + 3.1), hash2(cell + 7.7)) - 0.5) * 0.5;
      let dd = g - ctr;
      let ang = h * 6.283;
      let lp = vec2<f32>(dd.x * cos(ang) - dd.y * sin(ang), dd.x * sin(ang) + dd.y * cos(ang));
      let leaf = 1.0 - smoothstep(0.85, 1.0, length(lp * vec2<f32>(2.3, 3.9)));
      let col = mix(vec3<f32>(1.4, 0.55, 0.15), vec3<f32>(0.8, 0.45, 0.2), h);
      return vec4<f32>(col, leaf * step(0.35, h) * smoothstep(1.0, 0.8, r));
    }
    default: {  // 물감: 붉은 튄 자국
      let a = smoothstep(1.0, 0.85, r + (nz - 0.5) * 0.8);
      return vec4<f32>(1.6, 0.25, 0.22, a);
    }
  }
}

@fragment
fn fs_main(in: DecalOut) -> @location(0) vec4<f32> {
  let s = textureLoad(scene_tex, clamp(vec2<i32>(in.position.xy), vec2<i32>(0), vec2<i32>(ff.info.zw) - 1), 0);
  if (s.a > 59000.0) { discard; }
  let a = ff.decals[in.index * 3u];
  let b = ff.decals[in.index * 3u + 1u];
  let n = ff.decals[in.index * 3u + 2u];
  let p = normalize(in.rel) * s.a;  // 이 화소의 장면 면 (카메라 상대)
  let q = p - a.xyz;
  let v = cross(n.xyz, b.xyz);
  let lx = dot(q, b.xyz) / a.w;
  let ly = dot(q, n.xyz) / (a.w * 0.5);
  let lz = dot(q, v) / a.w;
  if (abs(lx) > 1.0 || abs(ly) > 1.0 || abs(lz) > 1.0) { discard; }
  let pt = pattern(u32(b.w + 0.5), vec2<f32>(lx, lz), fract(a.x * 0.13 + a.z * 0.71));
  let alpha = pt.w * n.w * (1.0 - smoothstep(0.6, 1.0, abs(ly)));
  if (alpha <= 0.002) { discard; }
  return vec4<f32>(s.rgb * pt.xyz, alpha);
}

// ── 열 아지랑이 ──
struct FullOut {
  @builtin(position) position: vec4<f32>,
}

@vertex
fn vs_full(@builtin(vertex_index) vi: u32) -> FullOut {
  var out: FullOut;
  let p = vec2<f32>(f32((vi << 1u) & 2u), f32(vi & 2u));
  out.position = vec4<f32>(p * 2.0 - 1.0, 0.0, 1.0);
  return out;
}

@fragment
fn fs_haze(in: FullOut) -> @location(0) vec4<f32> {
  let size = u.screen.xy;
  let px = in.position.xy;
  let s0 = textureLoad(scene_tex, clamp(vec2<i32>(px), vec2<i32>(0), vec2<i32>(size) - 1), 0);
  let uv = px / size;
  let a = u.inv_view_proj * vec4<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 1.0, 1.0);
  let b = u.inv_view_proj * vec4<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 1e-4, 1.0);
  let d = normalize(b.xyz / b.w - a.xyz / a.w);
  let dist = s0.a;
  // 먼 땅 위: 지평선 둘레에서 먼 것일수록
  var mask = u.haze.x * exp(-abs(d.y) * 25.0) * smoothstep(80.0, 400.0, dist);
  // 뜨거운 공: 시선이 공을 지나고 그 뒤의 것만 비튼다
  let count = i32(u.haze.z);
  for (var i = 0; i < 8; i = i + 1) {
    if (i >= count) { break; }
    let sp = u.spheres[i];
    let t = dot(sp.xyz, d);
    if (t <= 0.0 || dist < t - sp.w) { continue; }
    let perp = length(sp.xyz - d * t);
    mask = mask + (1.0 - smoothstep(0.0, sp.w, perp)) * smoothstep(0.0, sp.w, t);
  }
  mask = clamp(mask, 0.0, 1.0);
  if (mask < 0.002) { return s0; }
  // 위로 흐르는 잡음 (화면 위쪽으로 흘러간다)
  let tm = u.haze.y;
  let q = px * 0.045 + vec2<f32>(0.0, tm * 2.5);
  let off = vec2<f32>(vnoise(q) - 0.5, vnoise(q + vec2<f32>(17.0, 3.0)) - 0.5) * 2.0 * u.haze.w * mask;
  let s1 = textureLoad(scene_tex, clamp(vec2<i32>(px + off), vec2<i32>(0), vec2<i32>(size) - 1), 0);
  return vec4<f32>(s1.rgb, s0.a);
}
