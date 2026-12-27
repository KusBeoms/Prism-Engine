// 하늘 배경 (C2 + C4a 218): 환경광(IBL)을 구운 것과 같은 하늘을 HDR 장면 타깃에 그린다. 그래서 반사에 비친 하늘과 보이는 하늘이 같다.
//   mode 0 간단: 해석적 하늘(engine/src/gfx/sky.cpp의 sky_radiance).
//   mode 1 물리: 하늘 보기 LUT(engine/src/gfx/atmosphere.cpp) × 해 조도. 지평선 아래는 땅 휘도.
//   mode 2 그림: 등장방형 HDR 그림 × 세기 (+y 둘레로 돌린다)
//   해 원반(간단·물리): 가장자리가 어둡고 붉다(주연 감광). 낮게 뜨면 아래쪽이 더 붉고, 대기 굴절로 위아래가 눌린다.
//     밤하늘을 끈 물리 하늘에서는 밤에 달빛 원반도 여기서 그린다
//   구름(켜면): 높이 cloud.y의 평면에 값 잡음 fbm을 깔고 덮인 정도로 자른다. 바람에 따라 흐른다. 해빛·하늘빛을 받는다.
// 그리기: 정점 버퍼 없이 정점 3개(화면을 덮는 삼각형). 깊이를 쓰지 않는다. 장면 패스보다 먼저 그린다.
// 입력: group(0) binding(0) 유니폼(256바이트), binding(1) 하늘 보기 LUT(64×64), binding(2) 쌍선형, binding(3) 하늘 그림.
// 출력: location 0 선형 HDR 색, 알파는 거리(하늘은 60000 m: TAA가 방향으로 다룬다).

struct Sky {
  inv_view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기)의 역
  sun_dir: vec4<f32>,          // xyz 해(밤에는 달) 쪽, w 하늘 세기(환경광 세기와 같다)
  zenith: vec4<f32>,           // 간단: rgb, w 달무리 지수 / 물리: rgb 해 조도(E)
  horizon: vec4<f32>,          // 간단: rgb, w 지평선 날카로움
  ground: vec4<f32>,           // 간단: rgb / 물리: rgb 땅 휘도, w 원반 안에서 고도에 따라 붉어지는 정도
  halo: vec4<f32>,             // 간단: rgb, w 원반 고도(rad)
  rect: vec4<f32>,             // 그리는 자리(픽셀): x, y, 너비, 높이
  mode: vec4<f32>,             // x 하늘 방식(0 간단, 1 물리, 2 그림), y 그림 돌림(바퀴), z 그림 세기, w 원반 반지름(rad, 0이면 없음)
  disc: vec4<f32>,             // rgb 해 원반 가운데 휘도, w 원반 방위(rad)
  cloud: vec4<f32>,            // x 덮인 정도 0..1, y 높이(m), z 짙기 0..1, w 1/덩어리 크기(1/m)
  cloud2: vec4<f32>,           // xy 구름 판 옮김(m, 눈 자리 + 바람), z 눈 높이(m), w 켜짐(1)
  cloud_sun: vec4<f32>,        // rgb 구름에 닿는 해(달)빛
  cloud_amb: vec4<f32>,        // rgb 구름에 닿는 하늘빛
}

@group(0) @binding(0) var<uniform> s: Sky;
@group(0) @binding(1) var lut: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var img: texture_2d<f32>;

const PI: f32 = 3.14159265359;
const LUT_W: f32 = 64.0;
const LUT_H: f32 = 64.0;

struct VsOut {
  @builtin(position) position: vec4<f32>,
}

@vertex
fn vs_main(@builtin(vertex_index) i: u32) -> VsOut {
  var out: VsOut;
  let p = vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u));
  out.position = vec4<f32>(p * 2.0 - 1.0, 0.0, 1.0);
  return out;
}

fn analytic(d: vec3<f32>) -> vec3<f32> {
  let y = d.y;
  var c: vec3<f32>;
  if (y >= 0.0) {
    c = mix(s.horizon.rgb, s.zenith.rgb, pow(y, s.horizon.w));
  } else {
    c = mix(s.horizon.rgb, s.ground.rgb, min(1.0, pow(-y, 0.35) * 1.4));
  }
  let k = pow(max(0.0, dot(d, s.sun_dir.xyz)), s.zenith.w) * smoothstep(-0.1, 0.15, s.sun_dir.y) * select(0.25, 1.0, y >= 0.0);
  return c + s.halo.rgb * k;
}

// atmosphere.cpp의 sky_view_uv와 같은 식 (LUT 칸 중심은 i/(W-1))
fn lut_uv(d: vec3<f32>) -> vec2<f32> {
  let l = asin(clamp(d.y, -1.0, 1.0));
  let v = 0.5 + 0.5 * sign(l) * sqrt(abs(l) / (PI * 0.5));
  let a = length(d.xz);
  let sl = length(s.sun_dir.xz);
  var c = 1.0;
  if (a > 1e-5 && sl > 1e-5) { c = dot(d.xz, s.sun_dir.xz) / (a * sl); }
  let u = acos(clamp(c, -1.0, 1.0)) / PI;
  return vec2<f32>((u * (LUT_W - 1.0) + 0.5) / LUT_W, (v * (LUT_H - 1.0) + 0.5) / LUT_H);
}

fn physical(d: vec3<f32>) -> vec3<f32> {
  let up = vec3<f32>(d.x, max(d.y, 0.0), d.z);
  let sky = textureSampleLevel(lut, lin, lut_uv(up), 0.0).rgb * s.zenith.rgb;
  if (d.y >= 0.0) { return sky; }
  return mix(sky, s.ground.rgb, min(1.0, -d.y * 8.0));
}

// sky.cpp의 equirect_uv와 같은 식
fn image(d: vec3<f32>) -> vec3<f32> {
  let u = fract(atan2(d.x, d.z) / (2.0 * PI) + 0.5 + s.mode.y);
  let v = acos(clamp(d.y, -1.0, 1.0)) / PI;
  return textureSampleLevel(img, lin, vec2<f32>(u, v), 0.0).rgb * s.mode.z;
}

// 256칸마다 되풀이되는 정수 해시 (값 잡음의 격자점)
fn hash(i: vec2<i32>) -> f32 {
  var h = u32(i.x & 255) * 374761393u + u32(i.y & 255) * 668265263u;
  h = (h ^ (h >> 13u)) * 1274126177u;
  return f32(h ^ (h >> 16u)) / 4294967295.0;
}

fn vnoise(p: vec2<f32>) -> f32 {
  let i = vec2<i32>(floor(p));
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  let a = hash(i);
  let b = hash(i + vec2<i32>(1, 0));
  let c = hash(i + vec2<i32>(0, 1));
  let e = hash(i + vec2<i32>(1, 1));
  return mix(mix(a, b, w.x), mix(c, e, w.x), w.y);
}

fn fbm(p0: vec2<f32>) -> f32 {
  var p = p0;
  var n = 0.0;
  var a = 0.5;
  for (var k = 0; k < 5; k++) {
    n += a * vnoise(p);
    p = p * 2.0 + vec2<f32>(17.0, 31.0);
    a *= 0.5;
  }
  return n / 0.96875;
}

// 구름: (구름 색, 덮는 정도)
fn clouds(d: vec3<f32>) -> vec4<f32> {
  if (s.cloud2.w < 0.5 || d.y <= 0.0) { return vec4<f32>(0.0); }
  let h = s.cloud.y - s.cloud2.z;
  if (h <= 0.0) { return vec4<f32>(0.0); }
  let t = h / max(d.y, 1e-3);
  let p = (d.xz * t + s.cloud2.xy) * s.cloud.w;
  let th = mix(0.85, 0.15, s.cloud.x);
  let n = fbm(p);
  let cover = smoothstep(th, th + 0.2, n) * s.cloud.z;
  // 해 쪽으로 조금 옮겨 다시 재면 그만큼 해빛이 가려진다
  let n2 = fbm(p + s.sun_dir.xz * 0.35);
  let lit = mix(0.35, 1.0, clamp(1.0 - (n2 - th) * 2.5, 0.0, 1.0));
  let fwd = 1.0 + 2.5 * pow(max(dot(d, s.sun_dir.xyz), 0.0), 8.0);
  let col = s.cloud_sun.rgb * (0.25 * lit * fwd) + s.cloud_amb.rgb;
  // 멀리 갈수록 구름 무늬는 흐려져 평균 덮임과 평균 색으로 이어진다 (지평선 쪽이 갑자기 맑아지지 않게)
  let near = smoothstep(0.02, 0.15, d.y) * exp(-t / 40000.0);
  let avg_a = smoothstep(0.15, 0.85, s.cloud.x) * s.cloud.z;
  let avg_col = s.cloud_sun.rgb * (0.25 * 0.6 * fwd) + s.cloud_amb.rgb;
  let a = mix(avg_a, cover, near) * smoothstep(0.0, 0.03, d.y);
  return vec4<f32>(mix(avg_col, col, near), a);
}

// 해 원반. px는 화소 하나의 각(rad)
fn disc(d: vec3<f32>, px: f32) -> vec3<f32> {
  let el = s.halo.w;
  let az = s.disc.w;
  let c = vec3<f32>(sin(az) * cos(el), sin(el), cos(az) * cos(el));
  if (dot(d, c) <= 0.0) { return vec3<f32>(0.0); }
  let o = d - c;  // 코사인은 f32로 이렇게 작은 각을 못 가른다
  let side = dot(o, vec3<f32>(-cos(az), 0.0, sin(az)));
  let up = dot(o, vec3<f32>(-sin(az) * sin(el), cos(el), -cos(az) * sin(el)));
  // 대기 굴절은 낮을수록 세서 지평선의 원반이 위아래로 0.83배로 눌린다
  let squash = mix(0.83, 1.0, smoothstep(0.0, 0.14, el));
  let r = length(vec2<f32>(side, up / squash)) / s.mode.w;
  let w = clamp(px / s.mode.w, 0.01, 1.0);
  let cover = (1.0 - smoothstep(1.0 - w, 1.0 + w, r)) * smoothstep(-px, px, d.y);
  if (cover <= 0.0) { return vec3<f32>(0.0); }
  // 주연 감광 (Hestroffer·Magnan 1998): 가장자리로 갈수록 어둡고 붉다
  let mu = sqrt(max(1.0 - r * r, 0.0004));
  let limb = pow(vec3<f32>(mu), vec3<f32>(0.4, 0.5, 0.65));
  let redden = exp(vec3<f32>(0.18, 0.41, 1.0) * s.ground.w * up);
  return s.disc.rgb * limb * redden * cover;
}

fn sky_color(d: vec3<f32>, px: f32) -> vec3<f32> {
  var c: vec3<f32>;
  let m = i32(s.mode.x + 0.5);
  if (m == 1) {
    c = physical(d);
  } else if (m == 2) {
    c = image(d);
  } else {
    c = analytic(d);
  }
  if (s.mode.w > 0.0) { c += disc(d, px); }
  let cl = clouds(d);
  return mix(c, cl.rgb, cl.a);
}

// 화면 점(NDC)을 지나는 시선 방향. 가까운 점과 먼 점을 되돌려 뺀다(원근·직교 둘 다 맞다).
fn view_dir(ndc: vec2<f32>) -> vec3<f32> {
  let a = s.inv_view_proj * vec4<f32>(ndc, 1.0, 1.0);
  let b = s.inv_view_proj * vec4<f32>(ndc, 1e-4, 1.0);
  return normalize(b.xyz / b.w - a.xyz / a.w);
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let uv = (in.position.xy - s.rect.xy) / s.rect.zw;
  let d = view_dir(vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0));
  let px = max(length(fwidth(d)) * 0.7, 1e-6);
  return vec4<f32>(sky_color(d, px) * s.sun_dir.w, 60000.0);
}
