// 선택 테두리: 고른 부품마다 화면에 보이는 모양의 바깥 테두리 (prism.editor/outline).
//   1) 가면(fs_id): 고른 부품만 다시 그려 화소마다 "맨 앞에 보이는 고른 부품"의 번호를 적는다.
//      고르지 않은 것에 가린 화소는 이미 그린 장면의 거리(HDR 알파)와 견줘 버린다. 그래서 래스터·레이트레이싱·경로 추적이 같은 길을 쓴다.
//   2) 테두리(fs_edge): 번호가 바뀌는 자리에 선을 긋는다. 비용은 화소 수로 정해지고 부품 수와 상관없다.
// 입력(가면): 정점 버퍼 slot 0 (stride 44): location 0 위치, 1 UV. 인스턴스 묶음이면 slot 1에 3×4 행렬(location 5~7).
//       group(0) binding(0) Part(동적 오프셋), binding(1) HDR 장면(알파 = 눈까지 거리 m), binding(2) 샘플러(되풀이),
//       binding(3) 바탕색 그림(오려 내기, 없으면 흰 1×1), binding(8) Frame, binding(9) 번호 목록(묶음의 삼각형 또는 인스턴스마다 하나).
// 출력(가면): rgb 부품 번호 24비트(0 없음), a 갈래(1 가리킴, 2 고름, 3 마지막에 고름) / 255.
// 입력(테두리): binding(0) Edge, binding(1) 가면. 출력: 곧은 알파 색 (sRGB, 다 그린 화면 그림 위에 Alpha로 섞는다).

struct Part {
  model: mat4x4<f32>,    // 카메라 상대
  ids: vec4<u32>,        // x: 번호(kind 0) 또는 목록의 시작, y: 0 노드 하나, 1 합친 묶음(삼각형마다), 2 인스턴스 묶음
  map: vec4<f32>,        // xy: UV 되풀이, z: 알파 문턱(0 끔)
  sway: vec4<f32>,       // x: 바람에 흔들림, y: 가지마다 다른 흔들림 (material.wgsl의 emissive.w, params.w)
}

struct Frame {
  view_proj: mat4x4<f32>,  // 흔들지 않은(TAA 아닌) 카메라
  screen: vec4<f32>,       // xy: 가면 화소 → 장면 화소 배율, z: 거리에 곱하는 여유
  wind: vec4<f32>,         // xyz 바람 (m/s), w 시각 (초)
  eye: vec4<f32>,          // xyz: material.wgsl의 frame.wet2.xyz (흔들림의 위상)
}

@group(0) @binding(0) var<uniform> u: Part;
@group(0) @binding(1) var tex: texture_2d<f32>;
@group(0) @binding(2) var samp: sampler;
@group(0) @binding(3) var base_map: texture_2d<f32>;
@group(0) @binding(8) var<uniform> frame: Frame;
@group(0) @binding(9) var<storage, read> ids: array<u32>;

struct IdOut {
  @builtin(position) position: vec4<f32>,
  @location(0) rel: vec3<f32>,
  @location(1) uv: vec2<f32>,
  @location(2) @interpolate(flat) id: u32,
}

// ---- 바람에 흔들림: material.wgsl의 vs_main과 같은 식 (흔들리는 나무의 테두리가 잎에 붙어 있게)

fn sway_hash(c: vec3<f32>) -> f32 {
  var q = fract(c * 0.1031);
  q = q + dot(q, q.zyx + 31.32);
  return fract((q.x + q.y) * q.z);
}

fn sway_noise(p: vec3<f32>) -> f32 {
  let i = floor(p);
  let f = fract(p);
  let w = f * f * (3.0 - 2.0 * f);
  let a = mix(sway_hash(i), sway_hash(i + vec3<f32>(1.0, 0.0, 0.0)), w.x);
  let b = mix(sway_hash(i + vec3<f32>(0.0, 1.0, 0.0)), sway_hash(i + vec3<f32>(1.0, 1.0, 0.0)), w.x);
  let c = mix(sway_hash(i + vec3<f32>(0.0, 0.0, 1.0)), sway_hash(i + vec3<f32>(1.0, 0.0, 1.0)), w.x);
  let d = mix(sway_hash(i + vec3<f32>(0.0, 1.0, 1.0)), sway_hash(i + vec3<f32>(1.0, 1.0, 1.0)), w.x);
  return mix(mix(a, b, w.y), mix(c, d, w.y), w.z);
}

fn branch_sway(p: vec3<f32>, piv: vec3<f32>, dir: vec3<f32>, speed: f32, t: f32, h: f32) -> vec3<f32> {
  let reach = 0.5 * max(length(u.model[0].xyz), length(u.model[2].xyz));
  let arm = clamp(length(p.xz) * 2.0, 0.0, 1.0);
  let cell = p * vec3<f32>(2.0, 3.0, 2.0) + fract(piv * 0.137) * 37.0;
  let ph = sway_noise(cell) * 7.0;
  let power = 0.4 + 1.2 * sway_noise(cell + vec3<f32>(17.0, 5.0, 11.0));
  let slow = sin(t * 2.1 + ph) + 0.5 * sin(t * 3.7 + ph * 1.7);
  let lift = sin(t * 2.6 + ph * 1.3 + 1.1);
  let leaf = sin(t * 9.3 + sway_noise(cell * 2.0) * 8.0) * 0.08;
  let side = vec3<f32>(-dir.z, 0.0, dir.x);
  let amp = u.sway.x * u.sway.y * min(speed / 12.0, 1.5) * 0.11 * reach * arm * sqrt(arm) * smoothstep(0.05, 0.35, h) * power;
  return (dir * (0.6 * slow + leaf) + vec3<f32>(0.0, 0.7 * lift + leaf, 0.0) + side * 0.35 * sin(t * 1.9 + ph * 0.8)) * amp;
}

fn swayed(p: vec3<f32>, world: vec3<f32>) -> vec3<f32> {
  let speed = length(frame.wind.xyz);
  if (u.sway.x <= 0.0 || speed <= 0.01) { return world; }
  let dir = frame.wind.xyz / speed;
  let h = clamp(p.y + 0.5, 0.0, 1.0);
  let tall = length(u.model[1].xyz);
  let piv = u.model[3].xyz + frame.eye.xyz * vec3<f32>(1.0, 0.0, 1.0);
  let ph = dot(piv, vec3<f32>(0.37, 0.0, 0.61));
  let t = frame.wind.w;
  let wave = 0.6 + 0.3 * sin(t * 1.7 + ph) + 0.15 * sin(t * 4.3 + ph * 2.1 + p.x * 3.0);
  let amp = u.sway.x * min(speed / 12.0, 1.5) * 0.08 * tall * h * h;
  var out = world + dir * amp * wave;
  if (u.sway.y > 0.0) { out = out + branch_sway(p, piv, dir, speed, t, h); }
  return out;
}

fn part_out(world: vec3<f32>, uv: vec2<f32>, id: u32) -> IdOut {
  var out: IdOut;
  // 고르지 않은 조각은 한 점으로 모아 버린다
  out.position = select(vec4<f32>(0.0, 0.0, 0.0, 1.0), frame.view_proj * vec4<f32>(world, 1.0), id != 0u);
  out.rel = world;
  out.uv = uv * u.map.xy;
  out.id = id;
  return out;
}

@vertex
fn vs_main(@builtin(vertex_index) index: u32, @location(0) position: vec3<f32>, @location(1) uv: vec2<f32>) -> IdOut {
  var id = u.ids.x;
  if (u.ids.y == 1u) { id = ids[u.ids.x + index / 3u]; }
  let world = (u.model * vec4<f32>(position, 1.0)).xyz;
  return part_out(swayed(position, world), uv, id);
}

@vertex
fn vs_instanced(@builtin(instance_index) instance: u32, @location(0) position: vec3<f32>, @location(1) uv: vec2<f32>,
                @location(5) r0: vec4<f32>, @location(6) r1: vec4<f32>, @location(7) r2: vec4<f32>) -> IdOut {
  let p = vec4<f32>(position, 1.0);
  let world = (u.model * vec4<f32>(dot(r0, p), dot(r1, p), dot(r2, p), 1.0)).xyz;
  return part_out(world, uv, ids[u.ids.x + instance]);
}

@fragment
fn fs_id(in: IdOut) -> @location(0) vec4<f32> {
  let dist = length(in.rel);
  let slope = fwidth(dist);
  let alpha = textureSample(base_map, samp, in.uv).a;
  if (u.map.z > 0.0 && alpha < u.map.z) { discard; }
  // 장면은 TAA로 반 화소까지 흔들려 있고 거리는 half float이다: 면의 기울기와 거리에 맞춘 만큼 봐준다
  let size = vec2<i32>(textureDimensions(tex));
  let at = clamp(vec2<i32>(in.position.xy * frame.screen.xy), vec2<i32>(0), size - 1);
  let scene = textureLoad(tex, at, 0).a;
  if (dist > scene + slope * 1.5 * max(1.0, 1.0 / frame.screen.x) + dist * frame.screen.z) { discard; }
  return vec4<f32>(f32(in.id & 255u), f32((in.id >> 8u) & 255u), f32((in.id >> 16u) & 255u), f32(in.id >> 24u)) / 255.0;
}

// ---- 테두리

struct Edge {
  hover: vec4<f32>,     // 가리킨 것의 색 (sRGB, 곧은 알파)
  picked: vec4<f32>,    // 고른 것
  active_: vec4<f32>,   // 마지막에 고른 것
  rect: vec4<f32>,      // xy: 화면 그림 안 뷰의 왼쪽 위 (px), zw: 크기
  look: vec4<f32>,      // x: 바깥 선 두께 (px), y: 고른 부품끼리 맞닿은 선의 반 두께, z: 빽빽함을 재는 고리 반지름, w: 빽빽한 곳에 남기는 진하기
}

@group(0) @binding(0) var<uniform> e: Edge;

struct EdgeOut {
  @builtin(position) position: vec4<f32>,
}

@vertex
fn vs_full(@builtin(vertex_index) i: u32) -> EdgeOut {
  var out: EdgeOut;
  let p = vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u));
  out.position = vec4<f32>(p * 2.0 - 1.0, 0.0, 1.0);
  return out;
}

// 부품 번호와 갈래 (갈래는 위 8비트). 뷰 밖은 가장자리 값: 화면 끝에는 선을 긋지 않는다
fn part_at(p: vec2<i32>) -> u32 {
  let q = clamp(p, vec2<i32>(0), vec2<i32>(e.rect.zw) - 1);
  let c = vec4<u32>(textureLoad(tex, q, 0) * 255.0 + 0.5);
  return c.x | (c.y << 8u) | (c.z << 16u) | (c.w << 24u);
}

const DIAGONAL: f32 = 0.70710678;
// 여덟 쪽
const AROUND = array<vec2<f32>, 8>(
  vec2<f32>(1.0, 0.0), vec2<f32>(0.0, 1.0), vec2<f32>(-1.0, 0.0), vec2<f32>(0.0, -1.0),
  vec2<f32>(DIAGONAL, DIAGONAL), vec2<f32>(-DIAGONAL, DIAGONAL), vec2<f32>(-DIAGONAL, -DIAGONAL), vec2<f32>(DIAGONAL, -DIAGONAL));

@fragment
fn fs_edge(in: EdgeOut) -> @location(0) vec4<f32> {
  let p = vec2<i32>(in.position.xy - e.rect.xy);
  let me = part_at(p);
  // 가까운 화소부터 여덟 쪽을 보며 다른 부품까지의 거리를 찾는다
  let reach = select(e.look.y, e.look.x, me == 0u);
  let steps = i32(ceil(reach));
  var around = AROUND;
  var near = 1e9;
  var kind = me >> 24u;
  for (var r = 1; r <= steps; r = r + 1) {
    for (var k = 0; k < 8; k = k + 1) {
      let o = vec2<i32>(round(around[k] * f32(r)));
      let other = part_at(p + o);
      if (other == me || other == 0u) { continue; }
      near = min(near, length(vec2<f32>(o)));
      kind = max(kind, other >> 24u);
    }
    if (near < 1e8) { break; }
  }
  if (near > 1e8) { discard; }
  var cover = clamp(reach + 0.5 - near, 0.0, 1.0);
  if (me != 0u) { cover = clamp(reach + 1.0 - near, 0.0, 1.0); }
  // 빽빽함: 둘레 고리를 따라 부품이 몇 번 바뀌는가. 부품 둘의 경계는 두 번, 가는 막대는 네 번이다.
  // 작은 부품이 몰려 있으면 훨씬 많이 바뀌고, 그런 곳의 선은 옅게 해서 화면을 덮지 않게 한다.
  // 한쪽이 트여 있으면(고른 것들의 겉 테두리) 그대로 진하게 둔다.
  var turns = 0;
  var open = 0;
  var run = 0;
  var last = part_at(p + vec2<i32>(i32(round(e.look.z)), 0));
  for (var k = 1; k <= 32; k = k + 1) {  // 트인 곳이 고리의 처음과 끝에 걸쳐도 이어 세도록 두 바퀴
    let a = f32(k) * 0.39269908;
    let now = part_at(p + vec2<i32>(round(vec2<f32>(cos(a), sin(a)) * e.look.z)));
    if (k <= 16 && now != last) { turns = turns + 1; }
    run = select(0, run + 1, now == 0u);
    open = max(open, run);
    last = now;
  }
  let crowd = smoothstep(4.0, 9.0, f32(turns));
  let calm = max(1.0 - crowd, smoothstep(4.0, 6.0, f32(min(open, 16))));
  var color = e.hover;
  if (kind == 2u) { color = e.picked; }
  if (kind == 3u) { color = e.active_; }
  return vec4<f32>(color.rgb, color.a * cover * mix(e.look.w, 1.0, calm));
}
