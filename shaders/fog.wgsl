// 안개와 공기 원근 (C4a 219·218): HDR 장면(알파 = 눈에서 거리 m)을 읽어 안개를 섞은 새 HDR 그림을 낸다. 알파(거리)는 그대로 둔다.
//   공기 원근(물리 하늘일 때): 땅 가까운 공기의 소광 × 배율로 줄이고 그 방향 하늘빛(LUT × 해 조도)을 섞는다. 하늘 화소는 건너뛴다.
//   거리 안개: σd × max(0, 거리 - 시작)
//   높이 안개: 밀도 σh·exp(-(y - 기준)/H)를 시선을 따라 적분한 닫힌 식
//     τ = σh·exp(-(눈 y - 기준)/H)·H·(1 - exp(-dy·거리/H))/dy   (dy ≈ 0이면 σh·exp(..)·거리)
//   안개 빛 = 안개 색 × (해빛 × HG(g) + 하늘빛 평균). 가림 = min(1 - exp(-τ), 최대)
//   하늘 화소(거리 ≥ 59000)는 거리 a4.w(m)로 친다.
// 볼륨 안개 (자연현상 4단계, vol.x = 1): 시선을 따라 걸으며 걸음마다 밀도(거리·높이 안개 × 바람에 흐르는 덩어리 잡음)와
//   해 그림자 지도(가장 넓은 칸까지)를 읽어 빛줄기를 만들고, 앞쪽 광원(점·스포트·면광)이 안개에 남기는 빛을 더한다.
//   걸음 거리(vol.z) 뒤는 위의 닫힌 식으로 이어 붙이고, 구름 그림자가 있으면 해빛 비율만 먼 곳까지 걸어 구름 사이 빛줄기를 만든다. 걸음 시작을 화소·프레임마다 흔들어 TAA가 고르게 편다.
// 입력: binding(0) 유니폼(240바이트), binding(1) HDR 장면, binding(2) 쌍선형, binding(3) 하늘 보기 LUT,
//       binding(4) 그림자 아틀라스 (해 단계 + 점·스포트·면광 칸, r + g/1024 = 깊이), binding(5) 구름 그림자 지도,
//       binding(8) 프레임 유니폼 (scene::FrameLightBlock 앞부분: 그림자 단계·광원).

struct Fog {
  inv_view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기)의 역
  rect: vec4<f32>,             // 그리는 자리(픽셀)
  sun_dir: vec4<f32>,          // xyz 해(달) 쪽, w HG g
  sun_color: vec4<f32>,        // rgb 해(달) 직사광, w 가장 짙은 가림
  ambient: vec4<f32>,          // rgb 하늘빛 평균 휘도, w 거리 안개 시작(m)
  albedo: vec4<f32>,           // rgb 안개 색, w 안개 켜짐(1)
  dens: vec4<f32>,             // x 거리 소광(1/m), y 높이 소광(1/m), z 눈 높이 - 기준 높이(m), w H(m)
  aerial: vec4<f32>,           // rgb 공기 소광 × 배율(1/m), w 켜짐(1)
  atmo_e: vec4<f32>,           // rgb 하늘 LUT에 곱할 해 조도, w 하늘 화소 거리(m)
  vol: vec4<f32>,              // x 볼륨 켬(1), y 걸음 수, z 걸음 거리(m), w 안개에 빛을 남기는 광원 수 (앞에서부터)
  vol2: vec4<f32>,             // x 흔들기 씨앗, y 덩어리 세기, z 1/덩어리 크기(1/m), w 해 그림자 읽기(1)
  vol3: vec4<f32>,             // xyz 덩어리 잡음 자리 밀기 (바람에 흐른 거리 + 눈 자리, 되풀이 길이로 접음), w 광원 빛 배율
}

// 프레임 유니폼의 앞부분 (scene::FrameLightBlock과 같은 배치. 뒤의 반사 칸은 읽지 않는다)
struct Light {
  pos: vec4<f32>,    // xyz 카메라 상대 위치, w 닿는 거리
  color: vec4<f32>,  // rgb 색 × 세기, w 종류 (0 점, 1 스포트, 2 방향, 3 사각 면광, 4 원판 면광)
  dir: vec4<f32>,    // xyz 빛이 나가는 쪽, w 바깥 원뿔 cos(반각)
  shape: vec4<f32>,  // x 안쪽 원뿔 cos(반각), w 그림자 칸의 첫 번호 (없으면 -1)
  right: vec4<f32>,  // xyz 가로 축
}
struct Frame {
  info: vec4<f32>,    // x 광원 수, y 그림자 단계 수, z 그림자 세기, w 아틀라스 한 칸 크기(px)
  splits: vec4<f32>,
  texel: vec4<f32>,
  sky: vec4<f32>,     // w 1이면 해가 그림자 단계를 쓴다
  probe0: vec4<f32>,
  probe1: vec4<f32>,
  probe2: vec4<f32>,
  rt0: vec4<f32>,
  rt1: vec4<f32>,
  cascades: array<mat4x4<f32>, 4>,
  lights: array<Light, 128>,
  rest: array<vec4<f32>, 15>,  // 반사·젖음·눈·물 (읽지 않는다)
  cloud0: vec4<f32>, // xy 해 xz / 해 y, z 1/구름 그림자 지도 한 변(0이면 끔), w 구름 위의 비율
  cloud1: vec4<f32>, // xy 칸 맞춤 밀기(m), z 구름 밑면(카메라 상대), w 1/구름 두께
  rain: array<vec4<f32>, 2>,  // 비 가림 (읽지 않는다)
  local_tiles: array<vec4<f32>, 48>,  // 점·스포트·면광 그림자 칸: xy 자리(px), z 크기(px, 0 없음), w 반각의 cot
}

@group(0) @binding(0) var<uniform> u: Fog;
@group(0) @binding(1) var scene: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var lut: texture_2d<f32>;
@group(0) @binding(4) var shadow_map: texture_2d<f32>;
@group(0) @binding(5) var cloud_map: texture_2d<f32>;
@group(0) @binding(8) var<uniform> frame: Frame;

// 구름 그림자: 해빛에 곱할 비율 (구름 양만큼 이미 고르게 줄인 해빛 기준, 1이면 그대로). 자리 식은 gfx/cloud_shadow.hpp
fn cloud_sun(p: vec3<f32>) -> f32 {
  if (frame.cloud0.z <= 0.0) { return 1.0; }
  let uv = (p.xz - frame.cloud0.xy * p.y + frame.cloud1.xy) * frame.cloud0.z + 0.5;
  if (any(uv <= vec2<f32>(0.0)) || any(uv >= vec2<f32>(1.0))) { return 1.0; }
  let s = textureSampleLevel(cloud_map, lin, uv, 0.0).r;
  return mix(s, frame.cloud0.w, clamp((p.y - frame.cloud1.z) * frame.cloud1.w, 0.0, 1.0));
}

const PI: f32 = 3.14159265359;
const LUT_W: f32 = 64.0;
const LUT_H: f32 = 64.0;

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

fn view_dir(ndc: vec2<f32>) -> vec3<f32> {
  let a = u.inv_view_proj * vec4<f32>(ndc, 1.0, 1.0);
  let b = u.inv_view_proj * vec4<f32>(ndc, 1e-4, 1.0);
  return normalize(b.xyz / b.w - a.xyz / a.w);
}

// sky.wgsl의 lut_uv와 같다
fn lut_uv(d: vec3<f32>) -> vec2<f32> {
  let l = asin(clamp(d.y, -1.0, 1.0));
  let v = 0.5 + 0.5 * sign(l) * sqrt(abs(l) / (PI * 0.5));
  let a = length(d.xz);
  let sl = length(u.sun_dir.xz);
  var c = 1.0;
  if (a > 1e-5 && sl > 1e-5) { c = dot(d.xz, u.sun_dir.xz) / (a * sl); }
  let uu = acos(clamp(c, -1.0, 1.0)) / PI;
  return vec2<f32>((uu * (LUT_W - 1.0) + 0.5) / LUT_W, (v * (LUT_H - 1.0) + 0.5) / LUT_H);
}

fn hg(c: f32, g: f32) -> f32 {
  let k = 1.0 + g * g - 2.0 * g * c;
  return (1.0 - g * g) / (4.0 * PI * k * sqrt(k));
}

// 높이 안개 광학 깊이
fn height_tau(dy: f32, dist: f32) -> f32 {
  let H = max(u.dens.w, 0.1);
  let e0 = exp(min(-u.dens.z / H, 20.0));
  let k = dy * dist / H;
  var f = dist;
  if (abs(k) > 1e-3) { f = H * (1.0 - exp(min(-k, 40.0))) / dy; }
  return u.dens.y * e0 * f;
}

// ── 볼륨 안개 ──
// 칸 번호를 256으로 접어 잡음이 256칸마다 되풀이된다 (자리 밀기를 그 길이로 접어도 이음매가 없다)
fn vhash(c: vec3<f32>) -> f32 {
  let p = c - 256.0 * floor(c / 256.0);
  let q = fract(p * 0.1031);
  let r = q + dot(q, q.yzx + 33.33);
  return fract((r.x + r.y) * r.z);
}

// 값 잡음 0..1 (세 겹 부드럽게 섞기)
fn vnoise(p: vec3<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  let a = mix(mix(vhash(i), vhash(i + vec3<f32>(1.0, 0.0, 0.0)), w.x),
              mix(vhash(i + vec3<f32>(0.0, 1.0, 0.0)), vhash(i + vec3<f32>(1.0, 1.0, 0.0)), w.x), w.y);
  let b = mix(mix(vhash(i + vec3<f32>(0.0, 0.0, 1.0)), vhash(i + vec3<f32>(1.0, 0.0, 1.0)), w.x),
              mix(vhash(i + vec3<f32>(0.0, 1.0, 1.0)), vhash(i + vec3<f32>(1.0, 1.0, 1.0)), w.x), w.y);
  return mix(a, b, w.z);
}

// 카메라 상대 자리 p, 눈에서 거리 t의 소광 (1/m)
fn fog_density(p: vec3<f32>, t: f32) -> f32 {
  var dd = 0.0;
  if (t > u.ambient.w) { dd = u.dens.x; }
  let H = max(u.dens.w, 0.1);
  let dh = u.dens.y * exp(clamp(-(u.dens.z + p.y) / H, -40.0, 20.0));
  var dens = dd + dh;
  if (u.vol2.y > 0.0) {
    let q = p * u.vol2.z + u.vol3.xyz;
    let n = vnoise(q) * 0.65 + vnoise(q * 2.7 + vec3<f32>(17.0, 5.0, 11.0)) * 0.35;
    dens = dens * max(0.0, 1.0 - u.vol2.y + 2.0 * u.vol2.y * n);
  }
  return dens;
}

// 해 그림자 (한 점 읽기, 가장 넓은 칸까지. 칸 밖은 밝다)
fn fog_shadow(p: vec3<f32>, t: f32) -> f32 {
  if (u.vol2.w < 0.5 || frame.sky.w < 0.5) { return 1.0; }
  let count = min(u32(frame.info.y + 0.5), 4u);
  if (count == 0u) { return 1.0; }
  var ci = 4u;
  for (var c = 0u; c < count; c = c + 1u) {
    if (ci == 4u && t < frame.splits[c]) { ci = c; }
  }
  if (ci == 4u) { return 1.0; }
  let s = frame.cascades[ci] * vec4<f32>(p, 1.0);
  let tile = frame.info.w;
  let lo = vec2<f32>(f32(ci % 2u), f32(ci / 2u)) * tile;
  let tc = clamp(floor(s.xy), lo, lo + vec2<f32>(tile - 1.0));
  if (any(s.xy < lo) || any(s.xy > lo + vec2<f32>(tile))) { return 1.0; }
  let e = textureLoad(shadow_map, vec2<i32>(tc), 0);
  let lit = select(0.0, 1.0, s.z + 2e-5 >= e.r + e.g / 1024.0);
  return mix(1.0, lit, frame.info.z);
}

// 점·스포트·면광 그림자 (한 점 읽기). 칸과 면 축은 pbr.wgsl의 local_shadow와 같다
fn fog_light_shadow(L: Light, p: vec3<f32>) -> f32 {
  if (L.shape.w < 0.0) { return 1.0; }
  let first = u32(L.shape.w + 0.5);
  if (first + 5u >= 48u) { return 1.0; }
  let rel = p - L.pos.xyz;
  let c = vec3<f32>(dot(rel, L.right.xyz), dot(rel, cross(L.dir.xyz, L.right.xyz)), dot(rel, L.dir.xyz));
  let k = abs(c);
  var face = 0u;
  var x = c;
  if (frame.local_tiles[first + 1u].z > 0.5) {  // 칸이 여럿이면 큐브
    if (k.x > k.y && k.x > k.z) {
      face = select(2u, 1u, c.x > 0.0);
      x = vec3<f32>(c.y, c.z, k.x);
    } else if (k.y > k.z) {
      face = select(4u, 3u, c.y > 0.0);
      x = vec3<f32>(c.z, c.x, k.y);
    } else if (c.z < 0.0) {
      face = 5u;
      x.z = k.z;
    }
  }
  let tile = frame.local_tiles[first + face];
  if (tile.z < 0.5 || x.z <= 0.05) { return 1.0; }
  let half = 0.5 * tile.w * tile.z;
  let at = clamp(floor(tile.xy + 0.5 * tile.z + x.xy / x.z * half), tile.xy, tile.xy + tile.z - 1.0);
  let e = textureLoad(shadow_map, vec2<i32>(at), 0);
  let inv = 1.0 / max(L.pos.w, 0.01);
  let lit = select(0.0, 1.0, 1.0 - (x.z - x.z / half) * inv + 2e-5 >= e.r + e.g / 1024.0);
  return mix(1.0, lit, frame.info.z);
}

// 광원이 안개 한 점에 남기는 빛 (위상은 고르게 1/4π)
fn fog_lights(p: vec3<f32>) -> vec3<f32> {
  var sum = vec3<f32>(0.0);
  let count = min(min(u32(frame.info.x + 0.5), u32(u.vol.w + 0.5)), 128u);
  for (var i = 0u; i < count; i = i + 1u) {
    let L = frame.lights[i];
    let kind = u32(L.color.w + 0.5);
    if (kind == 2u) { continue; }
    let to = L.pos.xyz - p;
    let d2 = max(dot(to, to), 0.01);
    let q = d2 / max(L.pos.w * L.pos.w, 1e-4);
    if (q >= 1.0) { continue; }
    let w = clamp(1.0 - q * q, 0.0, 1.0);
    var att = w * w / d2;
    let l = to * inverseSqrt(d2);
    if (kind == 1u) {
      let k = clamp((dot(-l, L.dir.xyz) - L.dir.w) / max(L.shape.x - L.dir.w, 1e-4), 0.0, 1.0);
      att = att * k * k;
    } else if (kind >= 3u) {
      att = att * max(dot(-l, L.dir.xyz), 0.0);  // 면광은 한쪽으로만
    }
    if (att > 0.0) { sum += L.color.rgb * att * fog_light_shadow(L, p); }
  }
  return sum * (0.25 / PI);
}

@fragment
fn fs_fog(in: VsOut) -> @location(0) vec4<f32> {
  let uv = (in.position.xy - u.rect.xy) / u.rect.zw;
  let src = textureSampleLevel(scene, lin, uv, 0.0);
  let d = view_dir(vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0));
  let sky = src.a >= 59000.0;
  var c = src.rgb;
  var dist = src.a;
  if (sky) { dist = u.atmo_e.w; }
  // 공기 원근 (하늘 화소는 이미 하늘빛이다)
  if (u.aerial.w > 0.5 && !sky) {
    let t = exp(-u.aerial.rgb * dist);
    let up = vec3<f32>(d.x, max(d.y, 0.0), d.z);
    let air = textureSampleLevel(lut, lin, lut_uv(up), 0.0).rgb * u.atmo_e.rgb;
    c = c * t + air * (1.0 - t);
  }
  if (u.albedo.w > 0.5 && u.vol.x > 0.5) {
    // 볼륨: 가까운 쪽에 걸음을 더 둔다 (t = 거리 × k²). 걸음 시작은 화소·프레임마다 흔든다 (interleaved gradient noise)
    let march = min(dist, u.vol.z);
    let n = max(u.vol.y, 1.0);
    let jit = fract(52.9829189 * fract(dot(in.position.xy, vec2<f32>(0.06711056, 0.00583715))) + 0.61803399 * u.vol2.x);
    let g = u.sun_dir.w;
    let phase = hg(dot(d, u.sun_dir.xyz), g);
    var tr = 1.0;
    var scat = vec3<f32>(0.0);
    for (var i = 0; i < 64; i = i + 1) {
      if (f32(i) >= n) { break; }
      let k = (f32(i) + jit) / n;
      let t = march * k * k;                              // 칸 [i², (i+1)²]·거리/n² 안의 흔든 자리
      let dt = march * (2.0 * f32(i) + 1.0) / (n * n);   // 칸 길이
      let p = d * t;
      let sigma = fog_density(p, t);
      if (sigma <= 1e-7) { continue; }
      var li = u.sun_color.rgb * fog_shadow(p, t) * cloud_sun(p) * phase + u.ambient.rgb;
      if (u.vol.w > 0.5) { li += fog_lights(p) * u.vol3.w; }
      let st = exp(-sigma * dt);
      scat += tr * u.albedo.rgb * li * (1.0 - st);
      tr *= st;
      if (tr < 0.01) { break; }
    }
    // 걸음 거리 뒤는 닫힌 식. 해빛에는 구름 그림자 비율을 안개가 남기는 빛의 무게로 평균해 곱한다
    if (dist > march) {
      let tau_all = u.dens.x * max(0.0, dist - u.ambient.w) + height_tau(d.y, dist);
      let tau_near = u.dens.x * max(0.0, march - u.ambient.w) + height_tau(d.y, march);
      let rest = 1.0 - exp(-max(tau_all - tau_near, 0.0));
      var sun_vis = 1.0;
      if (frame.cloud0.z > 0.0) {
        let far = min(dist, march + 0.5 / frame.cloud0.z);  // 지도 끝까지만
        var sum = 0.0;
        var weight = 0.0;
        for (var j = 0; j < 16; j = j + 1) {
          let k = (f32(j) + jit) / 16.0;
          let t = march + (far - march) * k * k;
          let p = d * t;
          let H = max(u.dens.w, 0.1);
          let sigma = u.dens.x + u.dens.y * exp(clamp(-(u.dens.z + p.y) / H, -40.0, 20.0));
          let tau = u.dens.x * max(0.0, t - u.ambient.w) + height_tau(d.y, t) - tau_near;
          let w = sigma * exp(-max(tau, 0.0)) * (2.0 * f32(j) + 1.0);
          sum += w * cloud_sun(p);
          weight += w;
        }
        sun_vis = sum / max(weight, 1e-9);
      }
      let light = u.albedo.rgb * (u.sun_color.rgb * sun_vis * phase + u.ambient.rgb);
      scat += tr * light * rest;
      tr *= 1.0 - rest;
    }
    // 가장 짙어도 sun_color.w만 가린다
    let cover = 1.0 - tr;
    let k = select(1.0, u.sun_color.w / cover, cover > u.sun_color.w && cover > 1e-5);
    c = c * (1.0 - cover * k) + scat * k;
  } else if (u.albedo.w > 0.5) {
    let tau = u.dens.x * max(0.0, dist - u.ambient.w) + height_tau(d.y, dist);
    let amount = min(1.0 - exp(-max(tau, 0.0)), u.sun_color.w);
    let light = u.albedo.rgb * (u.sun_color.rgb * hg(dot(d, u.sun_dir.xyz), u.sun_dir.w) + u.ambient.rgb);
    c = mix(c, light, amount);
  }
  return vec4<f32>(c, src.a);
}
