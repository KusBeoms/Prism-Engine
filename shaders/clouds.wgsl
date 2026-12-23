// 볼륨 구름 (자연현상 3단계). 진행 계산 셰이더와 합치기 패스가 한 파일에 있다. 잡음 부피는 clouds_noise.wgsl이 만든다.
//
// cs_march   반 해상도로 구름 층을 따라 광선을 진행한다 (해 쪽 빛 진행, 여러 번 흩어짐 근사, 시간 쌓기).
//            입력: binding(0) Clouds 유니폼, binding(1) 되풀이 쌍선형, binding(2) 모양 부피, binding(3) 세부 부피,
//                  binding(4) HDR 장면(알파 = 거리, 장면에 가린 곳은 거기서 멈춘다), binding(5) 앞 프레임 구름
//            출력: binding(10) rgba16float (rgb 흩어진 빛 = 구름이 더하는 휘도, a 투과율)
// cs_shadow  구름 그림자 지도: 칸마다 구름 밑면에서 해 쪽으로 층을 뚫어 해빛이 남는 몫을 잰다 (자리 식은 gfx/cloud_shadow.hpp).
//            입력: binding(0)~(3) 위와 같음. 출력: binding(10) rgba16float (r 고르게 줄인 해빛에 곱할 비율, g 투과율)
// cs_shadow_flat 판 구름(볼륨 구름을 끄거나 경로 추적일 때)의 그림자 지도. 입력: binding(0). 출력: cs_shadow와 같음
// vs_full/fs_apply  합치기: 장면 × 투과율 + 흩어진 빛. 장면이 구름 층보다 가까우면 건너뛴다. 알파(거리)는 그대로.
//            입력: binding(0) Clouds 유니폼, binding(1) HDR 장면, binding(2) 쌍선형, binding(3) 구름(반 해상도)
// 좌표: 위치는 카메라 상대(m). 잡음 자리는 (카메라 상대 + 바람에 흐른 카메라 xz 자리)라서 멀리 가도 float가 떨리지 않는다.

struct Clouds {
  inv_view_proj: mat4x4<f32>,   // 카메라 상대 (투영 × 보기)의 역
  prev_view_proj: mat4x4<f32>,  // 앞 프레임 (카메라 이동을 넣은 것)
  eye: vec4<f32>,               // x·z 잡음 자리의 눈 xz (바람 포함, 접은 값), y 눈 높이(m), w 프레임 번호
  sun_dir: vec4<f32>,           // xyz 해(달) 쪽, w 앞쪽 흩어짐 g
  sun_color: vec4<f32>,         // rgb 구름에 닿는 직사광, w 흩어짐 반사율(albedo)
  amb_top: vec4<f32>,           // rgb 구름 위쪽 하늘빛, w 소광 (1/m, 짙기 1일 때)
  amb_bottom: vec4<f32>,        // rgb 구름 아래쪽 빛 (땅에서 튄 빛), w 가장 먼 거리(m)
  layer: vec4<f32>,             // x 밑(m), y 위(m), z 덮임 0..1, w 짙기 0..2
  shape: vec4<f32>,             // x 1/덩어리 크기(1/m), y 세부 침식 세기, z 세부 배율, w 구름 종류 번호
  size: vec4<f32>,              // x·y 구름 그림 크기(px), z 걸음 수, w 해 쪽 걸음 수
  flags: vec4<f32>,             // x 앞 프레임 쓸 수 있음(1), y 섞기(앞 프레임 몫), z·w 장면 그림 크기(px)
  shadow0: vec4<f32>,           // 그림자 지도: xy 가운데의 잡음 자리(m), z 한 변(m), w 칸 수
  shadow1: vec4<f32>,           // xy 해 xz / 해 y, z 고르게 줄인 해빛의 몫, w 그림자 세기 0..1
}

@group(0) @binding(0) var<uniform> u: Clouds;

const PI: f32 = 3.14159265359;

fn remap(v: f32, a: f32, b: f32, c: f32, d: f32) -> f32 {
  return c + (v - a) / max(b - a, 1e-5) * (d - c);
}

// ---- 진행 ----

@group(0) @binding(1) var rep: sampler;
@group(0) @binding(2) var shape_tex: texture_3d<f32>;
@group(0) @binding(3) var detail_tex: texture_3d<f32>;
@group(0) @binding(4) var scene_tex: texture_2d<f32>;
@group(0) @binding(5) var history: texture_2d<f32>;
@group(0) @binding(10) var cloud_out: texture_storage_2d<rgba16float, write>;

fn view_dir(ndc: vec2<f32>) -> vec3<f32> {
  let a = u.inv_view_proj * vec4<f32>(ndc, 1.0, 1.0);
  let b = u.inv_view_proj * vec4<f32>(ndc, 1e-4, 1.0);
  return normalize(b.xyz / b.w - a.xyz / a.w);
}

// 높이 비율(0 밑, 1 위)에 따른 구름 종류별 모양: (밑 둥글기, 위 둥글기, 위로 갈수록 좁아짐)
fn profile(h: f32, kind: i32) -> f32 {
  if (kind == 2) { return smoothstep(0.0, 0.25, h) * smoothstep(1.0, 0.55, h); }          // 층운: 얇고 고르게
  if (kind == 1) { return smoothstep(0.0, 0.15, h) * smoothstep(1.0, 0.45, h); }          // 층적운
  if (kind == 3) { return smoothstep(0.0, 0.04, h) * smoothstep(1.0, 0.9, h); }           // 적란운: 탑
  if (kind == 4) { return smoothstep(0.0, 0.2, h) * smoothstep(1.0, 0.5, h); }            // 고적운
  if (kind == 5) { return smoothstep(0.0, 0.3, h) * smoothstep(1.0, 0.7, h); }            // 권운: 얇은 층
  return smoothstep(0.0, 0.08, h) * smoothstep(1.0, 0.6, h);                              // 적운: 밑이 평평
}

// 구름 짙기 0..1 (p는 잡음 자리, h는 높이 비율)
fn density(p: vec3<f32>, h: f32, cheap: bool) -> f32 {
  if (h <= 0.0 || h >= 1.0) { return 0.0; }
  let kind = i32(u.shape.w + 0.5);
  let scale = u.shape.x;
  var q = p * scale;
  if (kind == 5) { q = vec3<f32>(q.x * 0.35, q.y * 4.0, q.z); }  // 권운: 바람 쪽으로 늘인 줄무늬
  // 덮임 지도: 아주 큰 덩어리로 덮임을 들쭉날쭉하게
  let big = textureSampleLevel(shape_tex, rep, vec3<f32>(q.x * 0.07, 0.37, q.z * 0.07), 0.0).g;
  var cover = clamp(u.layer.z + (big - 0.5) * 0.7 * (1.0 - u.layer.z * 0.6), 0.0, 1.0);
  if (kind == 3) { cover = max(cover, smoothstep(0.55, 0.8, big)); }  // 적란운: 큰 탑이 듬성듬성
  if (cover <= 0.001) { return 0.0; }
  let s = textureSampleLevel(shape_tex, rep, q + vec3<f32>(0.0, h * 0.15, 0.0), 0.0);
  // 덩어리 모양(r)을 워리 fbm(b)으로 조금 깎는다
  var base = clamp(remap(s.r, (1.0 - s.b) * 0.3, 1.0, 0.0, 1.0), 0.0, 1.0);
  base = base * profile(h, kind);
  // 덮임으로 자른다 (덮임이 적으면 덩어리 위쪽만 남는다)
  var d = clamp(remap(base, 1.0 - cover, 1.0, 0.0, 1.0), 0.0, 1.0) * cover;
  if (d <= 0.0 || cheap) { return d; }
  // 가장자리 침식: 위쪽은 부풀고 아래쪽은 갈라진다
  let dn = textureSampleLevel(detail_tex, rep, q * u.shape.z, 0.0);
  let detail = mix(dn.a, 1.0 - dn.a, clamp(h * 4.0, 0.0, 1.0));
  d = clamp(remap(d, detail * u.shape.y, 1.0, 0.0, 1.0), 0.0, 1.0);
  return d;
}

fn hg(c: f32, g: f32) -> f32 {
  let g2 = g * g;
  return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * g * c, 1e-4), 1.5));
}

// 화면 자리 잡음 (프레임마다 바뀌는 시작 흔들기)
fn ign(px: vec2<f32>, frame: f32) -> f32 {
  // 화소마다 고른 무늬 + 황금비 걸음: 이어지는 프레임이 걸음 한 칸을 고르게 채워 줄무늬가 남지 않는다
  return fract(52.9829189 * fract(0.06711056 * px.x + 0.00583715 * px.y) + 0.61803399 * frame);
}

@compute @workgroup_size(8, 8)
fn cs_march(@builtin(global_invocation_id) id: vec3<u32>) {
  let size = vec2<u32>(u.size.xy);
  if (id.x >= size.x || id.y >= size.y) { return; }
  let uv = (vec2<f32>(id.xy) + 0.5) / vec2<f32>(size);
  let dir = view_dir(vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0));
  // 장면 거리 (알파). 반 해상도 칸이 덮는 장면 화소 넷 중 가장 먼 것
  let sp = vec2<i32>(uv * u.flags.zw);
  let smax = vec2<i32>(u.flags.zw) - 1;
  let d0 = textureLoad(scene_tex, clamp(sp, vec2<i32>(0), smax), 0).a;
  let d1 = textureLoad(scene_tex, clamp(sp + vec2<i32>(1, 0), vec2<i32>(0), smax), 0).a;
  let d2 = textureLoad(scene_tex, clamp(sp + vec2<i32>(0, 1), vec2<i32>(0), smax), 0).a;
  let d3 = textureLoad(scene_tex, clamp(sp + vec2<i32>(1, 1), vec2<i32>(0), smax), 0).a;
  var scene_d = max(max(d0, d1), max(d2, d3));
  if (scene_d >= 59000.0) { scene_d = 1e9; }

  let h0 = u.eye.y;
  let bottom = u.layer.x;
  let top = u.layer.y;
  let maxd = u.amb_bottom.w;
  var t0 = 0.0;
  var t1 = 0.0;
  let dy = dir.y;
  var hit = true;
  if (h0 < bottom) {
    if (dy <= 1e-4) { hit = false; } else { t0 = (bottom - h0) / dy; t1 = (top - h0) / dy; }
  } else if (h0 > top) {
    if (dy >= -1e-4) { hit = false; } else { t0 = (top - h0) / dy; t1 = (bottom - h0) / dy; }
  } else {
    t0 = 0.0;
    if (dy > 1e-4) { t1 = (top - h0) / dy; } else if (dy < -1e-4) { t1 = (bottom - h0) / dy; } else { t1 = maxd; }
  }
  t1 = min(min(t1, maxd), scene_d);
  var scatter = vec3<f32>(0.0);
  var trans = 1.0;
  var depth_sum = 0.0;
  var depth_w = 0.0;
  if (hit && t0 < t1) {
    let steps = i32(u.size.z);
    let ds = clamp((t1 - t0) / f32(steps), 25.0, 800.0);
    var t = t0 + ds * ign(vec2<f32>(id.xy), u.eye.w);
    let off = vec3<f32>(u.eye.x, h0, u.eye.z);
    let sigma_k = u.amb_top.w * u.layer.w;  // 짙기 1일 때 소광 (1/m)
    let cos_sun = dot(dir, u.sun_dir.xyz);
    let phase = mix(hg(cos_sun, u.sun_dir.w), hg(cos_sun, -0.25), 0.3);
    let light_steps = i32(u.size.w);
    for (var i = 0; i < 256; i++) {
      if (i >= steps * 2 || t >= t1 || trans < 0.01) { break; }
      let pr = dir * t;
      let pn = pr + off;
      let h = (pn.y - bottom) / (top - bottom);
      let d = density(pn, h, false);
      if (d > 0.002) {
        // 해 쪽으로 몇 걸음 (원뿔처럼 점점 길게)
        var ld = 0.0;
        var lt = (top - bottom) * 0.08;
        var lp = pn;
        for (var k = 0; k < 8; k++) {
          if (k >= light_steps) { break; }
          lp = lp + u.sun_dir.xyz * lt;
          let lh = (lp.y - bottom) / (top - bottom);
          ld += density(lp, lh, k > 2) * lt;
          lt *= 1.6;
        }
        let sig = d * sigma_k;
        // 여러 번 흩어짐 근사: 옥타브마다 소광·위상을 줄인다
        var energy = 0.0;
        var a = 1.0;
        var b = 1.0;
        var c = 1.0;
        for (var o = 0; o < 3; o++) {
          let ph = mix(hg(cos_sun, u.sun_dir.w * c), hg(cos_sun, -0.25 * c), 0.3);
          energy += a * exp(-sigma_k * ld * b) * ph;
          a *= 0.5;
          b *= 0.4;
          c *= 0.5;
        }
        let powder = 1.0 - exp(-sig * 120.0);
        let amb = mix(u.amb_bottom.rgb, u.amb_top.rgb, clamp(h, 0.0, 1.0)) * (0.6 + 0.4 * clamp(h, 0.0, 1.0));
        // 두꺼운 구름 속 여러 번 흩어짐이 빛을 더 내보낸다 (옥타브 근사가 못 담는 몫)
        let s = (u.sun_color.rgb * energy * 1.6 * mix(0.6, 1.0, powder) + amb) * u.sun_color.w * sig;
        let step_t = exp(-sig * ds);
        // 에너지를 지키는 적분 (Hillaire 2015)
        scatter += trans * (s - s * step_t) / max(sig, 1e-6);
        depth_sum += t * trans * (1.0 - step_t);
        depth_w += trans * (1.0 - step_t);
        trans *= step_t;
      }
      t += ds;
    }
    // 아주 먼 구름은 하늘로 바랜다 (지평선)
    let fade = exp(-max(t0, 0.0) / (maxd * 0.45));
    scatter *= fade;
    trans = mix(1.0, trans, fade);
  }
  var out = vec4<f32>(scatter, trans);
  // 시간 쌓기: 구름 무게 중심 거리로 앞 프레임 자리를 찾는다
  if (u.flags.x > 0.5) {
    var td = 20000.0;
    if (depth_w > 1e-4) { td = depth_sum / depth_w; } else if (hit) { td = max(t0, 1.0); }
    let pc = u.prev_view_proj * vec4<f32>(dir * td, 1.0);
    if (pc.w > 0.0) {
      let pn = pc.xy / pc.w;
      let puv = vec2<f32>(pn.x * 0.5 + 0.5, 0.5 - pn.y * 0.5);
      if (all(puv > vec2<f32>(0.0)) && all(puv < vec2<f32>(1.0))) {
        // 사이 자리는 섞어 읽는다 (가까운 칸만 읽으면 카메라가 돌 때 계단이 굳는다). 가장자리는 되풀이하지 않게 묶는다
        let half = 0.5 / vec2<f32>(size);
        let prev = textureSampleLevel(history, rep, clamp(puv, half, 1.0 - half), 0.0);
        out = mix(out, prev, u.flags.y);
      }
    }
  }
  textureStore(cloud_out, id.xy, out);
}

// ---- 그림자 지도 ----

@compute @workgroup_size(8, 8)
fn cs_shadow(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = u.shadow0.w;
  if (f32(id.x) >= n || f32(id.y) >= n) { return; }
  let q = ((vec2<f32>(id.xy) + 0.5) / n - 0.5) * u.shadow0.z;
  let thick = u.layer.y - u.layer.x;
  let steps = 16.0;
  // 높이 한 걸음마다 해 쪽으로 가는 길이
  let len = thick / steps * length(vec3<f32>(u.shadow1.x, 1.0, u.shadow1.y));
  var tau = 0.0;
  for (var i = 0.5; i < steps; i += 1.0) {
    let h = i / steps;
    let xz = u.shadow0.xy + q + u.shadow1.xy * (h * thick);
    tau += density(vec3<f32>(xz.x, u.layer.x + h * thick, xz.y), h, false) * len;
  }
  tau *= u.amb_top.w * u.layer.w;
  // 두꺼운 구름도 여러 번 흩어진 빛이 조금 새어 나온다
  let trans = 0.85 * exp(-tau) + 0.15 * exp(-0.15 * tau);
  // 지도 가장자리에서는 고른 어두움(비율 1)으로 돌아간다
  let edge = 1.0 - smoothstep(0.75, 0.98, length(q) / (0.5 * u.shadow0.z));
  let ratio = mix(u.shadow1.z, trans, u.shadow1.w * edge) / max(u.shadow1.z, 0.01);
  textureStore(cloud_out, id.xy, vec4<f32>(ratio, trans, 0.0, 1.0));
}

// ---- 판 구름의 그림자 지도: 하늘 패스(sky.wgsl clouds)와 같은 무늬. 두께가 없으니 판의 그 자리 덮임만 본다 ----

fn flat_hash(i: vec2<i32>) -> f32 {
  var h = u32(i.x & 255) * 374761393u + u32(i.y & 255) * 668265263u;
  h = (h ^ (h >> 13u)) * 1274126177u;
  return f32(h ^ (h >> 16u)) / 4294967295.0;
}

fn flat_noise(p: vec2<f32>) -> f32 {
  let i = vec2<i32>(floor(p));
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  return mix(mix(flat_hash(i), flat_hash(i + vec2<i32>(1, 0)), w.x),
             mix(flat_hash(i + vec2<i32>(0, 1)), flat_hash(i + vec2<i32>(1, 1)), w.x), w.y);
}

@compute @workgroup_size(8, 8)
fn cs_shadow_flat(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = u.shadow0.w;
  if (f32(id.x) >= n || f32(id.y) >= n) { return; }
  let q = ((vec2<f32>(id.xy) + 0.5) / n - 0.5) * u.shadow0.z;
  var p = (u.shadow0.xy + q) * u.shape.x;
  var v = 0.0;
  var a = 0.5;
  for (var k = 0; k < 5; k++) {
    v += a * flat_noise(p);
    p = p * 2.0 + vec2<f32>(17.0, 31.0);
    a *= 0.5;
  }
  let th = mix(0.85, 0.15, u.layer.z);
  let trans = 1.0 - 0.85 * smoothstep(th, th + 0.2, v / 0.96875) * u.layer.w;
  let edge = 1.0 - smoothstep(0.75, 0.98, length(q) / (0.5 * u.shadow0.z));
  let ratio = mix(u.shadow1.z, trans, u.shadow1.w * edge) / max(u.shadow1.z, 0.01);
  textureStore(cloud_out, id.xy, vec4<f32>(ratio, trans, 0.0, 1.0));
}

// ---- 합치기 ----

@group(0) @binding(1) var scene_in: texture_2d<f32>;
@group(0) @binding(2) var lin: sampler;
@group(0) @binding(3) var cloud_in: texture_2d<f32>;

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

@fragment
fn fs_apply(fin: VsOut) -> @location(0) vec4<f32> {
  let px = vec2<i32>(fin.position.xy);
  let sc = textureLoad(scene_in, px, 0);
  let uv = fin.position.xy / u.flags.zw;
  let dir = view_dir(vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0));
  // 구름 층에 들어가는 거리 (장면이 그보다 가까우면 구름을 덮지 않는다)
  let h0 = u.eye.y;
  var t0 = 0.0;
  if (h0 < u.layer.x) {
    t0 = select(1e9, (u.layer.x - h0) / dir.y, dir.y > 1e-4);
  } else if (h0 > u.layer.y) {
    t0 = select(1e9, (u.layer.y - h0) / dir.y, dir.y < -1e-4);
  }
  let scene_d = select(sc.a, 1e9, sc.a >= 59000.0);
  if (scene_d <= t0) { return sc; }
  // 반 해상도 칸 넷을 비스듬히 읽어 흔들기 무늬를 편다
  let o = 0.5 / u.size.xy;
  let c = 0.25 * (textureSampleLevel(cloud_in, lin, uv + vec2<f32>(o.x, o.y), 0.0) +
                  textureSampleLevel(cloud_in, lin, uv + vec2<f32>(-o.x, o.y), 0.0) +
                  textureSampleLevel(cloud_in, lin, uv + vec2<f32>(o.x, -o.y), 0.0) +
                  textureSampleLevel(cloud_in, lin, uv - o, 0.0));
  return vec4<f32>(sc.rgb * c.a + c.rgb, sc.a);
}
