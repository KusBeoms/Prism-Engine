// HDR 후처리 사슬 (gfx/post/hdr-post.ts·taa.ts 이식). 모든 패스가 화면을 덮는 삼각형 하나(정점 3개, 정점 버퍼 없음)를 그린다.
//   fs_taa          : 시간 누적 안티에일리어싱. 거리(알파)로 지난 프레임 자리를 되짚고 YCoCg 분산 상자로 자른다
//   fs_down_karis   : 블룸 첫 다운샘플(13탭, Karis 평균)        fs_down : 다음 다운샘플(13탭)
//   fs_up           : 블룸 업샘플(3×3 텐트, 더하기 섞기)
//   fs_lum_first    : 장면 휘도의 log2를 64×64로              fs_lum  : 쌍선형 한 탭으로 반씩 줄이기 (1×1까지)
//   fs_adapt        : 자동 노출 적응 (1×1, 지난 값과 번갈이)
//   fs_lens_wet     : 렌즈가 비를 맞는 정도 (1×1, 지난 값과 번갈이). 지붕 밑이면 마른다
//   fs_composite    : 블룸 섞기 → 노출 → 톤매핑 → sRGB (FXAA면 알파에 휘도)
//   fs_fxaa         : FXAA (Lottes 간단판)
// 공통 유니폼(192바이트)은 패스마다 칸 하나. a, b의 뜻은 패스마다 다르다(각 함수 위에 적었다).
// uv는 출력 자리(rect)에서 잰다: uv = (화소 좌표 - rect.xy) / rect.zw. 텍스처 uv와 같이 위가 0.
// 셰이더는 균일 제어 흐름 규칙 때문에 모두 textureSampleLevel로 읽는다.

struct Post {
  // TAA: 이번 프레임(흔들림 뺀) 카메라 상대 투영 × 보기의 역.
  // 합치기(fs_composite)는 투영을 안 쓰므로 렌즈 값을 싣는다 (자연현상 9단계):
  //   [0] xy 해 화면 자리(uv), z 해가 앞에 있음(1), w 플레어 세기  [1] rgb 해 빛 색(휘도 1), w 렌즈 먼지 세기
  //   [2] x 색수차, y 렌즈 빗방울 세기, z 시각(초), w 화면 가로/세로
  //   [3] x 스타버스트 세기, y 조리개 날 수, z 해 원반 반지름(화면 높이가 1)
  inv_view_proj: mat4x4<f32>,
  prev_view_proj: mat4x4<f32>,  // TAA: 지난 프레임 투영 × 보기 × (이번 눈 - 지난 눈 이동)
  texel: vec4<f32>,             // xy: 읽는 그림의 1/크기, zw: 이번 흔들림(NDC)
  a: vec4<f32>,
  b: vec4<f32>,
  rect: vec4<f32>,              // 쓰는 자리(픽셀): x, y, 너비, 높이
  grade: vec4<f32>,             // 합치기: 채도, 대비, 색온도(−1..1), 비네트
  tint: vec4<f32>,              // 합치기: 색 곱하기 rgb
}

@group(0) @binding(0) var<uniform> u: Post;
@group(0) @binding(1) var src: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var src2: texture_2d<f32>;
@group(0) @binding(4) var src3: texture_2d<f32>;
@group(0) @binding(5) var src4: texture_2d<f32>;

const SKY_DIST: f32 = 50000.0;

struct VsOut {
  @builtin(position) position: vec4<f32>,
}

@vertex
fn vs_full(@builtin(vertex_index) i: u32) -> VsOut {
  var out: VsOut;
  let p = vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u));
  out.position = vec4<f32>(p * 2.0 - 1.0, 0.0, 1.0);
  return out;
}

fn uv_of(pos: vec4<f32>) -> vec2<f32> {
  return (pos.xy - u.rect.xy) / u.rect.zw;
}

fn lum(c: vec3<f32>) -> f32 {
  return dot(c, vec3<f32>(0.2126, 0.7152, 0.0722));
}

fn tap(uv: vec2<f32>, o: vec2<f32>) -> vec3<f32> {
  return textureSampleLevel(src, lin, uv + o * u.texel.xy, 0.0).rgb;
}

// ---- 블룸 ----

fn kw(c: vec3<f32>) -> vec3<f32> {
  return c / (1.0 + lum(c));
}

fn down13(uv: vec2<f32>, karis: bool) -> vec3<f32> {
  let a = tap(uv, vec2<f32>(-2.0, 2.0));
  let b = tap(uv, vec2<f32>(0.0, 2.0));
  let c = tap(uv, vec2<f32>(2.0, 2.0));
  let d = tap(uv, vec2<f32>(-2.0, 0.0));
  let e = tap(uv, vec2<f32>(0.0, 0.0));
  let f = tap(uv, vec2<f32>(2.0, 0.0));
  let g = tap(uv, vec2<f32>(-2.0, -2.0));
  let h = tap(uv, vec2<f32>(0.0, -2.0));
  let i = tap(uv, vec2<f32>(2.0, -2.0));
  let j = tap(uv, vec2<f32>(-1.0, 1.0));
  let k = tap(uv, vec2<f32>(1.0, 1.0));
  let l = tap(uv, vec2<f32>(-1.0, -1.0));
  let m = tap(uv, vec2<f32>(1.0, -1.0));
  if (karis) {
    let g0 = (a + b + d + e) * 0.25;
    let g1 = (b + c + e + f) * 0.25;
    let g2 = (d + e + g + h) * 0.25;
    let g3 = (e + f + h + i) * 0.25;
    let g4 = (j + k + l + m) * 0.25;
    let w0 = kw(g0);
    let w1 = kw(g1);
    let w2 = kw(g2);
    let w3 = kw(g3);
    let w4 = kw(g4);
    let s = 0.125 * (lum(w0) / max(lum(g0), 1e-5) + lum(w1) / max(lum(g1), 1e-5) + lum(w2) / max(lum(g2), 1e-5)
                     + lum(w3) / max(lum(g3), 1e-5)) + 0.5 * lum(w4) / max(lum(g4), 1e-5);
    return (0.125 * (w0 + w1 + w2 + w3) + 0.5 * w4) / max(s, 1e-5);
  }
  return e * 0.125 + (a + c + g + i) * 0.03125 + (b + d + f + h) * 0.0625 + (j + k + l + m) * 0.125;
}

@fragment
fn fs_down_karis(in: VsOut) -> @location(0) vec4<f32> {
  return vec4<f32>(max(down13(uv_of(in.position), true), vec3<f32>(0.0)), 1.0);
}

@fragment
fn fs_down(in: VsOut) -> @location(0) vec4<f32> {
  return vec4<f32>(max(down13(uv_of(in.position), false), vec3<f32>(0.0)), 1.0);
}

// a.x: 반경 배율 (0.5 + bloom_radius)
@fragment
fn fs_up(in: VsOut) -> @location(0) vec4<f32> {
  let uv = uv_of(in.position);
  let r = u.a.x;
  let s = tap(uv, vec2<f32>(0.0)) * 4.0
    + (tap(uv, vec2<f32>(-r, 0.0)) + tap(uv, vec2<f32>(r, 0.0)) + tap(uv, vec2<f32>(0.0, -r)) + tap(uv, vec2<f32>(0.0, r))) * 2.0
    + tap(uv, vec2<f32>(-r, -r)) + tap(uv, vec2<f32>(r, -r)) + tap(uv, vec2<f32>(-r, r)) + tap(uv, vec2<f32>(r, r));
  return vec4<f32>(s / 16.0, 1.0);
}

// ---- 자동 노출 ----

@fragment
fn fs_lum_first(in: VsOut) -> @location(0) vec4<f32> {
  let c = textureSampleLevel(src, lin, uv_of(in.position), 0.0);
  return vec4<f32>(log2(max(lum(c.rgb), 1e-4)), 0.0, 0.0, 1.0);
}

@fragment
fn fs_lum(in: VsOut) -> @location(0) vec4<f32> {
  return vec4<f32>(textureSampleLevel(src, lin, uv_of(in.position), 0.0).r, 0.0, 0.0, 1.0);
}

// src: 평균 log 휘도(1×1), src2: 지난 적응 값(1×1)
// a: (dt, key, min_ev, max_ev), b: (밝아지는 속도, 어두워지는 속도, 1이면 처음부터, 밤 중간 회색 배율)
// 밤 (자연현상 8단계): 평균 휘도가 박명보다 어두우면 맞출 회색을 낮춰 밤이 밤답게 어둡다 (별·달·가로등이 돋보인다)
@fragment
fn fs_adapt(in: VsOut) -> @location(0) vec4<f32> {
  let avg = textureLoad(src, vec2<i32>(0, 0), 0).r;
  let dark = 1.0 - smoothstep(-8.0, -4.0, avg);
  let key = u.a.y * mix(1.0, max(u.b.w, 0.01), dark);
  let target_ev = clamp(log2(key) - avg, u.a.z, u.a.w);
  var p = textureLoad(src2, vec2<i32>(0, 0), 0).r;
  if (u.b.z > 0.5) {
    p = target_ev;
  }
  let speed = select(u.b.y, u.b.x, target_ev > p);
  return vec4<f32>(p + (target_ev - p) * (1.0 - exp(-u.a.x * speed)), 0.0, 0.0, 1.0);
}

// ---- 렌즈 젖음 ----
// src: 비 가림 깊이 지도, src2: 지난 값(1×1). rect: 1×1
// a: (흐른 초, 1이면 처음부터, 1이면 가림 지도 있음, 1/지도 한 변), b: (칸 맞춤 밀기 xy, 깊이 0의 높이, 깊이 1까지의 높이)
// 눈을 지나는 빗줄기(기울인 바닥 좌표 0) 둘레 다섯 곳에서 하늘이 트였는지 본다
@fragment
fn fs_lens_wet(in: VsOut) -> @location(0) vec4<f32> {
  var open = 1.0;
  if (u.a.z > 0.5) {
    let size = vec2<i32>(textureDimensions(src));
    var o = array<vec2<f32>, 5>(vec2<f32>(0.0), vec2<f32>(0.3, 0.0), vec2<f32>(-0.3, 0.0), vec2<f32>(0.0, 0.3), vec2<f32>(0.0, -0.3));
    open = 0.0;
    for (var i = 0; i < 5; i = i + 1) {
      let uv = (o[i] + u.b.xy) * u.a.w + 0.5;
      let e = textureLoad(src, clamp(vec2<i32>(uv * vec2<f32>(size)), vec2<i32>(0), size - 1), 0);
      open = open + select(0.0, 0.2, (e.r + e.g / 1024.0) * u.b.w + u.b.z < 0.05);
    }
  }
  var w = open;
  if (u.a.y < 0.5) {
    let p = textureLoad(src2, vec2<i32>(0, 0), 0).r;
    // 맞기 시작하면 1초, 가려지면 3초쯤에 마른다
    w = p + (open - p) * (1.0 - exp(-u.a.x * select(1.0, 3.0, open > p)));
  }
  return vec4<f32>(w, 0.0, 0.0, 1.0);
}

// ---- 톤매핑 (engine/src/gfx/tonemap.cpp와 같은 식) ----

fn rrt_odt(x: vec3<f32>) -> vec3<f32> {
  return (x * (x + 0.0245786) - 0.000090537) / (x * (0.983729 * x + 0.4329510) + 0.238081);
}

fn agx_curve(x: vec3<f32>) -> vec3<f32> {
  let x2 = x * x;
  let x4 = x2 * x2;
  return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}

fn tone_map(op: i32, c: vec3<f32>) -> vec3<f32> {
  if (op == 0) {
    let aces_in = mat3x3<f32>(0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777);
    let aces_out = mat3x3<f32>(1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602);
    return clamp(aces_out * rrt_odt(aces_in * (c / 0.6)), vec3<f32>(0.0), vec3<f32>(1.0));
  }
  if (op == 1) {
    let agx_in = mat3x3<f32>(0.856627153315983, 0.137318972929847, 0.11189821299995, 0.0951212405381588, 0.761241990602591,
                             0.0767994186031903, 0.0482516061458583, 0.101439036467562, 0.811302368396859);
    let agx_out = mat3x3<f32>(1.1271005818144368, -0.1413297634984383, -0.14132976349843826, -0.11060664309660323,
                              1.157823702216272, -0.11060664309660294, -0.016493938717834573, -0.016493938717834257,
                              1.2519364065950405);
    let to2020 = mat3x3<f32>(0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0113, 0.8956);
    let from2020 = mat3x3<f32>(1.6605, -0.1246, -0.0182, -0.5876, 1.1329, -0.1006, -0.0728, -0.0083, 1.1187);
    let v = agx_in * (to2020 * c);
    let e = clamp((log2(max(v, vec3<f32>(1e-10))) + 12.47393) / (4.026069 + 12.47393), vec3<f32>(0.0), vec3<f32>(1.0));
    let o = agx_out * agx_curve(e);
    return clamp(from2020 * pow(max(o, vec3<f32>(0.0)), vec3<f32>(2.2)), vec3<f32>(0.0), vec3<f32>(1.0));
  }
  if (op == 2) {
    let x = min(c.r, min(c.g, c.b));
    let offset = select(0.04, x - 6.25 * x * x, x < 0.08);
    var v = c - offset;
    let peak = max(v.r, max(v.g, v.b));
    let start = 0.76;
    if (peak < start) {
      return clamp(v, vec3<f32>(0.0), vec3<f32>(1.0));
    }
    let d = 1.0 - start;
    let new_peak = 1.0 - d * d / (peak + d - start);
    v = v * (new_peak / peak);
    let g = 1.0 - 1.0 / (0.15 * (peak - new_peak) + 1.0);
    return clamp(mix(v, vec3<f32>(new_peak), g), vec3<f32>(0.0), vec3<f32>(1.0));
  }
  if (op == 3) {
    return clamp(c / (1.0 + c), vec3<f32>(0.0), vec3<f32>(1.0));
  }
  return clamp(c, vec3<f32>(0.0), vec3<f32>(1.0));
}

fn linear_to_srgb(c: vec3<f32>) -> vec3<f32> {
  let lo = c * 12.92;
  let hi = 1.055 * pow(max(c, vec3<f32>(0.0)), vec3<f32>(1.0 / 2.4)) - 0.055;
  return select(hi, lo, c < vec3<f32>(0.0031308));
}

fn heat(t: f32) -> vec3<f32> {
  return clamp(vec3<f32>(1.5 - abs(4.0 * t - 3.0), 1.5 - abs(4.0 * t - 2.0), 1.5 - abs(4.0 * t - 1.0)), vec3<f32>(0.0), vec3<f32>(1.0));
}

// 색 보정 (C4b 221): 노출 뒤 톤매핑 앞 선형 값에서. 색온도는 빨강·파랑을 밀고 당긴 뒤 밝기를 맞추고,
// 채도는 휘도 둘레로, 대비는 중간 회색 0.18 둘레로 로그 공간에서 늘인다.
fn color_grade(c0: vec3<f32>) -> vec3<f32> {
  var c = c0 * u.tint.rgb;
  let t = u.grade.z;
  let wb = vec3<f32>(1.0 + 0.25 * t, 1.0 + 0.03 * t, 1.0 - 0.25 * t);
  c = c * wb / dot(wb, vec3<f32>(0.2126, 0.7152, 0.0722));
  let l = dot(c, vec3<f32>(0.2126, 0.7152, 0.0722));
  c = max(mix(vec3<f32>(l), c, u.grade.x), vec3<f32>(0.0));
  c = 0.18 * pow(max(c, vec3<f32>(1e-6)) / 0.18, vec3<f32>(u.grade.y));
  return c;
}

// 비네트: 가장자리로 갈수록 어둡게 (화면 비율을 따라 둥글게)
fn vignette(uv: vec2<f32>) -> f32 {
  let k = u.grade.w;
  if (k <= 0.0) { return 1.0; }
  let asp = u.rect.z / max(u.rect.w, 1.0);
  var q = (uv - vec2<f32>(0.5)) * 2.0;
  q.x = q.x * sqrt(asp);
  q.y = q.y / sqrt(asp);
  let r2 = dot(q, q) * 0.5;
  return 1.0 - k * smoothstep(0.2, 1.2, r2);
}

// src: HDR 장면, src2: 블룸 0단계, src3: 자동 노출(1×1)
// a: (블룸 세기, 노출 EV, 1이면 자동 노출, 톤매핑 번호), b: (보기 번호, 1이면 알파에 휘도, 1이면 classic(그대로 내기), -)
// texel.xy: 장면 1/크기. 출력 자리가 장면과 크기가 달라도 uv로 늘여 읽는다.
// ---- 렌즈 (자연현상 9단계) ----
fn lens_hash(p: vec2<f32>) -> f32 {
  // 정수로 섞는다: sin의 끝자리는 GPU마다 달라 같은 렌즈가 다른 모양이 된다
  let k = vec2<u32>(vec2<i32>(floor(p * 10.0 + 0.5)));
  var h = k.x * 374761393u + k.y * 668265263u;
  h = (h ^ (h >> 13u)) * 1274126177u;
  return f32((h ^ (h >> 16u)) >> 8u) / 16777216.0;
}

// 렌즈에 맺힌 빗방울: 칸마다 하나, 천천히 흘러내리고 사라졌다 다시 맺힌다. 돌려주는 것: xy 비틀림(uv), z 방울 덮임
fn lens_drops(uv: vec2<f32>, amount: f32, t: f32, aspect: f32) -> vec3<f32> {
  var off = vec2<f32>(0.0);
  var cover = 0.0;
  for (var layer = 0; layer < 2; layer = layer + 1) {
    let scale = 9.0 + f32(layer) * 7.0;
    let g = vec2<f32>(uv.x * aspect, uv.y) * scale;
    let cell = floor(g);
    let r = lens_hash(cell + f32(layer) * 17.0);
    if (r > amount) { continue; }
    let life = fract(t * (0.08 + 0.1 * r) + r * 7.0);
    let center = vec2<f32>(0.25 + 0.5 * lens_hash(cell + 3.1), 0.2 + 0.6 * life);  // 아래로 흐른다
    let d = g - cell - center;
    let rad = 0.18 + 0.15 * lens_hash(cell + 9.7);
    let q = length(d * vec2<f32>(1.0, 0.8)) / rad;
    if (q < 1.0) {
      let fade = smoothstep(1.0, 0.75, life) * smoothstep(0.0, 0.1, life);
      off = off + d / scale * (1.0 - q * q) * -1.6 * fade;
      cover = max(cover, (1.0 - q) * fade);
    }
  }
  return vec3<f32>(off.x / aspect, off.y, cover);
}

// 렌즈 먼지 무늬 (밝은 빛이 지날 때만 보인다)
fn lens_dirt_mask(uv: vec2<f32>) -> f32 {
  var m = 0.0;
  for (var i = 0; i < 3; i = i + 1) {
    let s = 5.0 + f32(i) * 6.0;
    let cell = floor(uv * s);
    let h = lens_hash(cell + f32(i) * 31.0);
    let c = vec2<f32>(0.3, 0.3) + 0.4 * vec2<f32>(lens_hash(cell + 1.7), lens_hash(cell + 5.3));
    let d = length(fract(uv * s) - c);
    m = m + smoothstep(0.28 * h, 0.0, d) * step(0.55, h);
  }
  return clamp(m, 0.0, 1.0);
}

// 조리개 다각형까지의 거리 (한가운데 0, 변에서 1). 날이 blades개, turn(rad)만큼 돌아 있다
fn aperture(p: vec2<f32>, blades: f32, turn: f32) -> f32 {
  let seg = 6.28318530718 / blades;
  let a = atan2(p.y, p.x + 1e-7) + turn;
  let k = a - seg * floor(a / seg + 0.5);
  // 변이 살짝 둥근 조리개: 다각형과 원을 섞는다
  return length(p) * mix(1.0, cos(k) / cos(seg * 0.5), 0.75);
}

// 해 렌즈 플레어: 해에서 화면 가운데를 지나는 줄에 놓인 조리개 모양 고스트들(렌즈 면 사이에서 되튄 빛)과 해 둘레 빛무리.
// 색마다 굴절이 달라 고스트 가장자리가 무지개로 갈린다
fn lens_flare(uv: vec2<f32>, sun: vec2<f32>, aspect: f32, blades: f32) -> vec3<f32> {
  var f = vec3<f32>(0.0);
  let to_c = vec2<f32>(0.5) - sun;
  var ks = array<f32, 9>(0.35, 0.55, 0.8, 1.2, 1.38, 1.6, 1.85, 2.15, 2.5);  // 줄 위 자리 (0 해, 1 화면 가운데, 2 맞은편)
  var rs = array<f32, 9>(0.018, 0.04, 0.025, 0.055, 0.02, 0.09, 0.035, 0.14, 0.06);
  var ws = array<f32, 9>(0.10, 0.045, 0.08, 0.035, 0.12, 0.028, 0.06, 0.022, 0.035);
  var cs = array<vec3<f32>, 9>(vec3<f32>(1.0, 0.75, 0.45), vec3<f32>(0.5, 0.9, 0.7), vec3<f32>(1.0, 0.55, 0.3),
                               vec3<f32>(0.45, 0.65, 1.0), vec3<f32>(0.6, 1.0, 0.6), vec3<f32>(0.8, 0.6, 1.0),
                               vec3<f32>(1.0, 0.7, 0.4), vec3<f32>(0.45, 0.75, 1.0), vec3<f32>(1.0, 0.5, 0.55));
  for (var i = 0; i < 9; i = i + 1) {
    let h = vec2<f32>(lens_hash(vec2<f32>(f32(i), 4.1)), lens_hash(vec2<f32>(f32(i), 7.7)));
    let p = (uv - sun - to_c * ks[i]) * vec2<f32>(aspect, 1.0) + (h - 0.5) * 0.012;  // 렌즈 축이 조금씩 어긋난다
    if (dot(p, p) > rs[i] * rs[i] * 3.0) { continue; }
    let soft = 0.15 + 0.6 * h.x;  // 초점이 맞지 않은 고스트일수록 가장자리가 풀린다
    let d = aperture(p, blades, 0.3) / (rs[i] * vec3<f32>(1.04, 1.0, 0.96));
    let body = 1.0 - smoothstep(vec3<f32>(1.0 - soft), vec3<f32>(1.0 + soft * 0.3), d);
    f = f + cs[i] * body * mix(vec3<f32>(1.0), 0.5 + 0.5 * smoothstep(vec3<f32>(0.4), vec3<f32>(0.95), d), 1.0 - soft) * ws[i] * 0.8;
  }
  // 빛무리는 옅게: 세면 해 원반의 가장자리가 묻혀 뿌연 덩어리로 보인다
  let ds = length((uv - sun) * vec2<f32>(aspect, 1.0));
  return f + vec3<f32>(1.0, 0.85, 0.7) * (0.12 * exp(-ds * 16.0) + 0.03 * exp(-ds * 3.0));
}

// 각도를 따라 도는 값 잡음 (한 바퀴에 cells칸, 이음매 없음)
fn ring_noise(a: f32, cells: f32, seed: f32) -> f32 {
  let x = a / 6.28318530718 * cells;
  let i = floor(x);
  let f = fract(x);
  let i0 = i - cells * floor(i / cells);
  let i1 = (i + 1.0) - cells * floor((i + 1.0) / cells);
  return mix(lens_hash(vec2<f32>(i0, seed)), lens_hash(vec2<f32>(i1, seed)), f * f * (3.0 - 2.0 * f));
}

// 스타버스트: 조리개 날에서 회절한 빛이 해에서 뻗는 갈래. 날이 짝수면 날 수만큼, 홀수면 두 배로 갈라진다.
// 진짜 렌즈는 날이 조금씩 어긋나고 유리에 흠집·먼지가 있어서, 갈래마다 방향·굵기·길이·밝기가 다르고
// 그 사이를 고르지 않은 잔빛살이 채운다(씨앗은 보기 좋은 갈래와 세기로 고른 것). 붉은빛이 더 멀리 휜다. radius는 해 원반 반지름 (화면 높이가 1)
fn lens_starburst(uv: vec2<f32>, sun: vec2<f32>, aspect: f32, blades: f32, radius: f32) -> vec3<f32> {
  let p = (uv - sun) * vec2<f32>(aspect, 1.0);
  let r = length(p);
  if (r > 0.6) { return vec3<f32>(0.0); }
  let out = max(r - radius * 0.8, 0.0);
  let red = vec3<f32>(1.0, 0.88, 0.74);
  let a = atan2(p.y, p.x + 1e-7) + 0.37;
  let n = blades * (1.0 + blades % 2.0);
  let seg = 6.28318530718 / n;
  let near = floor(a / seg + 0.5);
  var main = vec3<f32>(0.0);
  for (var k = -1; k <= 1; k = k + 1) {
    let id = near + f32(k);
    let ray = id - n * floor(id / n);
    let h = vec4<f32>(lens_hash(vec2<f32>(ray, 4898.2)), lens_hash(vec2<f32>(ray, 2233.3)), lens_hash(vec2<f32>(ray, 5098.9)), lens_hash(vec2<f32>(ray, 4726.0)));
    let off = a - seg * (id + (h.x - 0.5) * 0.5);
    if (cos(off) <= 0.0) { continue; }
    let reach = 0.035 + 0.04 * h.y * h.y;
    let width = (0.0025 + 0.05 * r + 0.12 * radius) * (0.5 + h.z);  // 끝으로 갈수록 번진다
    let x = r * sin(off) / width;
    main = main + (0.25 + 0.75 * h.w) * exp(-out / (reach * red)) / (1.0 + x * x * (1.0 + x * x));
  }
  // 잔빛살: 성긴 것과 고운 것을 곱해 뭉치고 성긴 데가 생긴다
  let clump = ring_noise(a, 11.0, 761.5);
  let fiber = ring_noise(a, 67.0, 974.2) * 0.6 + ring_noise(a, 173.0, 139.3) * 0.4;
  let hair = pow(fiber, 3.0) * (0.3 + 1.4 * clump * clump) * exp(-out / ((0.02 + 0.06 * clump * ring_noise(a, 37.0, 202.0)) * red));
  return main * 0.5 + hair * 0.8;
}

@fragment
fn fs_composite(in: VsOut) -> @location(0) vec4<f32> {
  var uv = uv_of(in.position);
  let lens0 = u.inv_view_proj[0];
  let lens1 = u.inv_view_proj[1];
  let lens2 = u.inv_view_proj[2];
  let lens3 = u.inv_view_proj[3];
  let aspect = max(lens2.w, 0.01);
  // 렌즈 빗방울: 방울 아래는 장면을 굴절해 비틀어 읽는다
  var drop_cover = 0.0;
  if (lens2.y > 0.001) {
    // 지붕 밑에서는 젖음(src4)이 줄어 방울이 성겨지다 사라진다
    let dr = lens_drops(uv, lens2.y * textureLoad(src4, vec2<i32>(0, 0), 0).r, lens2.z, aspect);
    uv = uv + dr.xy;
    drop_cover = dr.z;
  }
  var c = textureSampleLevel(src, lin, uv, 0.0).rgb;
  // 색수차: 가장자리로 갈수록 빨강·파랑을 반대로 민다
  if (lens2.x > 0.001) {
    let dir = (uv - 0.5) * lens2.x * 0.012;
    c.r = textureSampleLevel(src, lin, uv + dir, 0.0).r;
    c.b = textureSampleLevel(src, lin, uv - dir, 0.0).b;
  }
  var outc: vec3<f32>;
  if (u.b.z > 0.5) {
    // classic 경로: 예전 화면과 같게 선형 값을 그대로 낸다(톤매핑·sRGB 없음)
    outc = clamp(c, vec3<f32>(0.0), vec3<f32>(1.0));
  } else {
    let bl = textureSampleLevel(src2, lin, uv, 0.0).rgb;
    c = mix(c, bl, u.a.x);
    var ev = u.a.y;
    if (u.a.z > 0.5) {
      ev = ev + textureLoad(src3, vec2<i32>(0, 0), 0).r;
    }
    // 렌즈 먼지: 번진 빛(블룸)이 지나는 자리에 먼지 무늬가 뜬다
    if (lens1.w > 0.001) {
      // 노출 뒤 흰색을 넘는 번진 빛만 (낮 하늘·땅 같은 보통 밝기에는 안 뜬다)
      let over = max(lum(bl) * exp2(ev) - 3.0, 0.0);
      // 색만 받고 밝기는 노출 뒤 1로 누른다: 해처럼 아주 밝은 빛 둘레의 먼지가 해보다 도드라지지 않게
      let tint = bl / max(lum(bl) * exp2(ev), 1.0);
      c = c + tint * lens_dirt_mask(vec2<f32>(uv.x * aspect, uv.y)) * lens1.w * min(over, 4.0) * 0.06;
    }
    // 해 플레어·스타버스트: 해 원반 안 아홉 곳에서 아주 밝은지(가려지지 않았는지) 보고 그만큼 세게
    if (lens0.w + lens3.x > 0.001 && lens0.z > 0.5) {
      var vis = 0.0;
      for (var i = -1; i <= 1; i = i + 1) {
        for (var j = -1; j <= 1; j = j + 1) {
          let q = lens0.xy + vec2<f32>(f32(i) / aspect, f32(j)) * lens3.z * 0.6;
          if (all(q > vec2<f32>(0.0)) && all(q < vec2<f32>(1.0))) {
            let s = textureSampleLevel(src, lin, q, 0.0).rgb;
            vis = vis + smoothstep(1.5, 4.0, lum(s) * exp2(ev));  // 지는 해는 어두워 조금만 넘는다
          }
        }
      }
      vis = vis / 9.0;
      if (vis > 0.0) {
        var glare = vec3<f32>(0.0);
        if (lens0.w > 0.001) { glare = lens_flare(uv, lens0.xy, aspect, lens3.y) * lens0.w; }
        if (lens3.x > 0.001) { glare = glare + lens_starburst(uv, lens0.xy, aspect, lens3.y, lens3.z) * lens3.x; }
        c = c + glare * lens1.rgb * vis * exp2(-ev);
      }
    }
    // 렌즈 빗방울 가장자리를 살짝 밝게 (빛을 모은다)
    c = c * (1.0 + drop_cover * 0.06);
    let view = i32(u.b.x + 0.5);
    if (view == 1) {
      outc = linear_to_srgb(clamp(c, vec3<f32>(0.0), vec3<f32>(1.0)));
    } else if (view == 2) {
      outc = linear_to_srgb(tone_map(0, bl * exp2(ev)));
    } else if (view == 3) {
      outc = heat(clamp((log2(max(lum(c), 1e-4)) + ev + 6.0) / 12.0, 0.0, 1.0));
    } else {
      outc = linear_to_srgb(tone_map(i32(u.a.w + 0.5), color_grade(c * exp2(ev))));
      outc = outc * vignette(uv);
    }
  }
  var a = 1.0;
  if (u.b.y > 0.5) {
    a = dot(outc, vec3<f32>(0.299, 0.587, 0.114));
  }
  return vec4<f32>(outc, a);
}

// ---- FXAA ---- (src: 합친 그림, 알파에 휘도. texel.xy: 1/크기)
@fragment
fn fs_fxaa(in: VsOut) -> @location(0) vec4<f32> {
  let uv = uv_of(in.position);
  let t = u.texel.xy;
  let nw = textureSampleLevel(src, lin, uv + vec2<f32>(-1.0, -1.0) * t, 0.0).a;
  let ne = textureSampleLevel(src, lin, uv + vec2<f32>(1.0, -1.0) * t, 0.0).a;
  let sw = textureSampleLevel(src, lin, uv + vec2<f32>(-1.0, 1.0) * t, 0.0).a;
  let se = textureSampleLevel(src, lin, uv + vec2<f32>(1.0, 1.0) * t, 0.0).a;
  let mc = textureSampleLevel(src, lin, uv, 0.0);
  let m = mc.a;
  let lo = min(m, min(min(nw, ne), min(sw, se)));
  let hi = max(m, max(max(nw, ne), max(sw, se)));
  if (hi - lo < max(0.0312, hi * 0.125)) {
    return vec4<f32>(mc.rgb, 1.0);
  }
  var dir = vec2<f32>(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
  let reduce = max((nw + ne + sw + se) * 0.03125, 1.0 / 128.0);
  dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduce), vec2<f32>(-8.0), vec2<f32>(8.0)) * t;
  let a = 0.5 * (textureSampleLevel(src, lin, uv + dir * (1.0 / 3.0 - 0.5), 0.0).rgb
                 + textureSampleLevel(src, lin, uv + dir * (2.0 / 3.0 - 0.5), 0.0).rgb);
  let b = a * 0.5 + 0.25 * (textureSampleLevel(src, lin, uv - dir * 0.5, 0.0).rgb
                            + textureSampleLevel(src, lin, uv + dir * 0.5, 0.0).rgb);
  let lb = dot(b, vec3<f32>(0.299, 0.587, 0.114));
  if (lb < lo || lb > hi) {
    return vec4<f32>(a, 1.0);
  }
  return vec4<f32>(b, 1.0);
}

// ---- TAA ----
// src: 이번 프레임(흔들어 그린 HDR, 알파 거리), src2: 기록
// a: (기록 비중, 분산 상자 폭, 1이면 처음부터, -)

fn to_ycocg(c: vec3<f32>) -> vec3<f32> {
  return vec3<f32>(dot(c, vec3<f32>(0.25, 0.5, 0.25)), dot(c, vec3<f32>(0.5, 0.0, -0.5)), dot(c, vec3<f32>(-0.25, 0.5, -0.25)));
}

fn from_ycocg(c: vec3<f32>) -> vec3<f32> {
  return vec3<f32>(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

fn compress(c: vec3<f32>) -> vec3<f32> {
  return c / (1.0 + max(c.r, max(c.g, c.b)));
}

fn expand(c: vec3<f32>) -> vec3<f32> {
  return c / max(1.0 - max(c.r, max(c.g, c.b)), 1e-4);
}

fn sample_history(uv: vec2<f32>) -> vec3<f32> {
  let t = u.texel.xy;
  let p = uv / t;
  let tc = floor(p - 0.5) + 0.5;
  let f = p - tc;
  let w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
  let w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
  let w2 = f * (0.5 + f * (2.0 - 1.5 * f));
  let w3 = f * f * (-0.5 + 0.5 * f);
  let w12 = w1 + w2;
  let o12 = w2 / w12;
  let t0 = (tc - 1.0) * t;
  let t3 = (tc + 2.0) * t;
  let t12 = (tc + o12) * t;
  let c = textureSampleLevel(src2, lin, vec2<f32>(t12.x, t0.y), 0.0).rgb * (w12.x * w0.y)
        + textureSampleLevel(src2, lin, vec2<f32>(t0.x, t12.y), 0.0).rgb * (w0.x * w12.y)
        + textureSampleLevel(src2, lin, t12, 0.0).rgb * (w12.x * w12.y)
        + textureSampleLevel(src2, lin, vec2<f32>(t3.x, t12.y), 0.0).rgb * (w3.x * w12.y)
        + textureSampleLevel(src2, lin, vec2<f32>(t12.x, t3.y), 0.0).rgb * (w12.x * w3.y);
  let w = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
  return max(c / w, vec3<f32>(0.0));
}

fn ray_dir(ndc: vec2<f32>) -> vec3<f32> {
  let a = u.inv_view_proj * vec4<f32>(ndc, 1.0, 1.0);
  let b = u.inv_view_proj * vec4<f32>(ndc, 1e-4, 1.0);
  return normalize(b.xyz / b.w - a.xyz / a.w);
}

@fragment
fn fs_taa(in: VsOut) -> @location(0) vec4<f32> {
  let uv = uv_of(in.position);
  let t = u.texel.xy;
  // 이웃 3×3: 평균·분산(YCoCg, 눌린 값)과 가장 가까운 거리(물체 가장자리에서 앞 물체를 따른다)
  var m1 = vec3<f32>(0.0);
  var m2 = vec3<f32>(0.0);
  var center = vec3<f32>(0.0);
  var nearest = 1e9;
  var nearest_uv = uv;
  for (var y = -1; y <= 1; y = y + 1) {
    for (var x = -1; x <= 1; x = x + 1) {
      let q = uv + vec2<f32>(f32(x), f32(y)) * t;
      let s = textureSampleLevel(src, lin, q, 0.0);
      let c = to_ycocg(compress(max(s.rgb, vec3<f32>(0.0))));
      if (x == 0 && y == 0) {
        center = c;
      }
      m1 = m1 + c;
      m2 = m2 + c * c;
      if (s.a < nearest) {
        nearest = s.a;
        nearest_uv = q;
      }
    }
  }
  let alpha_out = textureSampleLevel(src, lin, uv, 0.0).a;
  if (u.a.z > 0.5) {
    return vec4<f32>(expand(from_ycocg(center)), alpha_out);
  }
  let mean = m1 / 9.0;
  let sigma = sqrt(max(m2 / 9.0 - mean * mean, vec3<f32>(0.0)));
  let lo = mean - u.a.y * sigma;
  let hi = mean + u.a.y * sigma;
  // 재투영: 가장 가까운 화소의 거리로 카메라 상대 자리를 만들고 지난 프레임 화면으로 내린다. 하늘은 방향만.
  let ndc = vec2<f32>(nearest_uv.x * 2.0 - 1.0, 1.0 - nearest_uv.y * 2.0) - u.texel.zw;
  let d = ray_dir(ndc);
  var prev: vec4<f32>;
  if (nearest >= SKY_DIST) {
    prev = u.prev_view_proj * vec4<f32>(d, 0.0);
  } else {
    prev = u.prev_view_proj * vec4<f32>(d * nearest, 1.0);
  }
  let pn = prev.xy / prev.w;
  let prev_uv = vec2<f32>(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5) + (uv - nearest_uv);
  if (prev.w <= 0.0 || any(prev_uv < vec2<f32>(0.0)) || any(prev_uv > vec2<f32>(1.0))) {
    return vec4<f32>(expand(from_ycocg(center)), alpha_out);
  }
  var h = to_ycocg(compress(sample_history(prev_uv)));
  let dir = h - mean;
  let ext = max((hi - lo) * 0.5, vec3<f32>(1e-5));
  let ab = abs(dir / ext);
  let s = max(ab.x, max(ab.y, ab.z));
  if (s > 1.0) {
    h = mean + dir / s;
  }
  let motion = length((prev_uv - uv) / t);
  let fb = mix(u.a.x, u.a.x * 0.75, clamp(motion / 8.0, 0.0, 1.0));
  return vec4<f32>(expand(from_ycocg(mix(center, h, fb))), alpha_out);
}

// 그대로 옮기기 (프로브 굽기 C4 186: 큐브 면 한 장을 아틀라스 칸에)
@fragment
fn fs_copy(in: VsOut) -> @location(0) vec4<f32> {
  return textureLoad(src, vec2<i32>(in.position.xy - u.rect.xy), 0);
}
