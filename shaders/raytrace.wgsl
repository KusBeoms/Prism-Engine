// 레이트레이싱 패스 (C6): 장면 BVH(binding 9~11)를 소프트웨어로 추적하는 화면 전체 패스 셋.
//   fs_probe   프로브 GI를 광선으로 굽는다 (DDGI 방식): 아틀라스 칸(프로브 j, 큐브 면 f, 텍셀)마다 프로브에서 광선 하나.
//              결과는 래스터로 굽던 것과 같은 큐브 면 아틀라스라 CPU가 같은 식(gfx::cube_irradiance_sh)으로 SH로 줄인다.
//              params.w가 1이면 닿은 곳에서 앞서 구운 프로브 조도를 읽어 여러 번 튕긴 빛이 된다.
//   fs_path    경로 추적 레퍼런스 (정답 비교용): 화소마다 경로 하나를 쏘아 지난 결과와 평균낸다 (카메라·빛이 그대로면 쌓인다).
//              재질: 확산(바탕색 × (1 − 금속도) × (1 − F))과 GGX 반사(F, 금속은 바탕색)를 F 무게로 골라 튕긴다.
//              물 면은 프레넬로 반사와 굴절을 골라 지나가고, 물 안에서는 간 길이만큼 흡수·산란한다. 물결은 멈춘 무늬다
//              (표본을 쌓는 동안 움직이지 않게).
//              바탕색은 광선 그림 아틀라스(binding 7)에서 닿은 곳 색을 읽는다. 해는 바로 잇기(그림자 광선), 하늘은 환경 지도.
//   fs_resolve 쌓은 경로 추적 결과를 HDR 장면에 쓴다 (하늘에 닿은 화소는 버려 하늘 패스 그림을 남긴다).
//   픽셀 GI (C6b): 화소마다 간접광을 광선으로 구한다 (반 해상도, 경로 추적의 첫 튕김과 같은 식)
//   fs_gi_gbuf     첫 닿음의 법선·거리 (광선으로, 래스터 G-버퍼 없이)
//   fs_gi_trace    그 자리에서 코사인 방향 광선 하나: 하늘이면 하늘 휘도, 닿으면 그 자리 빛(해 + 두 번째 튕김은 프로브 캐시)
//   fs_gi_temporal 지난 프레임 자리로 되짚어 쌓는다 (거리가 다르면 새로)
//   fs_gi_filter   à-trous 공간 필터 (법선·거리로 가장자리를 지킨다)
// 입력: binding(0) RtPass(동적 오프셋), binding(1) 환경 텍스처(pbr.wgsl과 같음), binding(2) 샘플러,
//       binding(3) 프로브 조도 SH (pbr.wgsl의 probe_map과 같음), binding(4) 지난 경로 추적 결과(RGBA16F) 또는 GI 입력,
//       binding(5)·(6) GI 입력 (지난 쌓음, G-버퍼), binding(7) 광선 그림 아틀라스 (gfx::RtAtlas, sRGB 8비트, 칸 64², 밉 7단),
//       binding(8) 프레임 유니폼(FrameLightBlock), binding(9~11) BVH.
// 출력: fs_probe 휘도(rgb), fs_path 평균 휘도(rgb) + 첫 닿음 거리(a, 하늘은 0), fs_resolve 휘도 + 거리.

struct RtPass {
  inv_view_proj: mat4x4<f32>,
  rect: vec4<f32>,       // 쓰는 자리 (px)
  sun_dir: vec4<f32>,    // xyz 해 쪽, w 해 원반 반각(rad)
  sun_color: vec4<f32>,  // rgb 해 복사 휘도
  env: vec4<f32>,        // rgb 하늘 환경광 세기 (하늘 광원 색 포함)
  params: vec4<f32>,     // x 쌓은 표본 수, y 튕김 수, z 잡음 씨앗, w 1이면 프로브 조도로 여러 번 튕김
  faces: array<vec4<f32>, 18>,  // 큐브 면마다 dir, right, up (gfx::cube_faces)
  probes: array<vec4<f32>, 8>,  // 이번에 굽는 프로브 자리 (카메라 상대)
  extra: vec4<f32>,      // x 경로 추적 거울 튕김 수 (보통 튕김과 따로 센다), yz 눈 xz (256 m로 접음, 물결 무늬)
  medium: vec4<f32>,     // 카메라가 바다 밑이면 rgb 깊은 물 색, w 보이는 깊이(m). 물 밖이면 w 0
}

@group(0) @binding(0) var<uniform> u: RtPass;
@group(0) @binding(1) var env_map: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var probe_map: texture_2d<f32>;
@group(0) @binding(4) var accum: texture_2d<f32>;
@group(0) @binding(5) var tex_b: texture_2d<f32>;
@group(0) @binding(6) var tex_c: texture_2d<f32>;
@group(0) @binding(7) var rt_atlas: texture_2d<f32>;

const PI: f32 = 3.14159265359;
const ENV_SIZE: f32 = 32.0;
const ENV_LEVELS: f32 = 6.0;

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

fn oct_encode(dir: vec3<f32>) -> vec2<f32> {
  let d = dir / (abs(dir.x) + abs(dir.y) + abs(dir.z));
  var p = d.xz;
  if (d.y < 0.0) {
    p = (1.0 - abs(p.yx)) * vec2<f32>(select(-1.0, 1.0, p.x >= 0.0), select(-1.0, 1.0, p.y >= 0.0));
  }
  return p * 0.5 + 0.5;
}

fn env_tile(uv: vec2<f32>, lv: f32) -> vec3<f32> {
  // 칸 안에서 반 텍셀 안쪽으로 묶어 옆 칸이 번지지 않게 한다.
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

fn sh(k: i32) -> vec3<f32> {
  return textureLoad(env_map, vec2<i32>(k, i32(ENV_SIZE * ENV_LEVELS)), 0).rgb;
}

fn sh_irradiance(n: vec3<f32>) -> vec3<f32> {
  return sh(0) * 0.282095
    + sh(1) * (0.488603 * n.y) + sh(2) * (0.488603 * n.z) + sh(3) * (0.488603 * n.x)
    + sh(4) * (1.092548 * n.x * n.y) + sh(5) * (1.092548 * n.y * n.z)
    + sh(6) * (0.315392 * (3.0 * n.z * n.z - 1.0)) + sh(7) * (1.092548 * n.x * n.z)
    + sh(8) * (0.546274 * (n.x * n.x - n.y * n.y));
}

struct Light {
  pos: vec4<f32>,    // xyz 카메라 상대 위치, w 닿는 거리
  color: vec4<f32>,  // rgb 색 × 세기, w 종류 (0 점, 1 스포트, 2 방향, 3 사각 면광, 4 원판 면광)
  dir: vec4<f32>,    // xyz 빛이 나가는 쪽, w 바깥 원뿔 cos(반각)
  shape: vec4<f32>,  // x 안쪽 원뿔 cos(반각), y 반 가로(원판은 반지름), z 반 세로, w 0이면 그림자 단계를 쓴다(-1 안 씀)
  right: vec4<f32>,  // xyz 면광 가로 쪽
}

struct Frame {
  info: vec4<f32>,    // x 광원 수, y 그림자 단계 수(0 끔), z 그림자 세기, w 아틀라스 한 칸 크기(px)
  splits: vec4<f32>,  // 단계마다 끝 거리(m)
  texel: vec4<f32>,   // 단계마다 그림자 텍셀의 월드 크기(m)
  sky: vec4<f32>,     // rgb 하늘 환경광에 곱하는 색, w 1이면 해가 그림자 단계를 쓴다
  probe0: vec4<f32>,  // 프로브 GI (C4 186): xyz 첫 프로브(카메라 상대), w 1이면 켬
  probe1: vec4<f32>,  // xyz 축마다 프로브 수, w 세기
  probe2: vec4<f32>,  // xyz 프로브 간격(m), w 법선 쪽으로 미는 거리(m)
  rt0: vec4<f32>,     // 레이트레이싱 (C6): x 켬 비트(1 그림자, 2 반사, 4 가림), y 반사 거리(m), z 해 원반 반각(rad), w 프레임 번호
  rt1: vec4<f32>,     // x 가림 반지름(m), y 가림 광선 수, z 반사하는 거칠기 한계, w 0
  cascades: array<mat4x4<f32>, 4>,
  lights: array<Light, 128>,
}

fn probe_coef(idx: vec3<i32>, k: i32) -> vec3<f32> {
  let ny = i32(frame.probe1.y + 0.5);
  return textureLoad(probe_map, vec2<i32>(idx.x * 9 + k, idx.z * ny + idx.y), 0).rgb;
}

// 볼륨 밖이면 w = 0. 안이면 rgb 조도(세기 곱함), w = 1
fn probe_irradiance(p: vec3<f32>, n: vec3<f32>) -> vec4<f32> {
  if (frame.probe0.w < 0.5) { return vec4<f32>(0.0); }
  let q = p + n * frame.probe2.w;
  let g = (q - frame.probe0.xyz) / frame.probe2.xyz;
  let cmax = frame.probe1.xyz - 1.0;
  if (any(g < vec3<f32>(0.0)) || any(g > cmax)) { return vec4<f32>(0.0); }
  let base = min(floor(g), max(cmax - 1.0, vec3<f32>(0.0)));
  var b: array<f32, 9>;
  b[0] = 0.282095; b[1] = 0.488603 * n.y; b[2] = 0.488603 * n.z; b[3] = 0.488603 * n.x;
  b[4] = 1.092548 * n.x * n.y; b[5] = 1.092548 * n.y * n.z; b[6] = 0.315392 * (3.0 * n.z * n.z - 1.0);
  b[7] = 1.092548 * n.x * n.z; b[8] = 0.546274 * (n.x * n.x - n.y * n.y);
  var irr = vec3<f32>(0.0);
  var sum = 0.0;
  for (var c = 0; c < 8; c = c + 1) {
    let o = vec3<f32>(f32(c & 1), f32((c >> 1u) & 1), f32((c >> 2u) & 1));
    let idx = min(base + o, cmax);
    let t = g - base;
    let tw = mix(1.0 - t, t, o);
    var w = tw.x * tw.y * tw.z;
    let dv = frame.probe0.xyz + idx * frame.probe2.xyz - q;
    let facing = dot(dv, n) / max(length(dv), 1e-4);
    w = w * ((facing + 1.0) * (facing + 1.0) * 0.25 + 0.2);
    let ii = vec3<i32>(idx + 0.5);
    var e = vec3<f32>(0.0);
    for (var k = 0; k < 9; k = k + 1) { e += probe_coef(ii, k) * b[k]; }
    irr += w * e;
    sum += w;
  }
  return vec4<f32>(max(irr / max(sum, 1e-5), vec3<f32>(0.0)) * frame.probe1.w, 1.0);
}

@group(0) @binding(8) var<uniform> frame: Frame;

// 조도: 앞서 구운 프로브가 있으면 그것(여러 번 튕김), 없으면 하늘 SH
fn bounce_irradiance(p: vec3<f32>, n: vec3<f32>) -> vec3<f32> {
  if (u.params.w > 0.5) {
    let g = probe_irradiance(p, n);
    if (g.w > 0.5) { return g.rgb; }
  }
  return max(sh_irradiance(n), vec3<f32>(0.0)) * u.env.rgb;
}

fn srgb_decode(c: vec3<f32>) -> vec3<f32> {
  return select(pow((c + 0.055) / 1.055, vec3<f32>(2.4)), c / 12.92, c <= vec3<f32>(0.04045));
}

// 닿은 곳 그림 색: 아틀라스 칸(32×32칸, 칸마다 64²)에서 읽고 칸 평균(밉 6단 한 화소)으로 나눠 바탕색(평균을 곱한 값)에 곱한다
fn rt_textured(h: RtHit) -> RtHit {
  var r = h;
  if (h.hit && h.tile != 0xffffu) {
    let cell = vec2<f32>(f32(h.tile % 32u), f32(h.tile / 32u));
    let f = fract(h.uv);
    let at = (cell + (vec2<f32>(0.5) + f * 63.0) / 64.0) / 32.0;
    let c = srgb_decode(textureSampleLevel(rt_atlas, lin, at, 0.0).rgb);
    let m = srgb_decode(textureSampleLevel(rt_atlas, lin, (cell + vec2<f32>(0.5)) / 32.0, 6.0).rgb);
    r.albedo = clamp(h.albedo * c / max(m, vec3<f32>(1e-3)), vec3<f32>(0.0), vec3<f32>(1.0));
  }
  return r;
}

// 오려 내기 재질(잎·풀): 삼각형 칸 말(4번째 vec4의 w) 위 8비트가 문턱(0 끔). 닿은 곳 아틀라스 알파가 문턱보다
// 작으면 광선이 지나간다 (래스터의 discard와 같은 모양으로 G-버퍼·GI·경로 추적이 잎 사이를 본다)
fn rt_alpha_ok(ti: u32, b: vec2<f32>) -> bool {
  let tx = rt_tris[ti * 4u + 3u];
  let word = bitcast<u32>(tx.w);
  if ((word & RT_WATER_BIT) != 0u) { return rt_see_water; }
  let cut = (word >> 16u) & 0xffu;
  let tile = word & 0xffffu;
  if (cut == 0u || tile == 0xffffu) { return true; }
  let w = vec3<f32>(1.0 - b.x - b.y, b.x, b.y);
  let uv = unpack2x16float(bitcast<u32>(tx.x)) * w.x + unpack2x16float(bitcast<u32>(tx.y)) * w.y +
           unpack2x16float(bitcast<u32>(tx.z)) * w.z;
  let cell = vec2<f32>(f32(tile % 32u), f32(tile / 32u));
  let at = (cell + (vec2<f32>(0.5) + fract(uv) * 63.0) / 64.0) / 32.0;
  return textureSampleLevel(rt_atlas, lin, at, 0.0).a >= f32(cut) / 255.0;
}

fn rt_trace_tex(o: vec3<f32>, d: vec3<f32>, tmax: f32) -> RtHit {
  return rt_textured(rt_trace(o, d, tmax, false));
}

@fragment
fn fs_probe(in: VsOut) -> @location(0) vec4<f32> {
  let px = vec2<i32>(in.position.xy - u.rect.xy);
  let size = i32(u.params.y);  // 큐브 면 크기
  let f = px.x / size;
  let j = px.y / size;
  let t = vec2<f32>(f32(px.x % size), f32(px.y % size));
  let uv = vec2<f32>(2.0 * (t.x + 0.5) / f32(size) - 1.0, 1.0 - 2.0 * (t.y + 0.5) / f32(size));
  let d = normalize(u.faces[f * 3].xyz + u.faces[f * 3 + 1].xyz * uv.x + u.faces[f * 3 + 2].xyz * uv.y);
  let o = u.probes[j].xyz;
  let h = rt_trace_tex(o, d, 1e6);
  if (!h.hit) {
    return vec4<f32>(env_radiance(d, 0.0) * u.env.rgb, 1.0);
  }
  let p = o + d * h.t;
  return vec4<f32>(rt_shade_hit(p, h, u.sun_dir.xyz, u.sun_color.rgb, bounce_irradiance(p, h.n)), 1.0);
}

// 화소마다 다른 난수 (PCG)
fn pcg(v: u32) -> u32 {
  let s = v * 747796405u + 2891336453u;
  let w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
  return (w >> 22u) ^ w;
}

struct Rng {
  s: u32,
}

fn rnd(r: ptr<function, Rng>) -> f32 {
  (*r).s = pcg((*r).s);
  return f32((*r).s >> 8u) / 16777216.0;
}

// ── 물 (경로 추적) ──
// 값 잡음 (water.wgsl w_hash·w_noise와 같은 식, 256칸마다 되풀이)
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

// 물결 법선: 잔물결 세 겹(water.wgsl ripples의 멈춘 모습) + 바람 파도의 기울기만 한 큰 물결. 멀면 화소보다 잔 것을 줄인다
fn water_normal(p: vec3<f32>, n: vec3<f32>, slope: f32) -> vec3<f32> {
  let xz = p.xz + u.extra.yz + vec2<f32>(p.y * 0.37, p.y * 0.61) * (1.0 - abs(n.y));
  let fp = length(p) * 0.002;
  var g = w_grad(xz * 0.25) * 0.125 + w_grad(xz) * 0.14 * (1.0 - smoothstep(1.0, 3.0, fp * 4.0));
  g = g + w_grad(xz * 3.0) * 0.11 * (1.0 - smoothstep(1.0, 3.0, fp * 12.0));
  g = g * 0.35 + w_grad(xz * 0.125 + vec2<f32>(9.0, 4.0)) * slope;
  let t = rt_basis(n);
  return normalize(n - t[0] * g.x - t[1] * g.y);
}

// 유전체 프레넬 (반사 비율). ci는 들어오는 쪽 cos, eta = 들어오는 쪽 / 나가는 쪽 굴절률
fn fresnel_dielectric(ci: f32, eta: f32) -> f32 {
  let s2 = eta * eta * (1.0 - ci * ci);
  if (s2 >= 1.0) { return 1.0; }
  let ct = sqrt(1.0 - s2);
  let rs = (eta * ci - ct) / (eta * ci + ct);
  let rp = (ci - eta * ct) / (ci + eta * ct);
  return 0.5 * (rs * rs + rp * rp);
}

@fragment
fn fs_path(in: VsOut) -> @location(0) vec4<f32> {
  let local = in.position.xy - u.rect.xy;
  let pix = vec2<u32>(local);
  var rng: Rng;
  rng.s = pcg(pix.x + pcg(pix.y + pcg(u32(u.params.z))));
  let jitter = vec2<f32>(rnd(&rng), rnd(&rng));
  let ndc = vec2<f32>((floor(local.x) + jitter.x) / u.rect.z * 2.0 - 1.0, 1.0 - (floor(local.y) + jitter.y) / u.rect.w * 2.0);
  let far = u.inv_view_proj * vec4<f32>(ndc, 0.5, 1.0);
  var d = normalize(far.xyz / far.w);
  var o = vec3<f32>(0.0);
  var thr = vec3<f32>(1.0);
  var radiance = vec3<f32>(0.0);
  var first = 0.0;
  let bounces = u32(u.params.y + 0.5);
  let mirror_max = u32(u.extra.x + 0.5);
  let l = u.sun_dir.xyz;
  let lum = vec3<f32>(0.2126, 0.7152, 0.0722);
  var b = 0u;        // 보통 튕김
  let sky = max(sh_irradiance(vec3<f32>(0.0, 1.0, 0.0)), vec3<f32>(0.0)) * u.env.rgb;
  var medium = u.medium;  // 지금 지나는 물 (w 0이면 공기)
  var open = 1.0;         // 그 물에 들어온 자리의 해빛 비율
  var waters = 0u;        // 수면을 지난 수
  var mirrors = 0u;  // 거울 튕김 (매끈한 금속): 따로 세어 마주 본 거울 속 겹을 깊이 따라간다
  loop {
    if (b > bounces) { break; }
    rt_see_water = waters < 8u;
    let h = rt_trace_tex(o, d, 1e6);
    rt_see_water = false;
    if (medium.w > 0.0) {
      // 물속: 간 길이만큼 흡수하고 흩어진 빛을 더한다 (래스터 물과 같은 어림)
      let tr = select(vec3<f32>(0.0), exp(-rt_water_sigma(medium.rgb, medium.w) * h.t), h.hit);
      radiance += thr * rt_water_scatter(medium.rgb, l, u.sun_color.rgb, sky, open) * (vec3<f32>(1.0) - tr);
      thr = thr * tr;
      if (!h.hit) {
        if (first <= 0.0) { first = 1e4; }
        break;
      }
    }
    if (!h.hit) {
      if (b > 0u || mirrors > 0u || waters > 0u) { radiance += thr * env_radiance(d, 0.0) * u.env.rgb; }
      break;
    }
    let p = o + d * h.t;
    if (first <= 0.0) { first = h.t; }
    if (h.water > 0.0) {
      let wn = water_normal(p, h.n, h.slope);
      let eta = select(1.33, 1.0 / 1.33, h.front);
      let rf = refract(d, wn, eta);
      let fr = select(1.0, fresnel_dielectric(clamp(dot(wn, -d), 0.0, 1.0), eta), dot(rf, rf) > 1e-6);
      let vis = rt_sun_visible(p, select(-h.n, h.n, h.front), l, u.sun_dir.w, vec2<f32>(rnd(&rng), rnd(&rng)));
      if (h.front && dot(wn, l) > 0.0) {
        // 해 반짝임 (환경 지도에는 해 원반이 없다). 표본 하나가 튀지 않게 묶는다
        let hv = normalize(l - d);
        let a = max(h.rough * h.rough, 1e-3);
        let nh = max(dot(wn, hv), 0.0);
        let k = (nh * a * a - nh) * nh + 1.0;
        let fh = 0.02 + 0.98 * pow(1.0 - max(dot(hv, -d), 0.0), 5.0);
        radiance += thr * u.sun_color.rgb * min(a * a / (PI * k * k) * fh / (4.0 * max(dot(wn, -d), 0.05)), 20.0) * vis;
      }
      if (rnd(&rng) < fr) {
        d = reflect(d, wn);
        if (dot(d, h.n) <= 0.0) { d = reflect(d, h.n); }
        o = p + h.n * rt_bias(p);
      } else {
        d = rf;
        o = p - h.n * rt_bias(p);
        medium = select(vec4<f32>(0.0), vec4<f32>(h.albedo, h.water), h.front);
        open = vis;
      }
      waters = waters + 1u;
      continue;
    }
    if (h.metal > 0.5 && h.rough < 0.15 && mirrors < mirror_max) {
      // 거울: 닿을 때마다 면 색(반사율 × 거울 색)을 곱하고 그대로 비춘다
      thr = thr * h.albedo;
      mirrors = mirrors + 1u;
      if (max(max(thr.x, thr.y), thr.z) < 1e-3) { break; }
      d = reflect(d, h.n);
      o = p + h.n * rt_bias(p);
      continue;
    }
    // 반사(F, 금속은 바탕색)와 확산을 무게로 나눈다
    let nv = clamp(dot(h.n, -d), 1e-4, 1.0);
    let f0 = mix(vec3<f32>(0.04), h.albedo, h.metal);
    let fr = f0 + (vec3<f32>(1.0) - f0) * pow(1.0 - nv, 5.0);
    let kd = h.albedo * (1.0 - h.metal) * (vec3<f32>(1.0) - fr);
    let ls = dot(fr, lum);
    let ps = clamp(ls / max(ls + dot(kd, lum), 1e-4), 0.0, 1.0);
    let nl = dot(h.n, l);
    if (nl > 0.0) {
      var vis = vec3<f32>(rt_sun_visible(p, h.n, l, u.sun_dir.w, vec2<f32>(rnd(&rng), rnd(&rng))));
      if (medium.w > 0.0 && vis.x > 0.0) {
        // 해빛도 수면까지 물속을 지나온다 (굴절은 넘긴다)
        rt_see_water = true;
        let s = rt_trace(p + h.n * rt_bias(p), l, 1e4, false);
        rt_see_water = false;
        if (s.water > 0.0) { vis = exp(-rt_water_sigma(medium.rgb, medium.w) * s.t); }
      }
      radiance += thr * kd / PI * u.sun_color.rgb * nl * vis;
    }
    if (rnd(&rng) < ps) {
      // GGX 반쪽 벡터 고르기 (α = 거칠기²). 무게 F / 고를 확률 (G·D 비는 1로 어림)
      let a = max(h.rough * h.rough, 1e-3);
      let u1 = rnd(&rng);
      let u2 = rnd(&rng);
      let ct = sqrt((1.0 - u2) / (1.0 + (a * a - 1.0) * u2));
      let st = sqrt(max(1.0 - ct * ct, 0.0));
      let ph = 6.28318530718 * u1;
      let hv = normalize(rt_basis(h.n) * vec3<f32>(st * cos(ph), st * sin(ph), ct));
      let r = reflect(d, hv);
      if (dot(r, h.n) <= 0.0) { break; }
      thr = thr * fr / max(ps, 1e-4);
      d = r;
    } else {
      thr = thr * kd / max(1.0 - ps, 1e-4);
      d = rt_cosine(h.n, vec2<f32>(rnd(&rng), rnd(&rng)));
    }
    if (max(max(thr.x, thr.y), thr.z) < 1e-3) { break; }
    o = p + h.n * rt_bias(p);
    b = b + 1u;
  }
  if (first <= 0.0) { return vec4<f32>(0.0); }
  let prev = textureLoad(accum, vec2<i32>(local), 0);
  let n = u.params.x;
  // 처음이거나 앞 화소가 하늘이었으면 새로 시작 (지난 그림은 비었거나 쓰레기일 수 있어 섞지 않는다)
  if (n < 0.5 || !(prev.a > 0.0)) { return vec4<f32>(radiance, first); }
  return vec4<f32>(mix(prev.rgb, radiance, 1.0 / (n + 1.0)), first);
}


// ── 픽셀 GI (C6b) ──
// 화소(쓰는 자리 기준) 가운데로 가는 카메라 상대 방향
fn pixel_dir(local: vec2<f32>) -> vec3<f32> {
  let ndc = vec2<f32>((floor(local.x) + 0.5) / u.rect.z * 2.0 - 1.0, 1.0 - (floor(local.y) + 0.5) / u.rect.w * 2.0);
  let far = u.inv_view_proj * vec4<f32>(ndc, 0.5, 1.0);
  return normalize(far.xyz / far.w);
}

@fragment
fn fs_gi_gbuf(in: VsOut) -> @location(0) vec4<f32> {
  let d = pixel_dir(in.position.xy - u.rect.xy);
  let h = rt_trace(vec3<f32>(0.0), d, 1e6, false);
  if (!h.hit) { return vec4<f32>(0.0); }
  return vec4<f32>(h.n, h.t);
}

// 조도 E 하나 (코사인 가중 표본이라 E ≈ π·L). a는 첫 닿음 거리
@fragment
fn fs_gi_trace(in: VsOut) -> @location(0) vec4<f32> {
  let local = in.position.xy - u.rect.xy;
  let g = textureLoad(accum, vec2<i32>(local), 0);
  if (g.w <= 0.0) { return vec4<f32>(0.0); }
  let pix = vec2<u32>(local);
  var rng: Rng;
  rng.s = pcg(pix.x + pcg(pix.y + pcg(u32(u.params.z) + 911u)));
  let p = pixel_dir(local) * g.w;
  let n = normalize(g.xyz);
  let o = p + n * rt_bias(p);
  let d = rt_cosine(n, vec2<f32>(rnd(&rng), rnd(&rng)));
  let h = rt_trace_tex(o, d, 1e6);
  var l = vec3<f32>(0.0);
  if (!h.hit) {
    l = env_radiance(d, 0.6) * u.env.rgb;  // 조금 흐린 하늘 (표본 하나의 잡티를 줄인다)
  } else {
    // 닿은 곳의 조도도 광선 하나로 구한다 (두 번째 튕김). 프로브 조도는 칸이 성겨 좁은 골목·벽 밑에서
    // 빛이 새어 그늘을 경로 추적보다 크게 밝히므로 쓰지 않는다. 세 번째부터는 바탕색을 세 번 곱해 작아 버린다
    let q = o + d * h.t;
    let o2 = q + h.n * rt_bias(q);
    let d2 = rt_cosine(h.n, vec2<f32>(rnd(&rng), rnd(&rng)));
    let h2 = rt_trace_tex(o2, d2, 1e6);
    var e2 = vec3<f32>(0.0);
    if (!h2.hit) {
      e2 = env_radiance(d2, 0.6) * u.env.rgb * PI;
    } else {
      let q2 = o2 + d2 * h2.t;
      e2 = rt_shade_hit(q2, h2, u.sun_dir.xyz, u.sun_color.rgb, vec3<f32>(0.0)) * PI;
    }
    l = rt_shade_hit(q, h, u.sun_dir.xyz, u.sun_color.rgb, e2);
  }
  return vec4<f32>(l * PI, g.w);
}

// 지난 프레임 자리로 되짚어 쌓는다: faces[0..3] 지난 view_proj 열, faces[4].xyz 지난 눈 → 이 눈 (eye - prev_eye)
@fragment
fn fs_gi_temporal(in: VsOut) -> @location(0) vec4<f32> {
  let local = in.position.xy - u.rect.xy;
  let raw = textureLoad(accum, vec2<i32>(local), 0);
  if (raw.w <= 0.0) { return vec4<f32>(0.0); }
  let p = pixel_dir(local) * raw.w;
  let prev_rel = p + u.faces[4].xyz;
  let pvp = mat4x4<f32>(u.faces[0], u.faces[1], u.faces[2], u.faces[3]);
  let c = pvp * vec4<f32>(prev_rel, 1.0);
  var n = 1.0;
  var col = raw.rgb;
  if (c.w > 1e-4 && u.params.w > 0.5) {
    let ndc = c.xy / c.w;
    let pp = vec2<f32>((ndc.x * 0.5 + 0.5) * u.rect.z, (0.5 - ndc.y * 0.5) * u.rect.w);
    if (all(pp >= vec2<f32>(0.0)) && all(pp < u.rect.zw)) {
      let ip = vec2<i32>(pp);
      let pg = textureLoad(tex_c, ip, 0);  // 지난 G-버퍼
      let want = length(prev_rel);
      if (pg.w > 0.0 && abs(pg.w - want) < 0.03 * want + 0.05) {
        let hist = textureLoad(tex_b, ip, 0);
        n = min(hist.w + 1.0, u.params.x);
        col = mix(hist.rgb, raw.rgb, 1.0 / n);
      }
    }
  }
  return vec4<f32>(col, n);
}

// à-trous 5×5 (B3 무게), 간격 params.y. 법선·거리가 다른 이웃은 섞지 않는다. 출력 a는 거리 (마지막 단계에서 쓰기 위해)
@fragment
fn fs_gi_filter(in: VsOut) -> @location(0) vec4<f32> {
  let ip = vec2<i32>(in.position.xy - u.rect.xy);
  let g0 = textureLoad(tex_c, ip, 0);  // 이 프레임 G-버퍼
  if (g0.w <= 0.0) { return vec4<f32>(0.0); }
  let size = vec2<i32>(u.rect.zw);
  let step = i32(u.params.y);
  var k = array<f32, 3>(0.375, 0.25, 0.0625);
  var sum = vec3<f32>(0.0);
  var wsum = 0.0;
  for (var dy = -2; dy <= 2; dy = dy + 1) {
    for (var dx = -2; dx <= 2; dx = dx + 1) {
      let q = clamp(ip + vec2<i32>(dx, dy) * step, vec2<i32>(0), size - 1);
      let g = textureLoad(tex_c, q, 0);
      if (g.w <= 0.0) { continue; }
      let wn = pow(max(dot(g.xyz, g0.xyz), 0.0), 32.0);
      let wd = exp(-abs(g.w - g0.w) / (0.02 * g0.w + 0.05));
      let w = k[abs(dx)] * k[abs(dy)] * wn * wd;
      sum += textureLoad(accum, q, 0).rgb * w;
      wsum += w;
    }
  }
  return vec4<f32>(sum / max(wsum, 1e-6), g0.w);
}

@fragment
fn fs_resolve(in: VsOut) -> @location(0) vec4<f32> {
  let c = textureLoad(accum, vec2<i32>(in.position.xy - u.rect.xy), 0);
  if (c.a <= 0.0) { discard; }
  return c;
}

// ── rt begin: 레이트레이싱 (C6). pbr.wgsl·material.wgsl·raytrace.wgsl에 똑같이 들어 있다 (시험이 같은지 본다) ──
// engine/include/prism/gfx/raytrace.hpp의 GPU 배치(두 층 BVH)를 읽어 광선을 소프트웨어로 추적한다.
// 하드웨어 광선 추적 확장 없이 Vulkan(MoltenVK 포함)과 WebGPU에서 똑같이 돈다. 위치는 모두 카메라 상대.
@group(0) @binding(9) var<storage, read> rt_nodes: array<vec4<f32>>;
@group(0) @binding(10) var<storage, read> rt_tris: array<vec4<f32>>;
@group(0) @binding(11) var<storage, read> rt_top: array<vec4<f32>>;

// 물 면을 볼지: 보통 광선(그림자·가림·GI)은 물을 지나가고, 반사와 경로 추적 광선만 켜고 쏜다 (rt_alpha_ok가 본다)
var<private> rt_see_water: bool = false;
const RT_WATER_BIT: u32 = 0x1000000u;

struct RtHit {
  hit: bool,
  t: f32,
  n: vec3<f32>,       // 월드 법선 (광선 쪽으로 뒤집음)
  albedo: vec3<f32>,  // 선형 바탕색 (그림이 있으면 그 칸 평균을 곱한 값)
  rough: f32,
  metal: f32,
  uv: vec2<f32>,      // 닿은 곳의 그림 좌표 (재질 되풀이 곱함)
  tile: u32,          // 광선 그림 아틀라스 칸 (0xffff 없음)
  water: f32,         // 물 면이면 보이는 깊이(m), 아니면 0. albedo는 깊은 물 색
  slope: f32,         // 물 면: 물결 기울기 (0..1)
  front: bool,        // 앞면(물은 위쪽)에 닿았다
}

fn rt_inv(d: vec3<f32>) -> vec3<f32> {
  let tiny = select(vec3<f32>(1e-20), vec3<f32>(-1e-20), d < vec3<f32>(0.0));
  return 1.0 / select(d, tiny, abs(d) < vec3<f32>(1e-20));
}

// 상자에 들어가는 t (닿지 않거나 tmax 밖이면 1e30)
fn rt_box(lo: vec4<f32>, hi: vec4<f32>, o: vec3<f32>, inv: vec3<f32>, tmax: f32) -> f32 {
  let a = (lo.xyz - o) * inv;
  let b = (hi.xyz - o) * inv;
  let mn = min(a, b);
  let mx = max(a, b);
  let t0 = max(max(max(mn.x, mn.y), mn.z), 0.0);
  let t1 = min(min(min(mx.x, mx.y), mx.z), tmax);
  return select(1e30, t0, t0 <= t1);
}

// 가장 가까운 닿음 (any면 아무거나 하나 닿으면 바로 멈춘다: 그림자·가림)
fn rt_trace(o: vec3<f32>, d: vec3<f32>, tmax: f32, any_hit: bool) -> RtHit {
  var h: RtHit;
  h.hit = false;
  h.t = tmax;
  h.n = vec3<f32>(0.0, 1.0, 0.0);
  h.albedo = vec3<f32>(0.0);
  h.rough = 1.0;
  h.metal = 0.0;
  h.uv = vec2<f32>(0.0);
  h.tile = 0xffffu;
  h.water = 0.0;
  h.slope = 0.0;
  h.front = true;
  let head = rt_top[0];
  let tlas = bitcast<u32>(head.x);
  if (tlas == 0u) { return h; }
  let ibase = bitcast<u32>(head.z);
  let inv = rt_inv(d);
  var best_tri = 0u;
  var best_inst = 0u;
  var best_b = vec2<f32>(0.0);
  var st: array<u32, 24>;
  var sp = 1u;
  st[0] = 0u;
  var steps = 0u;
  loop {
    if (sp == 0u || steps > 20000u) { break; }
    steps = steps + 1u;
    sp = sp - 1u;
    let ni = st[sp];
    let lo = rt_top[1u + ni * 2u];
    let hi = rt_top[2u + ni * 2u];
    if (rt_box(lo, hi, o, inv, h.t) >= h.t) { continue; }
    let a = bitcast<u32>(lo.w);
    let cnt = bitcast<u32>(hi.w);
    if (cnt == 0u) {
      if (sp + 2u <= 24u) {
        st[sp] = a + 1u;
        st[sp + 1u] = a;
        sp = sp + 2u;
      }
      continue;
    }
    for (var k = a; k < a + cnt; k = k + 1u) {
      let ib = ibase + k * 4u;
      let r0 = rt_top[ib];
      let r1 = rt_top[ib + 1u];
      let r2 = rt_top[ib + 2u];
      let lo3 = vec3<f32>(dot(r0.xyz, o) + r0.w, dot(r1.xyz, o) + r1.w, dot(r2.xyz, o) + r2.w);
      let ld = vec3<f32>(dot(r0.xyz, d), dot(r1.xyz, d), dot(r2.xyz, d));
      let linv = rt_inv(ld);
      var bs: array<u32, 40>;
      var bp = 1u;
      bs[0] = bitcast<u32>(rt_top[ib + 3u].x);
      loop {
        if (bp == 0u || steps > 20000u) { break; }
        steps = steps + 1u;
        bp = bp - 1u;
        let bi = bs[bp];
        let bl = rt_nodes[bi * 2u];
        let bh = rt_nodes[bi * 2u + 1u];
        if (rt_box(bl, bh, lo3, linv, h.t) >= h.t) { continue; }
        let ba = bitcast<u32>(bl.w);
        let bc = bitcast<u32>(bh.w);
        if (bc == 0u) {
          if (bp + 2u <= 40u) {
            bs[bp] = ba + 1u;
            bs[bp + 1u] = ba;
            bp = bp + 2u;
          }
          continue;
        }
        for (var ti = ba; ti < ba + bc; ti = ti + 1u) {
          let v0 = rt_tris[ti * 4u];
          let e1 = rt_tris[ti * 4u + 1u].xyz;
          let e2 = rt_tris[ti * 4u + 2u].xyz;
          // Möller–Trumbore (양면)
          let p = cross(ld, e2);
          let det = dot(e1, p);
          if (abs(det) < 1e-12) { continue; }
          let id = 1.0 / det;
          let s = lo3 - v0.xyz;
          let bu = dot(s, p) * id;
          if (bu < 0.0 || bu > 1.0) { continue; }
          let q = cross(s, e1);
          let bv = dot(ld, q) * id;
          if (bv < 0.0 || bu + bv > 1.0) { continue; }
          let t = dot(e2, q) * id;
          if (t > 0.0 && t < h.t && rt_alpha_ok(ti, vec2<f32>(bu, bv))) {
            h.t = t;
            h.hit = true;
            best_tri = ti;
            best_inst = ib;
            best_b = vec2<f32>(bu, bv);
            if (any_hit) { return h; }
          }
        }
      }
    }
  }
  if (h.hit) {
    let v0 = rt_tris[best_tri * 4u];
    let e1 = rt_tris[best_tri * 4u + 1u];
    let e2 = rt_tris[best_tri * 4u + 2u];
    let tx = rt_tris[best_tri * 4u + 3u];
    let no = cross(e1.xyz, e2.xyz);
    let r0 = rt_top[best_inst].xyz;
    let r1 = rt_top[best_inst + 1u].xyz;
    let r2 = rt_top[best_inst + 2u].xyz;
    var n = normalize(r0 * no.x + r1 * no.y + r2 * no.z);
    h.front = dot(n, d) <= 0.0;
    if (!h.front) { n = -n; }
    h.n = n;
    h.albedo = unpack4x8unorm(bitcast<u32>(v0.w)).rgb;
    let m = unpack4x8unorm(bitcast<u32>(e1.w));
    h.metal = m.x;
    h.rough = m.y;
    h.tile = bitcast<u32>(tx.w) & 0xffffu;
    if ((bitcast<u32>(tx.w) & RT_WATER_BIT) != 0u) {
      h.water = e2.w;
      h.slope = m.z;
    }
    if (h.tile != 0xffffu) {
      let w = vec3<f32>(1.0 - best_b.x - best_b.y, best_b.x, best_b.y);
      h.uv = unpack2x16float(bitcast<u32>(tx.x)) * w.x + unpack2x16float(bitcast<u32>(tx.y)) * w.y +
             unpack2x16float(bitcast<u32>(tx.z)) * w.z;
    }
  }
  return h;
}

// 화소·프레임마다 다른 0..1 잡음 (interleaved gradient noise)
fn rt_noise(p: vec2<f32>, k: f32) -> f32 {
  let q = p + vec2<f32>(5.588238, 5.588238) * k;
  return fract(52.9829189 * fract(dot(q, vec2<f32>(0.06711056, 0.00583715))));
}

// n 둘레 틀
fn rt_basis(n: vec3<f32>) -> mat3x3<f32> {
  let up = select(vec3<f32>(0.0, 1.0, 0.0), vec3<f32>(1.0, 0.0, 0.0), abs(n.y) > 0.9);
  let t = normalize(cross(up, n));
  let b = cross(n, t);
  return mat3x3<f32>(t, b, n);
}

// 코사인 가중 반구 방향 (u: 0..1 두 개)
fn rt_cosine(n: vec3<f32>, u: vec2<f32>) -> vec3<f32> {
  let r = sqrt(u.x);
  let phi = 6.28318530718 * u.y;
  return normalize(rt_basis(n) * vec3<f32>(r * cos(phi), r * sin(phi), sqrt(max(1.0 - u.x, 0.0))));
}

// 표면에서 광선을 쏠 때 밀어 내는 거리 (멀수록 float 정밀도가 떨어져 더 민다)
fn rt_bias(p: vec3<f32>) -> f32 {
  return 0.02 + 0.0005 * length(p);
}

// 해 쪽이 열려 있으면 1 (cone > 0이면 해 원반 안에서 흔든다: 부드러운 그림자, TAA가 섞는다)
fn rt_sun_visible(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>, cone: f32, u: vec2<f32>) -> f32 {
  var dir = l;
  if (cone > 0.0) {
    let r = tan(cone) * sqrt(u.x);
    let phi = 6.28318530718 * u.y;
    let bt = rt_basis(l);
    dir = normalize(l + bt[0] * (r * cos(phi)) + bt[1] * (r * sin(phi)));
  }
  let o = p + n * rt_bias(p);
  return select(1.0, 0.0, rt_trace(o, dir, 1e6, true).hit);
}

// 광선이 닿은 곳의 빛 (해 + 하늘 환경광, 디퓨즈만). irr는 그 자리 조도(프로브나 하늘 SH, 세기 곱함)
fn rt_shade_hit(p: vec3<f32>, h: RtHit, l: vec3<f32>, sun: vec3<f32>, irr: vec3<f32>) -> vec3<f32> {
  var direct = vec3<f32>(0.0);
  let nl = dot(h.n, l);
  if (nl > 0.0) {
    direct = sun * nl * rt_sun_visible(p, h.n, l, 0.0, vec2<f32>(0.0));
  }
  let diffuse = h.albedo * (1.0 - h.metal);
  return diffuse / 3.14159265359 * (direct + irr);
}

// 물이 1 m에 빛을 줄이는 정도 (water.wgsl sigma_of와 같다)
fn rt_water_sigma(color: vec3<f32>, clarity: f32) -> vec3<f32> {
  let base = 3.0 / max(clarity, 0.2);
  let lum = dot(color, vec3<f32>(0.2126, 0.7152, 0.0722));
  return base * (vec3<f32>(1.25) - color) / max(1.25 - lum, 0.05);
}

// 물 안에서 흩어져 나오는 빛 (water.wgsl scatter_light와 같다, open은 닿는 해빛 비율)
fn rt_water_scatter(color: vec3<f32>, l: vec3<f32>, sun: vec3<f32>, sky: vec3<f32>, open: f32) -> vec3<f32> {
  return color * (sky + sun * max(l.y, 0.0) * 0.5 * open) / 3.14159265359;
}

// 반사 광선이 본 수면: 하늘 반사 + 물 밑(광선 하나 더) × 흡수 + 산란. env_k는 하늘 환경광 세기
fn rt_shade_water(p: vec3<f32>, d: vec3<f32>, h: RtHit, l: vec3<f32>, sun: vec3<f32>, env_k: vec3<f32>) -> vec3<f32> {
  rt_see_water = false;
  let sky = max(sh_irradiance(vec3<f32>(0.0, 1.0, 0.0)), vec3<f32>(0.0)) * env_k;
  var body = rt_water_scatter(h.albedo, l, sun, sky, rt_sun_visible(p, h.n, l, 0.0, vec2<f32>(0.0)));
  let dd = refract(d, h.n, 1.0 / 1.33);
  let b = rt_trace(p - h.n * rt_bias(p), dd, h.water * 2.0, false);
  if (b.hit) {
    let tr = exp(-rt_water_sigma(h.albedo, h.water) * b.t);
    let q = p + dd * b.t;
    body = mix(body, rt_shade_hit(q, b, l, sun, max(sh_irradiance(b.n), vec3<f32>(0.0)) * env_k), tr);
  }
  let f = 0.02 + 0.98 * pow(1.0 - clamp(dot(h.n, -d), 0.0, 1.0), 5.0);
  return mix(body, env_radiance(reflect(d, h.n), 0.1) * env_k, f);
}
// ── rt end ──
