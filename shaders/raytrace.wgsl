// 레이트레이싱 패스 (C6): 장면 BVH(binding 9~11)를 소프트웨어로 추적하는 화면 전체 패스 셋.
//   fs_probe   프로브 GI를 광선으로 굽는다 (DDGI 방식): 아틀라스 칸(프로브 j, 큐브 면 f, 텍셀)마다 프로브에서 광선 하나.
//              결과는 래스터로 굽던 것과 같은 큐브 면 아틀라스라 CPU가 같은 식(gfx::cube_irradiance_sh)으로 SH로 줄인다.
//              params.w가 1이면 닿은 곳에서 앞서 구운 프로브 조도를 읽어 여러 번 튕긴 빛이 된다.
//   fs_path    경로 추적: 화소마다 경로 하나 (카메라·빛이 그대로면 쌓인다).
//              재질: 확산(바탕색 × (1 − 금속도) × (1 − F))과 GGX 반사(F, 금속은 바탕색)를 F 무게로 골라 튕긴다.
//              물 면은 프레넬로 반사와 굴절을 골라 지나가고, 물 안에서는 간 길이만큼 흡수·산란한다. 물결은 멈춘 무늬다
//              (표본을 쌓는 동안 움직이지 않게).
//              바탕색과 거칠기·금속도는 광선 그림 아틀라스(binding 7)에서 닿은 곳 값을 읽는다. 해는 바로 잇기(그림자 광선), 하늘은 환경 지도.
//              전구·스포트·면광은 밝기 비율로 하나를 골라 바로 잇고, 빛나는 재질은 광선이 닿으면 더한다.
//              유리(투과 재질)는 프레넬로 비추거나 지나가고, 속이 찬 유리는 굴절한다.
//              반투명 재질(섞기)은 덮는 몫만큼의 확률로 닿고 나머지는 곧게 지나간다.
//   fs_pt_accum·fs_pt_moments  표본의 평균과 밝기 모멘트를 쌓는다
//   fs_pt_gbuf·fs_pt_albedo    잡티 거르기 길잡이 (법선·거리, 바탕색). 거울 속은 비친 면을 잡는다
//   fs_pt_variance·fs_pt_filter  평균의 분산만큼 거른다 (표본이 쌓이면 저절로 약해진다)
//   fs_resolve 쌓은(거른) 경로 추적 결과를 HDR 장면에 쓴다 (하늘에만 닿은 화소는 버려 하늘 패스 그림을 남긴다).
//   픽셀 GI (C6b): 화소마다 간접광을 광선으로 구한다 (반 해상도, 경로 추적의 첫 튕김과 같은 식)
//   fs_gi_gbuf     첫 닿음의 법선·거리 (광선으로, 래스터 G-버퍼 없이)
//   fs_gi_trace    그 자리에서 코사인 방향 광선 하나: 하늘이면 하늘 휘도, 닿으면 그 자리 빛(해 + 두 번째 튕김은 프로브 캐시)
//   fs_gi_temporal 지난 프레임 자리로 되짚어 쌓는다 (거리가 다르면 새로)
//   fs_gi_filter   à-trous 공간 필터 (법선·거리로 가장자리를 지킨다)
// 입력: binding(0) RtPass(동적 오프셋), binding(1) 환경 텍스처(pbr.wgsl과 같음), binding(2) 샘플러,
//       binding(3) 프로브 조도 SH (pbr.wgsl의 probe_map과 같음), binding(4) 지난 경로 추적 결과(RGBA16F) 또는 GI 입력,
//       binding(5)·(6) GI 입력 (지난 쌓음, G-버퍼), binding(7) 광선 그림 아틀라스 (gfx::RtAtlas, sRGB 8비트, 칸 64², 밉 7단),
//       binding(8) 프레임 유니폼(FrameLightBlock), binding(9~11) BVH, binding(12) 구름 그림자 지도.
// 출력: fs_probe 휘도(rgb), fs_path 표본 휘도(rgb) + 첫 닿음 거리(a, 하늘은 0), fs_resolve 휘도 + 거리.

struct RtPass {
  inv_view_proj: mat4x4<f32>,
  rect: vec4<f32>,       // 쓰는 자리 (px)
  sun_dir: vec4<f32>,    // xyz 해 쪽, w 해 원반 반각(rad)
  sun_color: vec4<f32>,  // rgb 해 복사 휘도
  env: vec4<f32>,        // rgb 하늘 환경광 세기 (하늘 광원 색 포함)
  params: vec4<f32>,     // x 쌓은 표본 수, y 튕김 수, z 잡음 씨앗, w 1이면 프로브 조도로 여러 번 튕김 (fs_resolve: 거른 그림)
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
  other: array<vec4<f32>, 15>,  // 반사·젖음·눈·물 (여기서는 안 쓴다)
  cloud0: vec4<f32>,  // 구름 그림자 지도 자리 (pbr.wgsl과 같음)
  cloud1: vec4<f32>,
}

fn probe_coef(idx: vec3<i32>, k: i32) -> vec3<f32> {
  let ny = i32(frame.probe1.y + 0.5);
  return textureLoad(probe_map, vec2<i32>(idx.x * 9 + k, idx.z * ny + idx.y), 0).rgb;
}

// 볼륨 밖이면 w = 0. 안이면 rgb 조도(세기 곱함), w = 1
// see: 프로브마다 광선을 쏘아 벽 너머(바깥·벽 속) 프로브를 뺀다. 하나도 안 보이면 w = -1
fn probe_irradiance(p: vec3<f32>, n: vec3<f32>, see: bool) -> vec4<f32> {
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
    if (see) {
      let far = length(dv);
      w = w - 0.01;  // 몫이 아주 작은 프로브는 재지 않는다 (0으로 이어져 경계가 안 보인다)
      if (w <= 0.0 || rt_trace(q, dv / max(far, 1e-4), far, true).hit) { continue; }
    }
    let ii = vec3<i32>(idx + 0.5);
    var e = vec3<f32>(0.0);
    for (var k = 0; k < 9; k = k + 1) { e += probe_coef(ii, k) * b[k]; }
    irr += w * e;
    sum += w;
  }
  if (sum <= 0.0) { return vec4<f32>(0.0, 0.0, 0.0, -1.0); }
  return vec4<f32>(max(irr / max(sum, 1e-5), vec3<f32>(0.0)) * frame.probe1.w, 1.0);
}

@group(0) @binding(8) var<uniform> frame: Frame;
@group(0) @binding(12) var cloud_map: texture_2d<f32>;  // 구름 그림자 지도 (r 해빛 비율)

// 구름 그림자: 해빛에 곱할 비율 (pbr.wgsl의 cloud_sun과 같다)
fn cloud_sun(p: vec3<f32>) -> f32 {
  if (frame.cloud0.z <= 0.0) { return 1.0; }
  let uv = (p.xz - frame.cloud0.xy * p.y + frame.cloud1.xy) * frame.cloud0.z + 0.5;
  if (any(uv < vec2<f32>(0.0)) || any(uv > vec2<f32>(1.0))) { return 1.0; }
  let s = textureSampleLevel(cloud_map, lin, uv, 0.0).r;
  return mix(s, frame.cloud0.w, clamp((p.y - frame.cloud1.z) * frame.cloud1.w, 0.0, 1.0));
}

// 두 번째로 닿은 곳의 조도: 앞서 구운 프로브가 있으면 그것(여러 번 튕김), 없으면 0
fn bounce_irradiance(p: vec3<f32>, n: vec3<f32>) -> vec3<f32> {
  if (u.params.w > 0.5) {
    let g = probe_irradiance(p, n, true);
    if (g.w > 0.5) { return g.rgb; }
  }
  return vec3<f32>(0.0);
}

fn srgb_decode(c: vec3<f32>) -> vec3<f32> {
  return select(pow((c + 0.055) / 1.055, vec3<f32>(2.4)), c / 12.92, c <= vec3<f32>(0.04045));
}

// 아틀라스 칸(32×32칸, 칸마다 64²)의 그 자리 값 ÷ 칸 평균(밉 6단 한 화소). 삼각형에는 평균을 곱한 값이 들어 있다
fn rt_tile_ratio(tile: u32, uv: vec2<f32>) -> vec3<f32> {
  let cell = vec2<f32>(f32(tile % 32u), f32(tile / 32u));
  let at = (cell + (vec2<f32>(0.5) + fract(uv) * 63.0) / 64.0) / 32.0;
  let c = srgb_decode(textureSampleLevel(rt_atlas, lin, at, 0.0).rgb);
  let m = srgb_decode(textureSampleLevel(rt_atlas, lin, (cell + vec2<f32>(0.5)) / 32.0, 6.0).rgb);
  return c / max(m, vec3<f32>(1e-3));
}

// 닿은 곳의 그림: 바탕색, 거칠기(G)·금속도(B)
fn rt_textured(h: RtHit) -> RtHit {
  var r = h;
  if (h.hit && h.tile != 0xffffu) {
    r.albedo = clamp(h.albedo * rt_tile_ratio(h.tile, h.uv), vec3<f32>(0.0), vec3<f32>(1.0));
  }
  if (h.hit && h.orm != 0u) {
    let k = rt_tile_ratio(h.orm - 1u, h.uv);
    r.rough = clamp(h.rough * k.g, 0.0, 1.0);
    r.metal = clamp(h.metal * k.b, 0.0, 1.0);
  }
  return r;
}

// 닿은 곳의 바탕색 그림 알파 (광선 아틀라스)
fn rt_tile_alpha(tx: vec4<f32>, tile: u32, b: vec2<f32>) -> f32 {
  let w = vec3<f32>(1.0 - b.x - b.y, b.x, b.y);
  let uv = unpack2x16float(bitcast<u32>(tx.x)) * w.x + unpack2x16float(bitcast<u32>(tx.y)) * w.y +
           unpack2x16float(bitcast<u32>(tx.z)) * w.z;
  let cell = vec2<f32>(f32(tile % 32u), f32(tile / 32u));
  let at = (cell + (vec2<f32>(0.5) + fract(uv) * 63.0) / 64.0) / 32.0;
  return textureSampleLevel(rt_atlas, lin, at, 0.0).a;
}

// 오려 내기 재질(잎·풀): 삼각형 칸 말(4번째 vec4의 w) 위 8비트가 문턱(0 끔). 닿은 곳 아틀라스 알파가 문턱보다
// 작으면 광선이 지나간다 (래스터의 discard와 같은 모양으로 G-버퍼·GI·경로 추적이 잎 사이를 본다).
// 반투명 재질은 그 8비트가 불투명도다: 알파 × 불투명도만큼의 확률로 닿는다 (표본을 쌓으면 섞은 그림이 된다)
fn rt_alpha_ok(ti: u32, b: vec2<f32>) -> bool {
  let tx = rt_tris[ti * 4u + 3u];
  let word = bitcast<u32>(tx.w);
  if ((word & RT_WATER_BIT) != 0u) { return rt_see_water; }
  if ((word & RT_GLASS_BIT) != 0u && !rt_see_glass) {
    if (rt_tinting) {
      let m = unpack4x8unorm(bitcast<u32>(rt_tris[ti * 4u + 1u].w));
      let c = unpack4x8unorm(bitcast<u32>(rt_tris[ti * 4u].w)).rgb * m.z;
      rt_tint = rt_tint * select(sqrt(c), c, m.w <= 0.0);  // 속이 찬 유리는 들어갈 때와 나올 때 반씩
    }
    return false;
  }
  let cut = (word >> 16u) & 0xffu;
  let tile = word & 0xffffu;
  let blend = (word & RT_BLEND_BIT) != 0u;
  var a = 1.0;
  if (tile == 0xffffu) {
    if (!blend) { return true; }
  } else {
    if (cut == 0u && !blend) { return true; }
    a = rt_tile_alpha(tx, tile, b);
  }
  if (!blend) { return a >= f32(cut) / 255.0; }
  a = a * f32(cut) / 255.0;
  if (rt_tinting && a < 0.99) {  // 그림자 광선: 덮지 않은 몫만 남기고 지나간다
    rt_tint = rt_tint * (1.0 - a);
    return false;
  }
  if (rt_blend != 0u) { return a > select(0.5, 0.99, rt_blend == 1u); }
  return rt_dither(ti, b) < a;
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
  // 닿은 곳 조도는 광선으로 잰다: 하늘 SH를 그대로 쓰면 막힌 실내 벽도 바깥처럼 밝아진다. 화소끼리 섞여 SH가 되므로 몇 개면 된다
  var rng: Rng;
  rng.s = pcg(u32(px.x) + pcg(u32(px.y) + pcg(u32(u.params.z))));
  let q = p + h.n * rt_bias(p);
  var irr = vec3<f32>(0.0);
  for (var i = 0u; i < 4u; i = i + 1u) {
    let d2 = rt_cosine(h.n, vec2<f32>(rnd(&rng), rnd(&rng)));
    let h2 = rt_trace_tex(q, d2, 1e6);
    if (!h2.hit) {
      irr += env_radiance(d2, 0.0) * u.env.rgb;
      continue;
    }
    let p2 = q + d2 * h2.t;
    irr += rt_shade_hit(p2, h2, u.sun_dir.xyz, u.sun_color.rgb, bounce_irradiance(p2, h2.n)) + rt_emit_soft(h2.emit) +
           rt_emit_soft(pt_lights(p2, h2.n, -d2, 1.0, h2.albedo * (1.0 - h2.metal), 1.0, vec3<f32>(0.0), &rng));
  }
  irr = irr * (PI / 4.0);
  return vec4<f32>(rt_shade_hit(p, h, u.sun_dir.xyz, u.sun_color.rgb, irr) + rt_emit_soft(h.emit) +
                   rt_emit_soft(pt_lights(p, h.n, -d, 1.0, h.albedo * (1.0 - h.metal), 1.0, vec3<f32>(0.0), &rng)), 1.0);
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

const LUM: vec3<f32> = vec3<f32>(0.2126, 0.7152, 0.0722);

// GGX 반사 (D·V·F). 해와 전구는 환경 지도에 없으므로 바로 잇기에서 이것으로 비춘다.
// 아주 매끈한 면의 반짝임은 표본 하나가 튀지 않게 거칠기를 받친다
fn pt_spec(n: vec3<f32>, v: vec3<f32>, l: vec3<f32>, nv: f32, rough: f32, f0: vec3<f32>) -> vec3<f32> {
  let nl = dot(n, l);
  if (nl <= 0.0) { return vec3<f32>(0.0); }
  let hv = normalize(v + l);
  let a = max(rough * rough, 0.02);
  let nh = clamp(dot(n, hv), 0.0, 1.0);
  let k = (nh * a * a - nh) * nh + 1.0;
  let vis = 0.5 / max(nl * sqrt(nv * nv * (1.0 - a * a) + a * a) + nv * sqrt(nl * nl * (1.0 - a * a) + a * a), 1e-5);
  let f = f0 + (vec3<f32>(1.0) - f0) * pow(1.0 - clamp(dot(l, hv), 0.0, 1.0), 5.0);
  return a * a / (PI * k * k) * vis * f;
}

// 광원 i에서 자리 at(면광은 면 위 한 점)까지 줄어드는 정도 (pbr.wgsl local_lights와 같은 식, 색은 안 곱함)
fn light_falloff(L: Light, to: vec3<f32>) -> f32 {
  let d2 = max(dot(to, to), 1e-4);
  let q = d2 / max(L.pos.w * L.pos.w, 1e-4);
  let w = clamp(1.0 - q * q, 0.0, 1.0);
  var att = w * w / max(d2, 0.01);
  let kind = u32(L.color.w + 0.5);
  let c = dot(-normalize(to), L.dir.xyz);
  if (kind == 1u) {
    let t = clamp((c - L.dir.w) / max(L.shape.x - L.dir.w, 1e-4), 0.0, 1.0);
    att = att * t * t;
  } else if (kind >= 3u) {
    att = att * max(c, 0.0);
  }
  return att;
}

// 빛 골라 쏘기: 광원마다 가림 없는 밝기를 어림해 그 비율로 하나를 고르고, 그 광원에만 그림자 광선을 쏜다
fn pt_lights(p: vec3<f32>, n: vec3<f32>, v: vec3<f32>, nv: f32, kd: vec3<f32>, rough: f32, f0: vec3<f32>,
             rng: ptr<function, Rng>) -> vec3<f32> {
  let count = min(u32(frame.info.x + 0.5), 128u);
  if (count == 0u) { return vec3<f32>(0.0); }
  var total = 0.0;
  var pick = 0u;
  var pw = 0.0;
  for (var i = 0u; i < count; i = i + 1u) {
    let L = frame.lights[i];
    var w = dot(L.color.rgb, LUM);
    if (u32(L.color.w + 0.5) == 2u) {
      w = w * max(dot(n, -L.dir.xyz), 0.0);
    } else {
      let to = L.pos.xyz - p;
      // 면광은 가운데가 면 뒤에 있어도 한쪽이 앞에 있을 수 있어 조금 남긴다
      w = w * light_falloff(L, to) * max(dot(n, normalize(to)), select(0.0, 0.1, L.color.w > 2.5));
    }
    if (w <= 0.0) { continue; }
    total += w;
    if (rnd(rng) * total < w) {
      pick = i;
      pw = w;
    }
  }
  if (total <= 0.0) { return vec3<f32>(0.0); }
  let L = frame.lights[pick];
  let kind = u32(L.color.w + 0.5);
  let gain = total / pw;
  if (kind == 2u) {
    let l = -L.dir.xyz;
    let vis = rt_sun_visible(p, n, l, 0.0, vec2<f32>(0.0));
    return (kd / PI + pt_spec(n, v, l, nv, rough, f0)) * L.color.rgb * max(dot(n, l), 0.0) * vis * gain;
  }
  var at = L.pos.xyz;
  if (kind >= 3u) {
    let up = cross(L.dir.xyz, L.right.xyz);
    var q = vec2<f32>(rnd(rng), rnd(rng));
    if (kind == 4u) {
      q = L.shape.y * sqrt(q.x) * vec2<f32>(cos(6.28318530718 * q.y), sin(6.28318530718 * q.y));
    } else {
      q = (q * 2.0 - vec2<f32>(1.0)) * L.shape.yz;
    }
    at = at + L.right.xyz * q.x + up * q.y;
  }
  let o = p + n * rt_bias(p);
  let to = at - o;
  let dist = length(to);
  let l = to / max(dist, 1e-5);
  let nl = dot(n, l);
  let att = light_falloff(L, to);
  if (nl <= 0.0 || att <= 0.0) { return vec3<f32>(0.0); }
  // 전구 알이나 등갓이 제 빛을 막지 않게 끝 5 cm는 보지 않는다
  var see = vec3<f32>(1.0);
  if (dist > 0.06) { see = rt_visible(o, l, dist - 0.05); }
  return (kd / PI + pt_spec(n, v, l, nv, rough, f0)) * L.color.rgb * nl * att * gain * see;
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
  let lum = LUM;
  var b = 0u;        // 보통 튕김
  let sky = max(sh_irradiance(vec3<f32>(0.0, 1.0, 0.0)), vec3<f32>(0.0)) * u.env.rgb;
  var medium = u.medium;  // 지금 지나는 물 (w 0이면 공기)
  var open = 1.0;         // 그 물에 들어온 자리의 해빛 비율
  var waters = 0u;        // 수면을 지난 수
  var glasses = 0u;       // 유리 면을 만난 수
  var mirrors = 0u;  // 거울 튕김 (매끈한 금속): 따로 세어 마주 본 거울 속 겹을 깊이 따라간다
  loop {
    if (b > bounces) { break; }
    rt_see_water = waters < 8u;
    rt_see_glass = glasses < 16u;  // 그보다 겹치면 그냥 지나간다
    let h = rt_trace_tex(o, d, 1e6);
    rt_see_water = false;
    rt_see_glass = false;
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
      // 첫 광선이 하늘에 닿은 표본도 더한다: 가장자리 화소가 하늘과 고르게 섞인다 (하늘뿐인 화소는 풀기에서 버린다)
      radiance += thr * env_radiance(d, 0.0) * select(vec3<f32>(1.0), u.env.rgb, b > 0u || mirrors > 0u || waters > 0u);
      break;
    }
    let p = o + d * h.t;
    if (first <= 0.0) { first = h.t; }
    if (h.water > 0.0) {
      let wn = water_normal(p, h.n, h.slope);
      let eta = select(1.33, 1.0 / 1.33, h.front);
      let rf = refract(d, wn, eta);
      let fr = select(1.0, fresnel_dielectric(clamp(dot(wn, -d), 0.0, 1.0), eta), dot(rf, rf) > 1e-6);
      let vis = rt_sun_light(p, select(-h.n, h.n, h.front), l, u.sun_dir.w, vec2<f32>(rnd(&rng), rnd(&rng))).y;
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
    if (h.glass > 0.0 && rnd(&rng) < h.glass) {
      // 유리: 프레넬 몫만큼 비추고 나머지는 지나간다. 얇은 판은 곧게(앞뒤 두 면의 반사를 합친다), 속이 찬 유리는 꺾여서
      glasses = glasses + 1u;
      let thin = h.ior <= 0.0;
      // 해와 전구는 환경에 없으므로 겉면의 반짝임을 따로 더한다
      if (h.front || thin) {
        let gv = clamp(dot(h.n, -d), 1e-4, 1.0);
        let f0 = vec3<f32>(select(pow((h.ior - 1.0) / (h.ior + 1.0), 2.0), 0.04, thin));
        let gl = dot(h.n, l);
        if (gl > 0.0) {
          let vis = rt_sun_light(p, h.n, l, u.sun_dir.w, vec2<f32>(rnd(&rng), rnd(&rng)));
          radiance += thr * pt_spec(h.n, -d, l, gv, h.rough, f0) * u.sun_color.rgb * gl * vis;
        }
        radiance += thr * rt_emit_soft(pt_lights(p, h.n, -d, gv, vec3<f32>(0.0), h.rough, f0, &rng));
      }
      radiance += thr * select(h.emit, rt_emit_soft(h.emit), b > 0u);
      var gn = h.n;
      if (h.rough > 0.04) {  // 뿌연 유리: GGX 반쪽 벡터
        let a = h.rough * h.rough;
        let u2 = rnd(&rng);
        let ct = sqrt((1.0 - u2) / (1.0 + (a * a - 1.0) * u2));
        let st = sqrt(max(1.0 - ct * ct, 0.0));
        let ph = 6.28318530718 * rnd(&rng);
        let m = normalize(rt_basis(h.n) * vec3<f32>(st * cos(ph), st * sin(ph), ct));
        if (dot(m, -d) > 0.0) { gn = m; }
      }
      let ior = select(h.ior, 1.5, thin);
      let eta = select(ior, 1.0 / ior, h.front || thin);
      var fr = fresnel_dielectric(clamp(dot(gn, -d), 0.0, 1.0), eta);
      if (thin) { fr = 2.0 * fr / (1.0 + fr); }
      let step_off = 0.0005 + 0.00005 * length(p);  // 얇은 병 벽도 건너뛰지 않을 만큼만
      if (rnd(&rng) < fr) {
        d = reflect(d, gn);
        if (dot(d, h.n) <= 0.0) { d = reflect(d, h.n); }
        o = p + h.n * step_off;
      } else {
        if (thin) {
          let r = reflect(d, gn);
          let through = r - 2.0 * dot(r, h.n) * h.n;
          if (dot(through, h.n) < 0.0) { d = through; }
          thr = thr * h.albedo;
        } else {
          let t = refract(d, gn, eta);
          if (dot(t, h.n) < 0.0) { d = normalize(t); }
          if (!h.front) { thr = thr * h.albedo; }  // 유리 색은 나올 때 한 번
        }
        o = p - h.n * step_off;
      }
      if (max(max(thr.x, thr.y), thr.z) < 1e-3) { break; }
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
    radiance += thr * select(h.emit, rt_emit_soft(h.emit), b > 0u);
    // 반사(F, 금속은 바탕색)와 확산을 무게로 나눈다
    let nv = clamp(dot(h.n, -d), 1e-4, 1.0);
    let f0 = mix(vec3<f32>(0.04), h.albedo, h.metal);
    let fr = f0 + (vec3<f32>(1.0) - f0) * pow(1.0 - nv, 5.0);
    let kd = h.albedo * (1.0 - h.metal) * (vec3<f32>(1.0) - fr);
    let ls = dot(fr, lum);
    let ps = clamp(ls / max(ls + dot(kd, lum), 1e-4), 0.0, 1.0);
    let nl = dot(h.n, l);
    if (nl > 0.0) {
      var vis = rt_sun_light(p, h.n, l, u.sun_dir.w, vec2<f32>(rnd(&rng), rnd(&rng)));
      if (medium.w > 0.0 && vis.x > 0.0) {
        // 해빛도 수면까지 물속을 지나온다 (굴절은 넘긴다)
        rt_see_water = true;
        let s = rt_trace(p + h.n * rt_bias(p), l, 1e4, false);
        rt_see_water = false;
        if (s.water > 0.0) { vis = exp(-rt_water_sigma(medium.rgb, medium.w) * s.t) * cloud_sun(p); }
      }
      radiance += thr * (kd / PI + pt_spec(h.n, -d, l, nv, h.rough, f0)) * u.sun_color.rgb * nl * vis;
    }
    let direct = pt_lights(p, h.n, -d, nv, kd, h.rough, f0, &rng);
    radiance += thr * select(direct, rt_emit_soft(direct), b > 0u);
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
  // 0/0이 하나라도 섞이면 쌓은 그림이 영영 까매진다
  if (!all(radiance >= vec3<f32>(0.0)) || !all(radiance < vec3<f32>(6e4))) { radiance = vec3<f32>(0.0); }
  // 전구 필라멘트처럼 화면 흰색의 수천 배인 표본은 묶는다: 그대로 두면 번짐이 화면을 덮는다
  radiance = radiance * min(1.0, 40.0 / max(dot(radiance, LUM), 1e-4));
  return vec4<f32>(radiance, first);
}

// ── 경로 추적 쌓기와 잡티 걸러내기 ──
// 화소마다 표본의 평균과 분산을 쌓고, 평균의 분산만큼만 이웃과 섞는다 (à-trous). 표본이 쌓여 분산이 0으로 가면
// 저절로 거르지 않은 그림이 된다. 바탕색을 나눠 놓고 거르므로 그림 무늬는 흐려지지 않는다.

// 쌓는 그림은 16비트 실수(가수 10비트)다. 표본이 많아지면 한 번에 바뀌는 양이 한 칸보다 작아져 버려지므로
// (어두운 곳이 더 어두워지고 층이 진다), 칸 사이 값은 그 비율의 확률로 올린다: 평균이 치우치지 않는다.
fn pt_half(v: vec4<f32>, ip: vec2<i32>) -> vec4<f32> {
  var rng: Rng;
  rng.s = pcg(u32(ip.x) + pcg(u32(ip.y) + pcg(u32(u.params.z) ^ 0x5bd1e995u)));
  let r = vec4<f32>(rnd(&rng), rnd(&rng), rnd(&rng), rnd(&rng));
  // 한 칸 크기는 지수 비트에서 바로 얻는다. exp2·log2는 GPU에 따라 정확한 2의 거듭제곱이 아니어서,
  // 조금 작게 나오면 16비트로 저장할 때 매번 한 칸씩 깎인다
  let ulp = bitcast<vec4<f32>>((bitcast<vec4<u32>>(max(v, vec4<f32>(6.2e-5))) & vec4<u32>(0x7f800000u)) - vec4<u32>(10u << 23u));
  return floor(v / ulp + r) * ulp;
}

// 평균: accum 지난 평균, tex_b 이번 표본. a는 첫 닿음 거리 (하늘에만 닿았으면 0)
@fragment
fn fs_pt_accum(in: VsOut) -> @location(0) vec4<f32> {
  let ip = vec2<i32>(in.position.xy - u.rect.xy);
  let cur = textureLoad(tex_b, ip, 0);
  if (u.params.x < 0.5) { return cur; }
  let prev = textureLoad(accum, ip, 0);
  return vec4<f32>(pt_half(mix(prev, cur, 1.0 / (u.params.x + 1.0)), ip).rgb, max(prev.a, cur.a));
}

// 밝기의 평균(x)과 제곱 평균(y)
@fragment
fn fs_pt_moments(in: VsOut) -> @location(0) vec4<f32> {
  let ip = vec2<i32>(in.position.xy - u.rect.xy);
  let y = min(dot(textureLoad(tex_b, ip, 0).rgb, LUM), 200.0);
  let m = vec4<f32>(y, y * y, 0.0, 1.0);
  if (u.params.x < 0.5) { return m; }
  return vec4<f32>(pt_half(mix(textureLoad(accum, ip, 0), m, 1.0 / (u.params.x + 1.0)), ip).xy, 0.0, 1.0);
}

// 길잡이: 화소 가운데 광선이 닿은 곳. 거울은 따라가서 그 속에 보이는 면을 잡는다 (거울 속 모서리도 지킨다)
fn pt_guide(dir: vec3<f32>) -> RtHit {
  var o = vec3<f32>(0.0);
  var d = dir;
  var tint = vec3<f32>(1.0);
  var dist = 0.0;
  var h: RtHit;
  for (var i = 0u; i < 5u; i = i + 1u) {
    rt_see_water = true;
    rt_see_glass = true;
    h = rt_trace_tex(o, d, 1e6);
    rt_see_water = false;
    rt_see_glass = false;
    if (!h.hit) { break; }
    dist = dist + h.t;
    if (h.glass > 0.5) {
      if (h.ior > 0.0 || h.rough > 0.3) { break; }  // 꺾이거나 뿌연 유리: 겉면을 길잡이로
      tint = tint * h.albedo;
      o = o + d * (h.t + 0.001);
      continue;
    }
    if (!(h.metal > 0.5 && h.rough < 0.15) || h.water > 0.0) { break; }
    tint = tint * h.albedo;
    let p = o + d * h.t;
    d = reflect(d, h.n);
    o = p + h.n * rt_bias(p);
  }
  h.t = dist;
  if (!h.hit || h.water > 0.0 || h.glass > 0.5) { h.albedo = vec3<f32>(1.0); }  // 거울 속 하늘, 수면
  h.albedo = h.albedo * tint;
  return h;
}

@fragment
fn fs_pt_gbuf(in: VsOut) -> @location(0) vec4<f32> {
  rt_blend = 2u;
  let h = pt_guide(pixel_dir(in.position.xy - u.rect.xy));
  if (h.t <= 0.0) { return vec4<f32>(0.0); }
  return vec4<f32>(select(vec3<f32>(0.0, 0.0, 1.0), h.n, h.hit), h.t);
}

@fragment
fn fs_pt_albedo(in: VsOut) -> @location(0) vec4<f32> {
  // 표본과 같은 자리를 보고 평균낸다: 화소보다 가는 무늬와 가장자리가 계단지지 않는다
  let local = in.position.xy - u.rect.xy;
  let pix = vec2<u32>(local);
  var rng: Rng;
  rng.s = pcg(pix.x + pcg(pix.y + pcg(u32(u.params.z))));
  let jitter = vec2<f32>(rnd(&rng), rnd(&rng));
  let h = pt_guide(screen_dir(floor(local) + jitter));
  // 유전체도 4%쯤은 비추므로 까만 면에서 나누기가 튀지 않게 받친다
  let c = vec4<f32>(max(h.albedo, vec3<f32>(0.04)), 1.0);
  if (u.params.x < 0.5) { return c; }
  return mix(textureLoad(accum, vec2<i32>(local), 0), c, 1.0 / (u.params.x + 1.0));
}

// 거르기 준비: rgb = 평균 ÷ 바탕색, a = 그 밝기 평균의 분산. accum 평균, tex_b 밝기 모멘트, tex_c 바탕색
@fragment
fn fs_pt_variance(in: VsOut) -> @location(0) vec4<f32> {
  let ip = vec2<i32>(in.position.xy - u.rect.xy);
  let size = vec2<i32>(u.rect.zw);
  let c = textureLoad(accum, ip, 0);
  if (c.a <= 0.0) { return vec4<f32>(0.0); }
  let alb = textureLoad(tex_c, ip, 0).rgb;
  let al = max(dot(alb, LUM), 0.02);
  let n = u.params.x + 1.0;  // 쌓은 표본 수
  let m = textureLoad(tex_b, ip, 0);
  var lit = c.rgb / alb;
  let y = dot(lit, LUM);
  var v = max(m.y - m.x * m.x, 0.0) / (al * al) / max(n - 1.0, 1.0);
  // 표본이 적으면 화소 하나의 분산은 믿을 수 없다: 이웃의 흩어짐으로 받친다. 이웃보다 홀로 튀는 화소는 누른다
  if (n < 256.0) {
    var s1 = 0.0;
    var s2 = 0.0;
    var cnt = 0.0;
    var top = 0.0;
    for (var j = -1; j <= 1; j = j + 1) {
      for (var i = -1; i <= 1; i = i + 1) {
        if (i == 0 && j == 0) { continue; }
        let q = clamp(ip + vec2<i32>(i, j), vec2<i32>(0), size - 1);
        let cq = textureLoad(accum, q, 0);
        if (cq.a <= 0.0) { continue; }
        let yq = dot(cq.rgb / textureLoad(tex_c, q, 0).rgb, LUM);
        s1 += yq;
        s2 += yq * yq;
        cnt += 1.0;
        top = max(top, yq);
      }
    }
    if (cnt > 0.0) {
      let sv = max(s2 / cnt - (s1 / cnt) * (s1 / cnt), 0.0);
      v = mix(max(v, sv), v, smoothstep(32.0, 256.0, n));
      if (y > top && v > 0.01 * y * y) {
        lit = lit * (top / max(y, 1e-6));
        v = min(v, max(sv, 1e-6) * 2.0);
      }
    }
  }
  return vec4<f32>(lit, v);
}

// à-trous 5×5, 간격 params.y. accum rgb 조명 + a 분산, tex_c 길잡이(법선·거리)
@fragment
fn fs_pt_filter(in: VsOut) -> @location(0) vec4<f32> {
  let local = in.position.xy - u.rect.xy;
  let ip = vec2<i32>(local);
  let c0 = textureLoad(accum, ip, 0);
  let g0 = textureLoad(tex_c, ip, 0);
  if (g0.w <= 0.0) { return c0; }
  let size = vec2<i32>(u.rect.zw);
  let step = i32(u.params.y);
  // 분산은 3×3으로 고르게 본다 (화소 하나의 분산이 우연히 작아도 잡티로 남지 않게)
  var var0 = 0.0;
  for (var j = -1; j <= 1; j = j + 1) {
    for (var i = -1; i <= 1; i = i + 1) {
      let q = clamp(ip + vec2<i32>(i, j), vec2<i32>(0), size - 1);
      var0 += textureLoad(accum, q, 0).a / f32((1 + abs(i)) * (1 + abs(j))) * 0.25;
    }
  }
  let sigma = 4.0 * sqrt(max(var0, 0.0)) + 1e-4;
  let l0 = dot(c0.rgb, LUM);
  let ray = pixel_dir(local);
  let p0 = ray * g0.w;
  // 화소 하나의 크기만큼은 같은 평면으로 본다
  let px = length(pixel_dir(local + vec2<f32>(1.0, 0.0)) - ray) * g0.w;
  let tol = 0.004 * g0.w + 2.0 * px * f32(step) * 0.5;
  var k = array<f32, 3>(0.375, 0.25, 0.0625);
  var sum = c0 * vec4<f32>(vec3<f32>(k[0] * k[0]), k[0] * k[0] * k[0] * k[0]);
  var w1 = k[0] * k[0];
  for (var dy = -2; dy <= 2; dy = dy + 1) {
    for (var dx = -2; dx <= 2; dx = dx + 1) {
      if (dx == 0 && dy == 0) { continue; }
      let q = ip + vec2<i32>(dx, dy) * step;
      if (any(q < vec2<i32>(0)) || any(q >= size)) { continue; }
      let g = textureLoad(tex_c, q, 0);
      if (g.w <= 0.0) { continue; }
      let c = textureLoad(accum, q, 0);
      let p = pixel_dir(vec2<f32>(q)) * g.w;
      let wn = pow(max(dot(g.xyz, g0.xyz), 0.0), 64.0);
      let wp = exp(-abs(dot(p - p0, g0.xyz)) / tol);
      let wl = exp(-abs(dot(c.rgb, LUM) - l0) / sigma);
      let w = k[abs(dx)] * k[abs(dy)] * wn * wp * wl;
      sum += c * vec4<f32>(vec3<f32>(w), w * w);
      w1 += w;
    }
  }
  return vec4<f32>(sum.rgb / w1, sum.a / (w1 * w1));
}

// ── 픽셀 GI (C6b) ──
// 화소(쓰는 자리 기준) 가운데로 가는 카메라 상대 방향
fn pixel_dir(local: vec2<f32>) -> vec3<f32> {
  return screen_dir(floor(local) + 0.5);
}

fn screen_dir(at: vec2<f32>) -> vec3<f32> {
  let ndc = vec2<f32>(at.x / u.rect.z * 2.0 - 1.0, 1.0 - at.y / u.rect.w * 2.0);
  let far = u.inv_view_proj * vec4<f32>(ndc, 0.5, 1.0);
  return normalize(far.xyz / far.w);
}

@fragment
fn fs_gi_gbuf(in: VsOut) -> @location(0) vec4<f32> {
  let d = pixel_dir(in.position.xy - u.rect.xy);
  rt_blend = 1u;  // 비치는 면은 지나 그 뒤의 불투명한 면을 잡는다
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
      e2 = (rt_shade_hit(q2, h2, u.sun_dir.xyz, u.sun_color.rgb, vec3<f32>(0.0)) + rt_emit_soft(h2.emit) +
            rt_emit_soft(pt_lights(q2, h2.n, -d2, 1.0, h2.albedo * (1.0 - h2.metal), 1.0, vec3<f32>(0.0), &rng))) * PI;
    }
    l = rt_shade_hit(q, h, u.sun_dir.xyz, u.sun_color.rgb, e2) + rt_emit_soft(h.emit) +
        rt_emit_soft(pt_lights(q, h.n, -d, 1.0, h.albedo * (1.0 - h.metal), 1.0, vec3<f32>(0.0), &rng));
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
  let ip = vec2<i32>(in.position.xy - u.rect.xy);
  let c = textureLoad(accum, ip, 0);
  if (c.a <= 0.0) { discard; }
  if (u.params.w > 0.5) {  // 거른 조명 × 바탕색 (tex_b, tex_c)
    return vec4<f32>(textureLoad(tex_b, ip, 0).rgb * textureLoad(tex_c, ip, 0).rgb, c.a);
  }
  return c;
}

// ── rt begin: 레이트레이싱 (C6). pbr.wgsl·material.wgsl·raytrace.wgsl에 똑같이 들어 있다 (시험이 같은지 본다) ──
// engine/include/prism/gfx/raytrace.hpp의 GPU 배치(두 층 BVH)를 읽어 광선을 소프트웨어로 추적한다.
// 하드웨어 광선 추적 확장 없이 Vulkan(MoltenVK 포함)과 WebGPU에서 똑같이 돈다. 위치는 모두 카메라 상대.
// 광선 질의(VK_KHR_ray_query)를 받는 장치에서는 같은 원문에서 만든 하드웨어 판이 rt_trace의 순회만 대신한다.
@group(0) @binding(9) var<storage, read> rt_nodes: array<vec4<f32>>;
@group(0) @binding(10) var<storage, read> rt_tris: array<vec4<f32>>;
@group(0) @binding(11) var<storage, read> rt_top: array<vec4<f32>>;

// 물 면을 볼지: 보통 광선(그림자·가림·GI)은 물을 지나가고, 반사와 경로 추적 광선만 켜고 쏜다 (rt_alpha_ok가 본다)
var<private> rt_see_water: bool = false;
const RT_WATER_BIT: u32 = 0x1000000u;
// 유리도 보통 광선은 지나간다 (창 안으로 해와 하늘빛이 든다). 경로 추적의 보는 광선만 켜고 쏜다
var<private> rt_see_glass: bool = false;
const RT_GLASS_BIT: u32 = 0x2000000u;
// 반투명 재질(섞기)을 광선이 어떻게 보나: 0 덮는 몫만큼의 확률로 닿음, 1 다 덮은 곳만 닿음 (픽셀 GI), 2 반 넘게 덮은 곳만 닿음 (거르기 길잡이)
var<private> rt_blend: u32 = 0u;
const RT_BLEND_BIT: u32 = 0x4000000u;
// 색유리: 그림자 광선이 지나온 유리의 색을 곱해 모은다 (rt_visible만 켠다, rt_alpha_ok가 곱한다)
var<private> rt_tinting: bool = false;
var<private> rt_tint: vec3<f32> = vec3<f32>(1.0);

struct RtHit {
  hit: bool,
  t: f32,
  n: vec3<f32>,       // 월드 법선 (광선 쪽으로 뒤집음)
  albedo: vec3<f32>,  // 선형 바탕색 (그림이 있으면 그 칸 평균을 곱한 값)
  rough: f32,
  metal: f32,
  uv: vec2<f32>,      // 닿은 곳의 그림 좌표 (재질 되풀이 곱함)
  tile: u32,          // 광선 그림 아틀라스 칸 (0xffff 없음)
  orm: u32,           // 거칠기·금속도 그림의 아틀라스 칸 + 1 (0 없음). rough·metal은 그 칸 평균을 곱한 값
  water: f32,         // 물 면이면 보이는 깊이(m), 아니면 0. albedo는 깊은 물 색
  slope: f32,         // 물 면: 물결 기울기 (0..1)
  front: bool,        // 앞면(물은 위쪽)에 닿았다
  emit: vec3<f32>,    // 스스로 내는 빛 (선형, 물 면은 0)
  glass: f32,         // 유리가 빛을 보내는 몫 (0 불투명)
  ior: f32,           // 유리 굴절률 (0이면 얇은 판)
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

// 반투명 면에 닿을지 정하는 0..1 난수: 광선이 닿은 자리와 프레임마다 다르다 (씨앗을 넘겨받지 않아도 된다)
fn rt_dither(ti: u32, b: vec2<f32>) -> f32 {
  var h = (bitcast<u32>(b.x) * 747796405u) ^ (bitcast<u32>(b.y) * 2891336453u) ^ (ti * 277803737u + u32(frame.rt0.w) * 26699u);
  h = ((h >> ((h >> 28u) + 4u)) ^ h) * 277803737u;
  return f32(((h >> 22u) ^ h) >> 8u) / 16777216.0;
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
  h.orm = 0u;
  h.water = 0.0;
  h.slope = 0.0;
  h.front = true;
  h.emit = vec3<f32>(0.0);
  h.glass = 0.0;
  h.ior = 0.0;
  let head = rt_top[0];
  let tlas = bitcast<u32>(head.x);
  if (tlas == 0u) { return h; }
  let ibase = bitcast<u32>(head.z);
  var best_tri = 0u;
  var best_inst = 0u;
  var best_b = vec2<f32>(0.0);
  // ── rt sw begin (하드웨어 광선 질의 판은 여기부터 rt sw end까지를 rt_query.inc.wgsl로 바꾼다)
  let inv = rt_inv(d);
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
      // 가까운 아이부터: 먼저 닿은 거리가 먼 상자를 통째로 거른다
      let t0 = rt_box(rt_top[1u + a * 2u], rt_top[2u + a * 2u], o, inv, h.t);
      let t1 = rt_box(rt_top[3u + a * 2u], rt_top[4u + a * 2u], o, inv, h.t);
      let near = select(a, a + 1u, t1 < t0);
      if (max(t0, t1) < h.t && sp < 24u) {
        st[sp] = a + a + 1u - near;
        sp = sp + 1u;
      }
      if (min(t0, t1) < h.t && sp < 24u) {
        st[sp] = near;
        sp = sp + 1u;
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
          let t0 = rt_box(rt_nodes[ba * 2u], rt_nodes[ba * 2u + 1u], lo3, linv, h.t);
          let t1 = rt_box(rt_nodes[ba * 2u + 2u], rt_nodes[ba * 2u + 3u], lo3, linv, h.t);
          let near = select(ba, ba + 1u, t1 < t0);
          if (max(t0, t1) < h.t && bp < 40u) {
            bs[bp] = ba + ba + 1u - near;
            bp = bp + 1u;
          }
          if (min(t0, t1) < h.t && bp < 40u) {
            bs[bp] = near;
            bp = bp + 1u;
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
  // ── rt sw end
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
    } else {
      let em = bitcast<u32>(e2.w);  // 8비트 셋 + 함께 쓰는 지수 (gfx::rt_pack_emission)
      if (em != 0u) { h.emit = vec3<f32>(vec3<u32>(em, em >> 8u, em >> 16u) & vec3<u32>(255u)) / 255.0 * exp2(f32(em >> 24u) - 64.0); }
      if ((bitcast<u32>(tx.w) & RT_GLASS_BIT) != 0u) {
        h.glass = m.z;
        h.ior = select(0.0, 1.0 + (m.w * 255.0 - 1.0) / 254.0 * 1.5, m.w > 0.0);
      } else {
        h.orm = bitcast<u32>(e1.w) >> 16u;
      }
    }
    if (h.tile != 0xffffu || h.orm != 0u) {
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

// o에서 d 쪽 far까지 빛이 지나오는 몫: 막히면 0, 유리만 있으면 그 색
fn rt_visible(o: vec3<f32>, d: vec3<f32>, far: f32) -> vec3<f32> {
  rt_tint = vec3<f32>(1.0);
  rt_tinting = true;
  let hit = rt_trace(o, d, far, true).hit;
  rt_tinting = false;
  return select(rt_tint, vec3<f32>(0.0), hit);
}

// 해 쪽이 열려 있으면 1 (cone > 0이면 해 원반 안에서 흔든다: 부드러운 그림자, TAA가 섞는다)
fn rt_sun_visible(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>, cone: f32, u: vec2<f32>) -> vec3<f32> {
  var dir = l;
  if (cone > 0.0) {
    let r = tan(cone) * sqrt(u.x);
    let phi = 6.28318530718 * u.y;
    let bt = rt_basis(l);
    dir = normalize(l + bt[0] * (r * cos(phi)) + bt[1] * (r * sin(phi)));
  }
  let o = p + n * rt_bias(p);
  return rt_visible(o, dir, 1e6);
}

// 그 자리에 닿는 해빛 비율: 그림자 광선 × 구름 그림자
fn rt_sun_light(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>, half_angle: f32, u: vec2<f32>) -> vec3<f32> {
  return rt_sun_visible(p, n, l, half_angle, u) * cloud_sun(p);
}

// 광선이 닿은 곳의 빛 (해 + 하늘 환경광, 디퓨즈만). irr는 그 자리 조도(프로브나 하늘 SH, 세기 곱함)
fn rt_shade_hit(p: vec3<f32>, h: RtHit, l: vec3<f32>, sun: vec3<f32>, irr: vec3<f32>) -> vec3<f32> {
  var direct = vec3<f32>(0.0);
  let nl = dot(h.n, l);
  if (nl > 0.0) {
    direct = sun * nl * rt_sun_light(p, h.n, l, 0.0, vec2<f32>(0.0));
  }
  let diffuse = h.albedo * (1.0 - h.metal);
  return diffuse / 3.14159265359 * (direct + irr);
}

// 흩어진 광선이 닿은 곳의 센 빛을 묶는다: 전구 알처럼 작고 센 면(그런 빛은 광원 노드가 맡는다)과
// 광원에 바싹 붙은 면은 드물게 맞아 흰 점과 얼룩으로 튄다
fn rt_emit_soft(e: vec3<f32>) -> vec3<f32> {
  return e * min(1.0, 2.0 / max(max(e.r, max(e.g, e.b)), 1e-4));
}

// 닿은 곳의 조도를 코사인 광선 하나로 (하늘이 보이면 하늘, 막히면 그 면의 빛): 프로브가 없는 실내가 하늘빛으로 밝아지지 않게
fn rt_irradiance(p: vec3<f32>, n: vec3<f32>, l: vec3<f32>, sun: vec3<f32>, env_k: vec3<f32>, u: vec2<f32>) -> vec3<f32> {
  let o = p + n * rt_bias(p);
  let d = rt_cosine(n, u);
  let h = rt_trace(o, d, 1e4, false);
  if (!h.hit) { return env_radiance(d, 0.6) * env_k * 3.14159265359; }
  return (rt_shade_hit(o + d * h.t, h, l, sun, vec3<f32>(0.0)) + rt_emit_soft(h.emit)) * 3.14159265359;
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
  var body = rt_water_scatter(h.albedo, l, sun, sky, rt_sun_light(p, h.n, l, 0.0, vec2<f32>(0.0)).y);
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
