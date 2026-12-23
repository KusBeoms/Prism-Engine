// FFT 바다 (gfx/ocean_fft.hpp와 같은 식): 스펙트럼을 지금 시각으로 돌리고, 줄·칸 차례로 역푸리에 변환(제자리 radix-2)해 수면 옮김과 기울기 지도를 쓴다.
// 입력: binding(0) 유니폼 Sea, binding(6) 시각 0의 스펙트럼 (조각 셋 × N×N칸, xy h0(k), zw conj(h0(−k))), binding(7) 작업 버퍼 (칸마다 vec4 둘).
// 출력: binding(10) 옮김 지도 (x 밀림, 높이, z 밀림, ∂x밀림/∂z), binding(11) 기울기 지도 (∂높이/∂x, ∂높이/∂z, ∂x밀림/∂x, ∂z밀림/∂z).
//       지도는 조각 셋을 옆으로 이어 붙인 3(N+2) × (N+2)이고, 조각 둘레 한 칸은 반대쪽을 베껴 선형 필터가 이어진다.
// 진입점: cs_spectrum → cs_butterfly (2·log2 N번) → cs_resolve.

struct Sea {
  a: vec4<f32>,     // x 한 변 칸 수 N (128까지), y log2 N, z 시각/512초 (0..1), w 가로 밀림 배율
  size: vec4<f32>,  // 조각 한 변 (m)
  stage: vec4<f32>, // cs_butterfly: x 0이면 x 차례 1이면 z 차례, y 단계 (0부터)
}

@group(0) @binding(0) var<uniform> sea: Sea;
@group(0) @binding(6) var<storage, read_write> h0: array<vec4<f32>>;
@group(0) @binding(7) var<storage, read_write> work: array<vec4<f32>>;
@group(0) @binding(10) var move_map: texture_storage_2d<rgba16float, write>;
@group(0) @binding(11) var slope_map: texture_storage_2d<rgba16float, write>;

const TAU: f32 = 6.28318530718;

fn cmul(a: vec2<f32>, b: vec2<f32>) -> vec2<f32> {
  return vec2<f32>(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

@compute @workgroup_size(64)
fn cs_spectrum(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = u32(sea.a.x);
  let i = id.x;
  if (i >= 3u * n * n) { return; }
  let c = i / (n * n);
  let ix = i32(i % n);
  let iz = i32((i / n) % n);
  let half = i32(n / 2u);
  let m = vec2<f32>(f32(select(ix - i32(n), ix, ix < half)), f32(select(iz - i32(n), iz, iz < half)));
  let s = h0[i];
  let shift = 32u - u32(sea.a.y);
  let o = (c * n * n + (reverseBits(u32(iz)) >> shift) * n + (reverseBits(u32(ix)) >> shift)) * 2u;
  let l = length(m);
  if (l < 0.5) {
    work[o] = vec4<f32>(0.0);
    work[o + 1u] = vec4<f32>(0.0);
    return;
  }
  let k = m * TAU / sea.size[c];
  let turns = floor(sqrt(9.81 * length(k)) * 512.0 / TAU + 0.5);
  let ph = fract(turns * sea.a.z) * TAU;
  let e = vec2<f32>(cos(ph), sin(ph));
  let h = cmul(s.xy, vec2<f32>(e.x, -e.y)) + cmul(s.zw, e);
  let ih = vec2<f32>(-h.y, h.x);
  let u = m / l;
  // 실수 둘을 복소수 하나에 담는다: A + iB
  let dx = ih * u.x;
  let dz = ih * u.y;
  let jxz = -h * k.x * u.y;
  let sx = ih * k.x;
  let sz = ih * k.y;
  let jxx = -h * k.x * u.x;
  let jzz = -h * k.y * u.y;
  work[o] = vec4<f32>(dx.x - dz.y, dx.y + dz.x, h.x - jxz.y, h.y + jxz.x);
  work[o + 1u] = vec4<f32>(sx.x - sz.y, sx.y + sz.x, jxx.x - jzz.y, jxx.y + jzz.x);
}

// 역변환 한 단계: 짝끼리 겹치지 않는 나비를 제자리에서 (스펙트럼을 비트 뒤집은 차례로 써 두었다)
@compute @workgroup_size(64)
fn cs_butterfly(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = u32(sea.a.x);
  if (id.x >= 3u * n * n / 2u) { return; }
  let s = u32(sea.stage.y);
  let half = 1u << s;
  let b = id.x % (n / 2u);
  let line = id.x / (n / 2u);
  let j = b & (half - 1u);
  let at = ((b >> s) << (s + 1u)) + j;
  // x 차례는 줄마다, z 차례는 칸마다
  var base = line * n;
  var stride = 1u;
  if (sea.stage.x > 0.5) {
    base = (line / n) * n * n + line % n;
    stride = n;
  }
  let p = (base + at * stride) * 2u;
  let q = p + half * stride * 2u;
  let ang = TAU * f32(j) / f32(2u * half);
  let w = vec2<f32>(cos(ang), sin(ang));
  for (var k = 0u; k < 2u; k = k + 1u) {
    let u = work[p + k];
    let v = work[q + k];
    let t = vec4<f32>(cmul(v.xy, w), cmul(v.zw, w));
    work[p + k] = u + t;
    work[q + k] = u - t;
  }
}

@compute @workgroup_size(8, 8)
fn cs_resolve(@builtin(global_invocation_id) id: vec3<u32>) {
  let n = u32(sea.a.x);
  let tile = n + 2u;
  if (id.x >= 3u * tile || id.y >= tile) { return; }
  let c = id.x / tile;
  let x = (id.x % tile + n - 1u) % n;
  let z = (id.y + n - 1u) % n;
  let i = (c * n * n + z * n + x) * 2u;
  let a = work[i];
  let b = work[i + 1u];
  let chop = sea.a.w;
  textureStore(move_map, vec2<i32>(id.xy), vec4<f32>(a.x * chop, a.z, a.y * chop, a.w * chop));
  textureStore(slope_map, vec2<i32>(id.xy), vec4<f32>(b.x, b.y, b.z * chop, b.w * chop));
}
