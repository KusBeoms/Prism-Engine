// 밤하늘·무지개·오로라 (자연현상 8단계): 하늘 패스 바로 뒤에 하늘 위에 더한다 (더하기 섞기, 장면은 그 뒤에 덮는다).
//   별·행성은 뒤이어 점으로 그린다 (shaders/stars.wgsl)
//   은하수: 은하 적도 둘레 띠, 은하 중심 쪽이 밝고 먼지 줄무늬가 있다
//   달: 진짜 자리에 위상과 지구 반사광. 바다·분화구는 NASA LRO 자료의 앞면 그림 (tools/moon/build_moon_map.py)
//   무지개: 해 반대쪽 40.6~42.4도(1차, 바깥이 빨강), 50.4~53.5도(2차, 거꾸로·옅게)
//   오로라: 북쪽 하늘 100~300 km 높이의 물결치는 커튼 둘을 몇 겹 걷는다 (아래 초록, 위 자주, 세로 빛살)
// 입력: binding(0) 유니폼 Night (아래, 256바이트 이하). 정점 버퍼 없이 정점 3개(화면을 덮는 삼각형).
//   binding(1) 달 앞면 512×512 (r 반사율 sRGB, g·b 동·북 기울기, a 빨강/파랑 비), binding(2) 선형 샘플러.
// 출력: location 0 더할 선형 HDR 색, 알파 0 (장면 알파 = 거리를 그대로 둔다). 깊이 없음.

struct Night {
  inv_view_proj: mat4x4<f32>,  // 카메라 상대 (투영 × 보기)의 역
  rect: vec4<f32>,             // 그리는 자리(픽셀): x, y, 너비, 높이
  rot0: vec4<f32>,             // 월드 방향 → 적도 좌표 (행 셋, gfx::equatorial_from_world)
  rot1: vec4<f32>,
  rot2: vec4<f32>,
  stars: vec4<f32>,            // x 별 밝기(어둠 × 배율 × 맑음), y 한계 등급, z 시각(초), w 은하수 세기
  moon_dir: vec4<f32>,         // xyz 달 쪽, w 원반 반지름(rad, 0이면 달 없음)
  moon_col: vec4<f32>,         // rgb 달 원반 휘도 (보름, 가장 밝은 땅), w 지구 반사광 몫
  sun_dir: vec4<f32>,          // xyz 진짜 해 쪽 (달 위상·무지개), w 무지개 세기
  sky_ref: vec4<f32>,          // rgb 무지개가 받는 빛 (해빛 × 빗방울 반사), w 오로라 세기
  aurora: vec4<f32>,           // x 시각(초), y 달 원반 안에서 고도에 따라 붉어지는 정도, z 0, w 0
}

@group(0) @binding(0) var<uniform> n: Night;
@group(0) @binding(1) var moon: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;

const PI: f32 = 3.14159265359;
const MOON_SIZE: f32 = 512.0;
const MOON_SLOPE: f32 = 0.5;  // build_moon_map.py의 SLOPE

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

fn view_dir(ndc: vec2<f32>) -> vec3<f32> {
  let a = n.inv_view_proj * vec4<f32>(ndc, 1.0, 1.0);
  let b = n.inv_view_proj * vec4<f32>(ndc, 1e-4, 1.0);
  return normalize(b.xyz / b.w - a.xyz / a.w);
}

fn vhash(c: vec3<f32>) -> f32 {
  let q = fract(c * 0.1031);
  let r = q + dot(q, q.yzx + 33.33);
  return fract((r.x + r.y) * r.z);
}

fn vnoise3(p: vec3<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  let a = mix(mix(vhash(i), vhash(i + vec3<f32>(1.0, 0.0, 0.0)), w.x),
              mix(vhash(i + vec3<f32>(0.0, 1.0, 0.0)), vhash(i + vec3<f32>(1.0, 1.0, 0.0)), w.x), w.y);
  let b = mix(mix(vhash(i + vec3<f32>(0.0, 0.0, 1.0)), vhash(i + vec3<f32>(1.0, 0.0, 1.0)), w.x),
              mix(vhash(i + vec3<f32>(0.0, 1.0, 1.0)), vhash(i + vec3<f32>(1.0, 1.0, 1.0)), w.x), w.y);
  return mix(a, b, w.z);
}

fn fbm3(p0: vec3<f32>) -> f32 {
  var p = p0;
  var s = 0.0;
  var a = 0.5;
  for (var i = 0; i < 5; i = i + 1) {
    s = s + vnoise3(p) * a;
    p = p * 2.03 + vec3<f32>(1.7, 9.2, 4.1);
    a = a * 0.5;
  }
  return s;
}

// 무지개 색: t 0 보라 .. 1 빨강
fn spectrum(t: f32) -> vec3<f32> {
  let r = smoothstep(0.45, 0.8, t) * (1.0 - smoothstep(0.95, 1.0, t)) + smoothstep(0.0, 0.05, t) * (1.0 - smoothstep(0.05, 0.2, t)) * 0.5;
  let g = smoothstep(0.25, 0.5, t) * (1.0 - smoothstep(0.65, 0.85, t));
  let b = smoothstep(0.0, 0.1, t) * (1.0 - smoothstep(0.3, 0.5, t));
  return vec3<f32>(r, g, b) * smoothstep(0.0, 0.08, t) * (1.0 - smoothstep(0.92, 1.0, t));
}

@fragment
fn fs_main(in: VsOut) -> @location(0) vec4<f32> {
  let uv = (in.position.xy - n.rect.xy) / n.rect.zw;
  let d = view_dir(vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0));
  var col = vec3<f32>(0.0);
  let px = max(length(fwidth(d)) * 0.7, 1e-6);  // 화소 하나의 각 (rad)
  // ── 은하수 ──
  if (n.stars.x > 0.0) {
    let e = normalize(vec3<f32>(dot(n.rot0.xyz, d), dot(n.rot1.xyz, d), dot(n.rot2.xyz, d)));
    let air = smoothstep(0.0, 0.25, d.y);  // 지평선 가까이는 공기가 두꺼워 흐려진다
    // 은하수: 은하 북극 (RA 192.86°, Dec 27.13°), 은하 중심 (RA 266.40°, Dec −28.94°)
    if (n.stars.w > 0.0) {
      let gnp = vec3<f32>(-0.8676, -0.1981, 0.4560);
      let gc = vec3<f32>(-0.0549, -0.8734, -0.4839);
      let b = dot(e, gnp);
      let bulge = 0.45 + 0.55 * pow(max(dot(normalize(e - gnp * b), gc), 0.0), 3.0);
      let width = 0.16 + 0.12 * bulge;
      let band = exp(-b * b / (2.0 * width * width));
      let clumps = fbm3(e * 9.0);
      let dust = smoothstep(0.45, 0.75, fbm3(e * 14.0 + vec3<f32>(3.0, 1.0, 7.0))) * exp(-b * b / 0.004);
      let mw = band * (0.35 + 0.9 * clumps) * bulge * (1.0 - 0.75 * dust);
      col = col + vec3<f32>(0.82, 0.86, 1.0) * mw * 0.004 * n.stars.w * n.stars.x * air;
    }
  }
  // ── 달: NASA LRO의 반사율·높이 그림을 진짜 해 쪽에서 비춘다 ──
  let radius = n.moon_dir.w;
  let toward = dot(d, n.moon_dir.xyz);
  if (radius > 0.0 && toward > 0.0) {
    let m = n.moon_dir.xyz;
    var o = d - m * toward;
    // 대기 굴절로 지평선의 달은 위아래로 눌린다 (sky.wgsl의 해와 같다)
    let up = normalize(vec3<f32>(0.0, 1.0, 0.0) - m * m.y + vec3<f32>(1e-6, 0.0, 0.0));
    let high = dot(o, up);
    o = o + up * high * (1.0 / mix(0.83, 1.0, smoothstep(0.0, 0.14, m.y)) - 1.0);
    let w = clamp(px / radius, 0.004, 1.0);
    let r = length(o) / radius;
    if (r < 1.0 + w) {
      let cover = 1.0 - smoothstep(1.0 - w, 1.0 + w, r);
      // 달 북쪽은 천구 북극 쪽 (자전축 기울기와 칭동은 셈하지 않는다)
      let pole = n.rot2.xyz;
      let north = normalize(pole - m * dot(pole, m) + vec3<f32>(0.0, 1e-6, 0.0));
      let east = cross(m, north);
      var q = vec2<f32>(dot(o, east), dot(o, north)) / radius;
      q = q * min(1.0, 0.999 / max(r, 1e-6));
      let z = sqrt(max(1.0 - dot(q, q), 0.0));
      let lod = log2(max(MOON_SIZE * 0.5 * w, 1.0));
      let t = textureSampleLevel(moon, lin, vec2<f32>(0.5 + 0.5 * q.x, 0.5 - 0.5 * q.y), lod);
      let smooth_n = east * q.x + north * q.y - m * z;
      let te = normalize(cross(north, smooth_n));
      let tn = cross(smooth_n, te);
      let slope = (t.yz - 128.0 / 255.0) * 2.0 * MOON_SLOPE;
      let nrm = normalize(smooth_n - te * slope.x - tn * slope.y);
      // 달 흙은 램버트가 아니다: 보름에는 가장자리까지 고르게 밝고, 이지러질수록 램버트에 가까워진다 (McEwen 1991)
      let l = n.sun_dir.xyz;
      let mu0 = max(dot(nrm, l), 0.0) * smoothstep(-0.02, 0.03, dot(smooth_n, l));
      let mu = max(dot(nrm, -d), 0.05);
      let g = acos(clamp(dot(-m, l), -1.0, 1.0)) * 180.0 / PI;
      let flat_part = clamp(1.0 + g * (-0.019 + g * (0.000242 - 0.00000146 * g)), 0.0, 1.0);
      let shade = mix(mu0, 2.0 * mu0 / (mu0 + mu), flat_part);
      let albedo = select(pow((t.x + 0.055) / 1.055, 2.4), t.x / 12.92, t.x < 0.04045);
      let tint = sqrt(max(t.w * 2.0, 0.1));
      let redden = exp(vec3<f32>(0.18, 0.41, 1.0) * n.aurora.y * high);
      let lit = n.moon_col.rgb * vec3<f32>(tint, 1.0, 1.0 / tint) * albedo * redden * (shade + n.moon_col.w);
      col = mix(col, lit, cover * smoothstep(-px, px, d.y));  // 달이 은하수를 가린다
    }
  }
  // ── 무지개: 해 반대쪽 ──
  if (n.sun_dir.w > 0.0 && d.y > 0.0) {
    let th = acos(clamp(dot(d, -n.sun_dir.xyz), -1.0, 1.0)) * 180.0 / PI;
    let p1 = spectrum((th - 40.6) / 1.8);
    let p2 = spectrum(1.0 - (th - 50.4) / 3.1) * 0.43;
    let inner = (1.0 - smoothstep(30.0, 40.6, th)) * smoothstep(0.0, 40.0, th) * 0.06;
    let fade = smoothstep(0.0, 0.08, d.y);
    col = col + (p1 + p2 + vec3<f32>(inner)) * n.sky_ref.rgb * n.sun_dir.w * fade;
  }
  // ── 오로라: 높이 100~300 km에 걸린 커튼 둘. 커튼은 북쪽 하늘에 물결치는 줄이고, 세로 빛살이 서 있다 ──
  if (n.sky_ref.w > 0.0 && d.y > 0.02) {
    var a = vec3<f32>(0.0);
    let t = n.aurora.x;
    for (var i = 0; i < 20; i = i + 1) {
      let fh = (f32(i) + 0.5) / 20.0;
      let h = 1.0 + fh * 2.0;                  // 100 km 단위
      let p = d.xz / d.y * h;                  // 커튼 판 위 자리 (100 km, x 동, z 북)
      let far = length(p);
      if (far > 30.0) { continue; }
      for (var k = 0; k < 2; k = k + 1) {
        let fk = f32(k);
        let wave = 2.5 + fk * 1.6 + sin(p.x * 0.35 + t * 0.03 + fk * 2.0) * 1.1
                 + (vnoise3(vec3<f32>(p.x * 0.45, fk * 3.0, t * 0.01)) - 0.5) * 2.0;
        let dist = p.y - wave;
        let band = exp(-dist * dist / 0.06);
        let rays = 0.35 + 0.65 * vnoise3(vec3<f32>(p.x * 7.0, fk * 5.0, t * 0.25));
        let colr = mix(vec3<f32>(0.1, 1.0, 0.4), vec3<f32>(0.7, 0.2, 0.85), smoothstep(0.4, 1.0, fh));
        a = a + colr * band * rays * (1.0 - fh * 0.7) * exp(-far / 18.0);
      }
    }
    col = col + a / 20.0 * 0.06 * n.sky_ref.w * smoothstep(0.02, 0.15, d.y);
  }
  return vec4<f32>(col, 0.0);
}
