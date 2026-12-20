// 볼륨 구름의 잡음 부피 (자연현상 3단계). 장치를 만들 때 한 번 돈다. 가장자리가 이어져 되풀이 샘플러로 읽는다.
// cs_shape   출력 binding(10) 3D rgba16float 64³: r 펄린-워리(덩어리 모양), g·b·a 워리 fbm (주파수 4·8·16)
// cs_detail  출력 binding(10) 3D rgba16float 32³: r·g·b 워리 (주파수 8·16·32), a 그 fbm (가장자리 침식용)
// 일 묶음 하나는 4×4×4 칸이다.

// ---- 잡음 ----

fn hash_u32(x0: u32) -> u32 {
  var x = x0;
  x = x ^ (x >> 16u);
  x = x * 0x7feb352du;
  x = x ^ (x >> 15u);
  x = x * 0x846ca68bu;
  x = x ^ (x >> 16u);
  return x;
}

fn hash3(c: vec3<i32>, seed: u32) -> vec3<f32> {
  let h = hash_u32(bitcast<u32>(c.x) ^ hash_u32(bitcast<u32>(c.y) ^ hash_u32(bitcast<u32>(c.z) ^ hash_u32(seed))));
  let h2 = hash_u32(h ^ 0x9e3779b9u);
  let h3 = hash_u32(h2 ^ 0x85ebca6bu);
  return vec3<f32>(f32(h & 0xffffu), f32(h2 & 0xffffu), f32(h3 & 0xffffu)) / 65535.0;
}

fn wrap3(c: vec3<i32>, n: i32) -> vec3<i32> { return ((c % n) + n) % n; }

// 가장자리가 이어지는 워리 (가까운 점 거리 → 1 - 거리)
fn worley(p: vec3<f32>, freq: i32, seed: u32) -> f32 {
  let q = p * f32(freq);
  let cell = vec3<i32>(floor(q));
  var best = 10.0;
  for (var z = -1; z <= 1; z++) {
    for (var y = -1; y <= 1; y++) {
      for (var x = -1; x <= 1; x++) {
        let c = cell + vec3<i32>(x, y, z);
        let f = vec3<f32>(c) + hash3(wrap3(c, freq), seed);
        best = min(best, length(f - q));
      }
    }
  }
  return clamp(1.0 - best, 0.0, 1.0);
}

// 가장자리가 이어지는 값 잡음 fbm
fn vnoise3(p: vec3<f32>, freq: i32, seed: u32) -> f32 {
  let q = p * f32(freq);
  let i = vec3<i32>(floor(q));
  var t = q - floor(q);
  t = t * t * (3.0 - 2.0 * t);
  var c: array<f32, 8>;
  for (var k = 0; k < 8; k++) {
    let o = vec3<i32>(k & 1, (k >> 1) & 1, (k >> 2) & 1);
    c[k] = hash3(wrap3(i + o, freq), seed).x;
  }
  let a = mix(mix(c[0], c[1], t.x), mix(c[2], c[3], t.x), t.y);
  let b = mix(mix(c[4], c[5], t.x), mix(c[6], c[7], t.x), t.y);
  return mix(a, b, t.z);
}

fn remap(v: f32, a: f32, b: f32, c: f32, d: f32) -> f32 {
  return c + (v - a) / max(b - a, 1e-5) * (d - c);
}

@group(0) @binding(10) var noise_out: texture_storage_3d<rgba16float, write>;

@compute @workgroup_size(4, 4, 4)
fn cs_shape(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = 64u;
  if (any(id >= vec3<u32>(n))) { return; }
  let p = (vec3<f32>(id) + 0.5) / f32(n);
  let w1 = worley(p, 4, 11u);
  let w2 = worley(p, 8, 12u);
  let w3 = worley(p, 16, 13u);
  // 값 잡음 fbm은 0.5 둘레로 좁으니 넓게 펴고, 워리(둥근 덩어리)와 섞는다
  let perlin = smoothstep(0.25, 0.75, vnoise3(p, 4, 21u) * 0.5 + vnoise3(p, 8, 22u) * 0.3 + vnoise3(p, 16, 23u) * 0.2);
  let wf = w1 * 0.625 + w2 * 0.25 + w3 * 0.125;
  let pw = clamp(perlin * 0.55 + smoothstep(0.2, 0.95, w1) * 0.65 - 0.15, 0.0, 1.0);
  textureStore(noise_out, id, vec4<f32>(pw, smoothstep(0.3, 0.85, wf), w2 * 0.625 + w3 * 0.375, w3));
}

@compute @workgroup_size(4, 4, 4)
fn cs_detail(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = 32u;
  if (any(id >= vec3<u32>(n))) { return; }
  let p = (vec3<f32>(id) + 0.5) / f32(n);
  let w1 = worley(p, 8, 31u);
  let w2 = worley(p, 16, 32u);
  let w3 = worley(p, 32, 33u);
  textureStore(noise_out, id, vec4<f32>(w1, w2, w3, w1 * 0.625 + w2 * 0.25 + w3 * 0.125));
}

