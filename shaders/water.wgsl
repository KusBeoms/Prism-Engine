// 물 (자연현상 7단계): 바다·호수·강·폭포의 수면과 물 밑 안개.
// 수면은 정점 버퍼 없이 정점 번호로 격자를 만든다 (바다: 카메라 둘레 동심 고리, 판 물: 노드 로컬 XZ 판).
// 곡선 강만 정점 버퍼(가운데 선을 따라 펼친 띠)를 쓴다.
// 정점은 Gerstner 파도 12개(gfx::water_waves, CPU water_height와 같은 식)로 옮기고, 조각 셰이더가
// 해빛에는 그림자 단계 지도와 구름 그림자를, 빗방울 고리에는 비 가림을 곱한다. 반사(화면 반사 + 하늘 지도), 굴절(지금 장면 복사본을 비틀어 읽기), 물 두께만큼 흡수·산란, 해 반짝임, 거품을 칠한다.
// 입력: binding(0) 유니폼 Body (물 하나, 아래), binding(1) 지금 장면 복사본 (RGBA16F, 알파 = 거리 m),
//       binding(2) 샘플러, binding(3) 환경 텍스처 (pbr.wgsl과 같은 팔면체 6단계 + SH 줄),
//       binding(4) 해 그림자 아틀라스, binding(5) 구름 그림자 지도, binding(6) 비 가림 깊이 지도, binding(7)·(12) FFT 바다 지도, binding(13) 물결 지도,
//       binding(8) 프레임 유니폼 WFrame (카메라·해·파도 묶음·그림자), 정점 번호.
//       곡선 강: location 0 자리(띠 원점 기준), 1 (가로 m, −길이 m, 가장자리까지 m), 2 흐름 반대쪽.
// 출력: location 0 색 (선형 HDR), 알파는 카메라까지 거리(m). 깊이를 쓴다 (reverse-Z).
// 진입점: vs_main·fs_main 수면, vs_strip·fs_main 곡선 강, vs_full·fs_under 물 밑 안개 (화면 전체, 장면 복사본을 물빛으로 덮는다).

struct Body {
  model: mat4x4<f32>,  // 판 물: 로컬 판(x·z −0.5..0.5) → 카메라 상대
  grid: vec4<f32>,     // x 종류(0 바다 1 호수 2 강 3 폭포), y 고리 수(바다)·가로 칸(0이면 곡선 강 띠), z 둘레 칸(바다)·세로 칸, w 물 번호
  ring: vec4<f32>,     // 바다: x 첫 고리 간격(m), y 고리마다 늘어나는 비, z 가장 먼 고리(m), w 수면 높이(카메라 상대). 곡선 강: x 격자 간격(m)
  color: vec4<f32>,    // rgb 깊은 물 색, w 보이는 깊이(m)
  look: vec4<f32>,     // x 거칠기, y 거품, z 흐름 빠르기(m/s), w 판 가장자리에서 파도를 줄이는 폭(m)
  flow: vec4<f32>,     // xy 판 크기(m), zw 잔물결 무늬 좌표 밀기 (1024 m로 접음, 흐름·바람으로 흐른다)
}

struct WFrame {
  view_proj: mat4x4<f32>,  // 카메라 상대 → 클립 (TAA 흔들림 포함)
  sun_dir: vec4<f32>,      // xyz 빛이 오는 쪽, w 화면 반사 걸음 수
  sun_color: vec4<f32>,    // rgb 해 휘도, w 시각(초, 접음)
  env: vec4<f32>,          // rgb 환경광 배율, w 빗방울 세기
  screen: vec4<f32>,       // xy 장면 크기(px), z 카메라가 바다 밑이면 1, w 카메라 깊이(m, 바다 밑일 때)
  eye: vec4<f32>,          // xy 눈 xz (1024 m로 접음), w 바람 (m/s)
  waves: array<vec4<f32>, 384>,  // 물 16개 × 파도 12개 × 2: (방향 xz, 파수, 진폭), (가로 밀림, 위상, 0, 0)
  shadow: vec4<f32>,       // y 그림자 단계 수(0 끔), z 그림자 세기, w 아틀라스 한 칸 크기(px)
  splits: vec4<f32>,       // 단계마다 끝 거리(m)
  texel: vec4<f32>,        // 단계마다 그림자 텍셀의 월드 크기(m)
  cascades: array<mat4x4<f32>, 4>,
  cloud0: vec4<f32>,       // 구름 그림자 (FrameLightBlock과 같다)
  cloud1: vec4<f32>,
  rain0: vec4<f32>,        // 비 가림 (FrameLightBlock과 같다)
  rain1: vec4<f32>,
  sea: vec4<f32>,              // FFT 바다: x 조각 한 변 칸 수 (0이면 바다도 Gerstner), y 접힘(1 − 야코비안)의 표준편차, z 흰 물마루가 되는 접힘(표준편차의 배)
  sea_tile: array<vec4<f32>, 3>, // 조각마다 xy 눈 자리(되풀이 길이로 접음), z 1/한 변, w 격자·화소가 이보다 성기면 빼는 파장(m)
  sea_slope: vec4<f32>,        // xyz 조각마다 기울기 제곱 평균
  ripple: vec4<f32>,           // 물결 격자: xy 첫 칸 모서리(카메라 상대 xz), z 1/한 변(m), w 칸 수 (0이면 물결 없음)
}

@group(0) @binding(0) var<uniform> u: Body;
@group(0) @binding(1) var scene_tex: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var env_map: texture_2d<f32>;
@group(0) @binding(4) var shadow_map: texture_2d<f32>;
@group(0) @binding(5) var cloud_map: texture_2d<f32>;
@group(0) @binding(6) var rain_map: texture_2d<f32>;
@group(0) @binding(7) var sea_move: texture_2d<f32>;    // FFT 바다 옮김 지도 (ocean_fft.wgsl)
@group(0) @binding(12) var sea_slopes: texture_2d<f32>;  // FFT 바다 기울기 지도
@group(0) @binding(13) var ripple_map: texture_2d<f32>;  // 배·사람이 만든 물결 (ripples.wgsl)
@group(0) @binding(8) var<uniform> wf: WFrame;

const PI: f32 = 3.14159265359;
const ENV_SIZE: f32 = 32.0;
const ENV_LEVELS: f32 = 6.0;
const WAVES: u32 = 12u;

struct VsOut {
  @builtin(position) position: vec4<f32>,
  @location(0) rel: vec3<f32>,   // 옮긴 수면 자리 (카메라 상대)
  @location(1) orig: vec2<f32>,  // 옮기기 전 xz (카메라 상대, 파도 위상)
  @location(2) nxy: vec2<f32>,   // 잔물결 무늬 좌표 (m)
  @location(3) edge: f32,        // 판 가장자리 파도 줄임 (0..1)
  @location(4) back: vec3<f32>,  // 곡선 강: 흐름 반대쪽 (무늬 좌표 y가 느는 쪽)
}

// ── 파도 ──
fn wave_fade(k: f32, spacing: f32) -> f32 {
  return smoothstep(spacing * 2.0, spacing * 4.0, 6.2831853 / k);
}

fn gerstner(xz: vec2<f32>, spacing: f32) -> vec3<f32> {
  var d = vec3<f32>(0.0);
  let base = u32(u.grid.w) * WAVES * 2u;
  for (var i = 0u; i < WAVES; i = i + 1u) {
    let a = wf.waves[base + i * 2u];
    let b = wf.waves[base + i * 2u + 1u];
    if (a.w <= 0.0) { continue; }
    let f = wave_fade(a.z, spacing);
    let th = a.z * dot(a.xy, xz) + b.y;
    let c = cos(th);
    d.x = d.x + b.x * a.w * a.x * c * f;
    d.z = d.z + b.x * a.w * a.y * c * f;
    d.y = d.y + a.w * sin(th) * f;
  }
  return d;
}

// 파도 법선 기울기와 접힘(야코비안): xyz 법선 조각(−Σ…, 1 − Σ…, −Σ…), w 야코비안
fn gerstner_normal(xz: vec2<f32>, spacing: f32) -> vec4<f32> {
  var sx = 0.0;
  var sy = 0.0;
  var sz = 0.0;
  var jxx = 1.0;
  var jzz = 1.0;
  var jxz = 0.0;
  let base = u32(u.grid.w) * WAVES * 2u;
  for (var i = 0u; i < WAVES; i = i + 1u) {
    let a = wf.waves[base + i * 2u];
    let b = wf.waves[base + i * 2u + 1u];
    if (a.w <= 0.0) { continue; }
    let f = wave_fade(a.z, spacing);
    let th = a.z * dot(a.xy, xz) + b.y;
    let wa = a.z * a.w * f;
    let c = cos(th);
    let s = sin(th);
    sx = sx + a.x * wa * c;
    sz = sz + a.y * wa * c;
    sy = sy + b.x * wa * s;
    jxx = jxx - b.x * wa * a.x * a.x * s;
    jzz = jzz - b.x * wa * a.y * a.y * s;
    jxz = jxz - b.x * wa * a.x * a.y * s;
  }
  return vec4<f32>(-sx, 1.0 - sy, -sz, jxx * jzz - jxz * jxz);
}

// ── FFT 바다 (ocean_fft.wgsl이 채운 지도: 조각 셋이 옆으로, 둘레 한 칸 겹침) ──
fn sea_fade(c: u32, spacing: f32) -> f32 {
  return 1.0 - smoothstep(0.25, 0.75, spacing / wf.sea_tile[c].w);
}

// 조각 c의 텍셀 자리 (텍셀 단위, 0.5가 첫 텍셀 가운데)
fn sea_texel(c: u32, xz: vec2<f32>) -> vec2<f32> {
  let t = wf.sea_tile[c];
  return fract((xz + t.xy) * t.z) * wf.sea.x + vec2<f32>(1.5 + f32(c) * (wf.sea.x + 2.0), 1.5);
}

fn sea_disp(xz: vec2<f32>, spacing: f32) -> vec3<f32> {
  var d = vec3<f32>(0.0);
  for (var c = 0u; c < 3u; c = c + 1u) {
    let f = sea_fade(c, spacing);
    if (f <= 0.0) { continue; }
    let p = sea_texel(c, xz) - 0.5;
    let i = vec2<i32>(floor(p));
    let w = fract(p);
    let a = mix(textureLoad(sea_move, i, 0).xyz, textureLoad(sea_move, i + vec2<i32>(1, 0), 0).xyz, w.x);
    let b = mix(textureLoad(sea_move, i + vec2<i32>(0, 1), 0).xyz, textureLoad(sea_move, i + vec2<i32>(1, 1), 0).xyz, w.x);
    d = d + mix(a, b, w.y) * f;
  }
  return d;
}

// gerstner_normal과 같은 뜻. spread에 화소보다 잘아서 뺀 기울기의 제곱 평균을 넣는다
fn sea_normal(xz: vec2<f32>, spacing: f32, spread: ptr<function, f32>) -> vec4<f32> {
  var s = vec4<f32>(0.0);
  var jxz = 0.0;
  let size = vec2<f32>(textureDimensions(sea_slopes));
  for (var c = 0u; c < 3u; c = c + 1u) {
    let f = sea_fade(c, spacing);
    *spread = *spread + wf.sea_slope[c] * (1.0 - f * f);
    if (f <= 0.0) { continue; }
    let uv = sea_texel(c, xz) / size;
    s = s + textureSampleLevel(sea_slopes, lin, uv, 0.0) * f;
    jxz = jxz + textureSampleLevel(sea_move, lin, uv, 0.0).w * f;
  }
  let jx = 1.0 + s.z;
  let jz = 1.0 + s.w;
  let j = jx * jz - jxz * jxz;
  return vec4<f32>(s.y * jxz - jz * s.x, max(j, 0.05), s.x * jxz - jx * s.y, j);
}

// ── 물결 (배·사람이 지나며 만든 것): x 높이, yz 기울기, w 거품 ──
fn ripple_uv(xz: vec2<f32>) -> vec2<f32> { return (xz - wf.ripple.xy) * wf.ripple.z; }

fn ripple_height(xz: vec2<f32>, spacing: f32) -> f32 {
  let uv = ripple_uv(xz);
  if (wf.ripple.w < 1.0 || any(uv <= vec2<f32>(0.0)) || any(uv >= vec2<f32>(1.0))) { return 0.0; }
  let p = uv * wf.ripple.w - 0.5;
  let i = vec2<i32>(floor(p));
  let w = fract(p);
  let a = mix(textureLoad(ripple_map, max(i, vec2<i32>(0)), 0).x, textureLoad(ripple_map, max(i + vec2<i32>(1, 0), vec2<i32>(0)), 0).x, w.x);
  let b = mix(textureLoad(ripple_map, max(i + vec2<i32>(0, 1), vec2<i32>(0)), 0).x, textureLoad(ripple_map, max(i + vec2<i32>(1, 1), vec2<i32>(0)), 0).x, w.x);
  return mix(a, b, w.y) * (1.0 - smoothstep(0.7, 2.0, spacing));  // 성긴 수면 격자는 기울기만 쓴다
}

fn ripple_at(xz: vec2<f32>) -> vec4<f32> {
  let uv = ripple_uv(xz);
  if (wf.ripple.w < 1.0 || any(uv <= vec2<f32>(0.0)) || any(uv >= vec2<f32>(1.0))) { return vec4<f32>(0.0); }
  return textureSampleLevel(ripple_map, lin, uv, 0.0);
}

fn corner(c: u32) -> vec2<u32> {
  // 두 세모: (0,0) (1,0) (0,1) / (0,1) (1,0) (1,1)
  switch c {
    case 0u: { return vec2<u32>(0u, 0u); }
    case 1u: { return vec2<u32>(1u, 0u); }
    case 2u: { return vec2<u32>(0u, 1u); }
    case 3u: { return vec2<u32>(0u, 1u); }
    case 4u: { return vec2<u32>(1u, 0u); }
    default: { return vec2<u32>(1u, 1u); }
  }
}

@vertex
fn vs_main(@builtin(vertex_index) vi: u32) -> VsOut {
  var out: VsOut;
  let kind = u32(u.grid.x + 0.5);
  let q = vi / 6u;
  let cc = corner(vi % 6u);
  var rel: vec3<f32>;
  var spacing: f32;
  var edge = 1.0;
  if (kind == 0u) {
    let rings = u32(u.grid.y);
    let segs = u32(u.grid.z);
    let ri = q / segs + cc.y;
    let sj = (q % segs) + cc.x;
    let g = u.ring.y;
    var r = u.ring.x * (pow(g, f32(ri)) - 1.0) / (g - 1.0);
    if (ri >= rings) { r = u.ring.z; }
    let ang = f32(sj) / f32(segs) * 6.2831853;
    rel = vec3<f32>(cos(ang) * r, u.ring.w, sin(ang) * r);
    spacing = max(u.ring.x, r * (g - 1.0));
    out.nxy = rel.xz + u.flow.zw;
  } else {
    let nx = u32(u.grid.y);
    let nz = u32(u.grid.z);
    let cx = (q % nx) + cc.x;
    let cz = (q / nx) + cc.y;
    let lp = vec2<f32>(f32(cx) / f32(nx) - 0.5, f32(cz) / f32(nz) - 0.5);
    rel = (u.model * vec4<f32>(lp.x, 0.0, lp.y, 1.0)).xyz;
    spacing = max(u.flow.x / f32(nx), u.flow.y / f32(nz));
    let e = min((0.5 - abs(lp.x)) * u.flow.x, (0.5 - abs(lp.y)) * u.flow.y);
    edge = smoothstep(0.0, max(u.look.w, 1e-3), e);
    out.nxy = lp * u.flow.xy + u.flow.zw;
  }
  out.orig = rel.xz;
  if (kind == 0u && wf.sea.x > 0.0) {
    out.rel = rel + sea_disp(rel.xz, spacing);
  } else {
    out.rel = rel + gerstner(rel.xz, spacing) * edge;
  }
  if (kind != 3u) { out.rel.y = out.rel.y + ripple_height(out.rel.xz, spacing) * edge; }
  out.edge = edge;
  out.back = vec3<f32>(0.0, 0.0, 1.0);
  out.position = wf.view_proj * vec4<f32>(out.rel, 1.0);
  return out;
}

struct StripIn {
  @location(0) pos: vec3<f32>,
  @location(1) coord: vec3<f32>,
  @location(2) back: vec3<f32>,
}

// 곡선 강: 띠 격자를 그대로 쓰고 파도만 더한다
@vertex
fn vs_strip(in: StripIn) -> VsOut {
  var out: VsOut;
  let rel = in.pos + u.model[3].xyz;
  out.edge = smoothstep(0.0, max(u.look.w, 1e-3), in.coord.z);
  out.orig = rel.xz;
  out.rel = rel + gerstner(rel.xz, u.ring.x) * out.edge;
  out.rel.y = out.rel.y + ripple_height(out.rel.xz, u.ring.x) * out.edge;
  out.nxy = in.coord.xy + u.flow.zw;
  out.back = in.back;
  out.position = wf.view_proj * vec4<f32>(out.rel, 1.0);
  return out;
}

// ── 잔물결·거품 무늬 (pbr.wgsl의 값 잡음과 같은 식, 256 칸마다 되풀이) ──
fn w_hash(c: vec2<f32>) -> f32 {
  let p = c - 256.0 * floor(c / 256.0);
  let q = fract(vec3<f32>(p.xyx) * 0.1031);
  let r = q + dot(q, q.yzx + 33.33);
  return fract((r.x + r.y) * r.z);
}

fn w_noise(p: vec2<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  return mix(mix(w_hash(i), w_hash(i + vec2<f32>(1.0, 0.0)), w.x),
             mix(w_hash(i + vec2<f32>(0.0, 1.0)), w_hash(i + vec2<f32>(1.0, 1.0)), w.x), w.y);
}

fn w_grad(p: vec2<f32>) -> vec2<f32> {
  let e = 0.15;
  return vec2<f32>(w_noise(p + vec2<f32>(e, 0.0)) - w_noise(p - vec2<f32>(e, 0.0)),
                   w_noise(p + vec2<f32>(0.0, e)) - w_noise(p - vec2<f32>(0.0, e))) / (2.0 * e);
}

// 잔물결 기울기 (무늬 좌표 m, 화소 하나의 크기 m). 화소보다 잘은 겹은 줄인다
fn ripples(p: vec2<f32>, fp: f32) -> vec2<f32> {
  var g = vec2<f32>(0.0);
  let t = wf.sun_color.w;
  let f0 = 0.25;
  g = g + w_grad(p * f0) * f0 * 0.5 * (1.0 - smoothstep(1.0, 3.0, fp * f0 * 4.0));
  g = g + w_grad(p * 1.0 + vec2<f32>(t * 0.13, -t * 0.07)) * 0.14 * (1.0 - smoothstep(1.0, 3.0, fp * 4.0));
  g = g + w_grad(p * 3.0 + vec2<f32>(-t * 0.31, t * 0.23)) * 0.11 * (1.0 - smoothstep(1.0, 3.0, fp * 12.0));
  return g;
}

// 빗방울 고리 (pbr.wgsl의 wet_ripple과 같은 식)
fn rain_ring(xz: vec2<f32>, t: f32) -> vec2<f32> {
  let cell = floor(xz / 0.4);
  let local = xz / 0.4 - cell;
  let h = w_hash(cell + vec2<f32>(3.0, 7.0));
  let center = vec2<f32>(w_hash(cell + vec2<f32>(11.0, 2.0)), w_hash(cell + vec2<f32>(5.0, 13.0))) * 0.6 + 0.2;
  let phase = fract(t * 1.3 + h);
  let d = local - center;
  let dl = max(length(d), 1e-4);
  let x = dl - phase * 0.45;
  let ring = sin(x * 50.0) * exp(-x * x * 300.0) * (1.0 - phase);
  return d / dl * ring;
}

// ── 빛 (pbr.wgsl과 같은 환경 지도) ──
fn oct_encode(dir: vec3<f32>) -> vec2<f32> {
  let d = dir / (abs(dir.x) + abs(dir.y) + abs(dir.z));
  var p = d.xz;
  if (d.y < 0.0) {
    p = (1.0 - abs(p.yx)) * vec2<f32>(select(-1.0, 1.0, p.x >= 0.0), select(-1.0, 1.0, p.y >= 0.0));
  }
  return p * 0.5 + 0.5;
}

fn env_tile(uv: vec2<f32>, lv: f32) -> vec3<f32> {
  let t = clamp(uv * ENV_SIZE, vec2<f32>(0.5), vec2<f32>(ENV_SIZE - 0.5));
  let height = ENV_SIZE * ENV_LEVELS + 1.0;
  return textureSampleLevel(env_map, lin, vec2<f32>(t.x / ENV_SIZE, (t.y + lv * ENV_SIZE) / height), 0.0).rgb;
}

fn env_radiance(d: vec3<f32>, roughness: f32) -> vec3<f32> {
  let uv = oct_encode(d);
  let lod = clamp(roughness, 0.0, 1.0) * (ENV_LEVELS - 1.0);
  let l0 = floor(lod);
  return mix(env_tile(uv, l0), env_tile(uv, min(l0 + 1.0, ENV_LEVELS - 1.0)), lod - l0);
}

fn sky_up() -> vec3<f32> {
  // 위를 보는 면의 조도 SH (0, 1, 0)
  let r = i32(ENV_SIZE * ENV_LEVELS);
  return textureLoad(env_map, vec2<i32>(0, r), 0).rgb * 0.282095 + textureLoad(env_map, vec2<i32>(1, r), 0).rgb * 0.488603
    + textureLoad(env_map, vec2<i32>(6, r), 0).rgb * (-0.315392) + textureLoad(env_map, vec2<i32>(8, r), 0).rgb * (-0.546274);
}

// ── 해 그림자·구름 그림자·비 가림 (pbr.wgsl과 같은 지도와 식) ──
fn shadow_depth(c: vec2<i32>) -> f32 {
  let e = textureLoad(shadow_map, c, 0);
  return e.r + e.g / 1024.0;
}

fn sun_shadow(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>) -> f32 {
  let count = min(u32(wf.shadow.y + 0.5), 4u);
  if (count == 0u) { return 1.0; }
  let dist = length(p);
  var ci = 4u;
  for (var c = 0u; c < count; c = c + 1u) {
    if (ci == 4u && dist < wf.splits[c]) { ci = c; }
  }
  if (ci == 4u) { return 1.0; }
  // 법선 쪽으로 밀어 스스로 드리우는 그림자(여드름)를 막는다. 비스듬한 면일수록 더 민다.
  let NoL = clamp(dot(n, l), 0.0, 1.0);
  let q = p + n * wf.texel[ci] * (1.0 + 2.0 * (1.0 - NoL)) + l * wf.texel[ci];
  let s = wf.cascades[ci] * vec4<f32>(q, 1.0);
  let tile = wf.shadow.w;
  let lo = vec2<f32>(f32(ci % 2u), f32(ci / 2u)) * tile;
  let hi = lo + vec2<f32>(tile - 1.0);
  var lit = 0.0;
  for (var dy = -1; dy <= 1; dy = dy + 1) {
    for (var dx = -1; dx <= 1; dx = dx + 1) {
      let t = clamp(floor(s.xy) + vec2<f32>(f32(dx), f32(dy)), lo, hi);
      lit += select(0.0, 1.0, s.z + 2e-5 >= shadow_depth(vec2<i32>(t)));
    }
  }
  lit = lit / 9.0;
  let end = wf.splits[count - 1u];
  let fade = clamp((end - dist) / max(end * 0.1, 1e-3), 0.0, 1.0);
  return mix(1.0, lit, wf.shadow.z * fade);
}

fn cloud_sun(p: vec3<f32>) -> f32 {
  if (wf.cloud0.z <= 0.0) { return 1.0; }
  let uv = (p.xz - wf.cloud0.xy * p.y + wf.cloud1.xy) * wf.cloud0.z + 0.5;
  if (any(uv <= vec2<f32>(0.0)) || any(uv >= vec2<f32>(1.0))) { return 1.0; }
  let s = textureSampleLevel(cloud_map, lin, uv, 0.0).r;
  return mix(s, wf.cloud0.w, clamp((p.y - wf.cloud1.z) * wf.cloud1.w, 0.0, 1.0));
}

fn rain_open(rel: vec3<f32>, n: vec3<f32>) -> f32 {
  if (wf.rain0.z <= 0.0) { return 1.0; }
  let p = rel + n * 0.25;  // 벽은 처마 끝에서 떨어져 읽는다
  let uv = (p.xz - wf.rain0.xy * p.y + wf.rain1.xy) * wf.rain0.z + 0.5;
  let edge = max(abs(uv.x - 0.5), abs(uv.y - 0.5));
  if (edge >= 0.49) { return 1.0; }
  let size = vec2<f32>(textureDimensions(rain_map));
  let z = (p.y - wf.rain1.z) / wf.rain0.w;
  let c = uv * size - 0.5;
  let c0 = floor(c);
  let f = c - c0;
  var open = 0.0;
  // 3×3칸 넓이의 부드러운 경계: 4×4칸을 읽어 양 끝 칸은 걸친 만큼만 센다
  for (var y = -1; y <= 2; y = y + 1) {
    let wy = select(select(1.0, f.y, y == 2), 1.0 - f.y, y == -1);
    for (var x = -1; x <= 2; x = x + 1) {
      let wx = select(select(1.0, f.x, x == 2), 1.0 - f.x, x == -1);
      let e = textureLoad(rain_map, vec2<i32>(c0) + vec2<i32>(x, y), 0);
      open += select(0.0, wx * wy / 9.0, z >= e.r + e.g / 1024.0);
    }
  }
  return mix(open, 1.0, smoothstep(0.42, 0.49, edge));
}

// 수면에 닿는 해빛 비율: 건물·지형 그림자 × 구름 그림자
fn sun_open(p: vec3<f32>, up: vec3<f32>, l: vec3<f32>) -> f32 {
  return sun_shadow(p, up, l) * cloud_sun(p);
}

fn d_ggx(NoH: f32, a: f32) -> f32 {
  let a2 = a * a;
  let f = (NoH * a2 - NoH) * NoH + 1.0;
  return a2 / (PI * f * f);
}

// 1 m에 줄어드는 정도 (보이는 깊이에서 5%): 물 색에서 먼 빛깔일수록 더 빨리 준다
fn sigma_of() -> vec3<f32> {
  let base = 3.0 / max(u.color.w, 0.2);
  let lum = dot(u.color.rgb, vec3<f32>(0.2126, 0.7152, 0.0722));
  return base * (vec3<f32>(1.25) - u.color.rgb) / max(1.25 - lum, 0.05);
}

// 물 안에서 흩어져 나오는 빛 (깊은 물 색 × 하늘빛·해빛, open은 닿는 해빛 비율)
fn scatter_light(depth: f32, open: f32) -> vec3<f32> {
  let l = normalize(wf.sun_dir.xyz);
  let light = max(sky_up(), vec3<f32>(0.0)) * wf.env.rgb + wf.sun_color.rgb * max(l.y, 0.0) * 0.5 * open;
  return u.color.rgb * light / PI * exp(-max(depth, 0.0) * 0.06);
}

fn scene_at(px: vec2<f32>) -> vec4<f32> {
  let size = wf.screen.xy;
  return textureLoad(scene_tex, clamp(vec2<i32>(px), vec2<i32>(0), vec2<i32>(size) - 1), 0);
}

// 화면 반사: 지금 장면 복사본 위를 반사 광선으로 걷는다 (pbr.wgsl ssr_trace의 지금 프레임 판)
fn ssr(p: vec3<f32>, r: vec3<f32>, frag: vec2<f32>) -> vec4<f32> {
  let steps = i32(wf.sun_dir.w);
  if (steps <= 0) { return vec4<f32>(0.0); }
  let size = wf.screen.xy;
  let dist0 = length(p);
  let jit = fract(52.9829189 * fract(dot(frag, vec2<f32>(0.06711056, 0.00583715))));
  var t = (0.1 + dist0 * 0.004) * (0.5 + jit);
  var prev_t = 0.0;
  for (var i = 0; i < 48; i = i + 1) {
    if (i >= steps) { break; }
    let q = p + r * t;
    let c = wf.view_proj * vec4<f32>(q, 1.0);
    if (c.w <= 1e-4) { break; }
    let uv = vec2<f32>(c.x / c.w * 0.5 + 0.5, 0.5 - c.y / c.w * 0.5);
    if (any(uv < vec2<f32>(0.0)) || any(uv > vec2<f32>(1.0))) { break; }
    let s = scene_at(uv * size);
    let qd = length(q);
    let thick = (t - prev_t) * 1.5 + 0.1 + qd * 0.004;
    if (s.a < 59000.0 && qd > s.a && qd - s.a < thick) {
      let edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));
      let w = smoothstep(0.0, 0.08, edge) * (1.0 - smoothstep(0.7, 1.0, f32(i) / f32(max(steps, 1))));
      return vec4<f32>(s.rgb, w);
    }
    prev_t = t;
    t = t * 1.2 + 0.08;
  }
  return vec4<f32>(0.0);
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let kind = u32(u.grid.x + 0.5);
  let dist = length(in.rel);
  let v = -in.rel / max(dist, 1e-4);
  let l = normalize(wf.sun_dir.xyz);
  // 판의 위 쪽과 가로·세로 축
  var up = vec3<f32>(0.0, 1.0, 0.0);
  var ax = vec3<f32>(1.0, 0.0, 0.0);
  var az = vec3<f32>(0.0, 0.0, 1.0);
  if (kind != 0u && u.grid.y < 0.5) {
    az = normalize(in.back);
    ax = normalize(cross(vec3<f32>(0.0, 1.0, 0.0), az));
    up = cross(az, ax);
  } else if (kind != 0u) {
    ax = normalize(u.model[0].xyz);
    up = normalize(u.model[1].xyz);
    az = normalize(u.model[2].xyz);
  }
  let open = sun_open(in.rel, up, l);
  // 법선: 파도 + 잔물결 (+ 빗방울)
  let fp = max(length(fwidth(in.orig)), 1e-3);
  var spread = 0.0;
  var gn: vec4<f32>;
  if (kind == 0u && wf.sea.x > 0.0) {
    gn = sea_normal(in.orig, fp, &spread);
  } else {
    gn = gerstner_normal(in.orig, fp);
  }
  let calm = in.edge;
  var g = ripples(in.nxy, fp) * mix(0.35, 1.0, clamp(u.look.z / 3.0, 0.0, 1.0));
  if (wf.env.w > 0.001 && kind != 3u) {
    g = g + rain_ring(in.nxy, wf.sun_color.w) * 0.6 * wf.env.w * rain_open(in.rel, up) * (1.0 - smoothstep(10.0, 40.0, dist));
  }
  var wake = vec4<f32>(0.0);
  if (kind != 3u) { wake = ripple_at(in.rel.xz) * calm; }
  var n = normalize(up * mix(1.0, gn.y, calm) + vec3<f32>(gn.x, 0.0, gn.z) * calm - ax * g.x - az * g.y - vec3<f32>(wake.y, 0.0, wake.z));
  let below = dot(v, up) < 0.0;
  if (below) { n = -n; }
  let sigma = sigma_of();
  let px = in.position.xy;

  if (below) {
    // 밑에서 본 수면: 굴절 창(스넬 창) 안으로는 물 위 장면, 밖은 물 안에서 튕긴 빛
    let rr = refract(-v, n, 1.33);
    var col = scatter_light(wf.screen.w, open);
    if (dot(rr, rr) > 1e-4) {
      let s = scene_at(px + n.xz * 30.0);
      let ft = 0.02 + 0.98 * pow(1.0 - max(dot(n, v), 0.0), 5.0);
      col = mix(s.rgb, col, ft);
    }
    let tr = exp(-sigma * dist);
    return vec4<f32>(col * tr + scatter_light(wf.screen.w, open) * (vec3<f32>(1.0) - tr), dist);
  }

  let NoV = max(dot(n, v), 1e-3);
  let fres = 0.02 + 0.98 * pow(1.0 - NoV, 5.0);
  // 화소보다 잔 물결은 거칠기로 넘긴다 (멀리서 해 길이 넓게 번진다)
  let rough0 = clamp(u.look.x + fp * 0.002, 0.01, 0.5);
  let rough = clamp(sqrt(sqrt(rough0 * rough0 * rough0 * rough0 + spread * 0.5)), 0.01, 0.5);
  // 반사
  var r = reflect(-v, n);
  if (kind != 3u) { r.y = max(r.y, 0.01); }
  var refl = env_radiance(r, min(rough, rough0 + 0.08) * 2.0) * wf.env.rgb;
  let sr = ssr(in.rel, r, px);
  refl = mix(refl, sr.rgb, sr.a);
  // 해 반짝임 (GGX, 높이 상관 V는 매끈한 면에서 1/4 NoL NoV로 줄인다)
  var spec = vec3<f32>(0.0);
  let NoL = dot(n, l);
  if (NoL > 0.0) {
    let h = normalize(l + v);
    let a = rough * rough;
    let fh = 0.02 + 0.98 * pow(1.0 - max(dot(v, h), 0.0), 5.0);
    spec = wf.sun_color.rgb * d_ggx(max(dot(n, h), 0.0), a) * fh / (4.0 * NoV) * open;
  }
  // 굴절: 물 두께가 있으면 법선만큼 비틀어 물 밑을 읽는다 (앞에 있는 것은 비틀지 않은 자리로)
  let s0 = scene_at(px);
  var s1 = scene_at(px + (n.xz - up.xz) * 60.0 * smoothstep(0.0, 2.0, s0.a - dist) * min(1.0, 20.0 / dist));
  if (s1.a < dist) { s1 = s0; }
  var thick = max(s1.a - dist, 0.0);
  if (s1.a > 59000.0) { thick = 1e4; }
  let tr = exp(-sigma * thick);
  let body = s1.rgb * tr + scatter_light(0.0, open) * (vec3<f32>(1.0) - tr);
  // 거품: 파도 꼭대기(접힘), 얕은 곳(물가·물체 둘레), 흐름
  let fnoise = w_noise(in.nxy * 1.7) * 0.6 + w_noise(in.nxy * 5.3) * 0.4;
  // 흰 물마루는 바람이 4 m/s를 넘어야 생긴다 (보퍼트 3)
  var foam = smoothstep(0.85, 0.35, gn.w) * calm * smoothstep(4.0, 9.0, wf.eye.w);
  if (kind == 0u && wf.sea.x > 0.0) {
    foam = smoothstep(wf.sea.z - 0.3, wf.sea.z + 0.5, (1.0 - gn.w) / max(wf.sea.y, 1e-3)) * calm;
  }
  foam = foam + (1.0 - smoothstep(0.0, 0.7, thick)) * 0.9;
  if (kind >= 2u) {
    // 흐름 거품: 흐름 쪽으로 늘인 무늬 두 겹 (굵은 덩어리 + 가는 물살)
    let streak = w_noise(in.nxy * vec2<f32>(0.6, 0.2)) * 0.6 + w_noise(in.nxy * vec2<f32>(2.6, 0.45)) * 0.4;
    foam = foam + smoothstep(0.5, 0.85, streak) * clamp(u.look.z / 4.0, 0.0, 1.0);
  }
  foam = clamp(foam * u.look.y * (0.4 + fnoise), 0.0, 1.0) * (1.0 - smoothstep(200.0, 800.0, dist));
  foam = max(foam, smoothstep(0.25, 0.8, wake.w * (0.15 + 1.2 * fnoise)) * 0.85);
  let foam_col = vec3<f32>(0.85) * (max(sky_up(), vec3<f32>(0.0)) * wf.env.rgb + wf.sun_color.rgb * max(NoL, 0.0) * open) / PI;
  let water = body * (1.0 - fres) + refl * fres + spec;
  return vec4<f32>(mix(water, foam_col, foam), dist);
}

// ── 물 밑 안개: 카메라가 바다 밑이면 장면 복사본을 물빛으로 덮는다 (거리만큼 흡수·산란) ──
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
fn fs_under(in: FullOut) -> @location(0) vec4<f32> {
  let s = scene_at(in.position.xy);
  let d = min(s.a, 4000.0);
  let tr = exp(-sigma_of() * d);
  return vec4<f32>(s.rgb * tr + scatter_light(wf.screen.w, 1.0) * (vec3<f32>(1.0) - tr), s.a);
}
