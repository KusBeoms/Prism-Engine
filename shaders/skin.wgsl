// 뼈대 메시 굽기 (A4): 기본자세 정점을 뼈 행렬로 옮겨 그리기 정점 버퍼에 쓴다. 그림자·깊이·본 그리기가 이 버퍼 하나를 같이 읽는다.
// 입력: binding(0) 유니폼 Skin, binding(6) 기본자세 정점 (NodeVertex, f32 11개씩), binding(7) 정점마다 뼈 (번호 둘씩 묶은 u32 둘 + 무게 f32 넷),
//       binding(8) 뼈 행렬 (뼈마다 vec4 셋 = 3×4 행 우선).
// 출력: binding(9) 구운 정점 (NodeVertex, f32 11개씩. 색과 UV는 그대로 옮긴다).

struct Skin {
  a: vec4<u32>,  // x 정점 수, y 이 메시의 첫 행렬 번호
}

@group(0) @binding(0) var<uniform> u: Skin;
@group(0) @binding(6) var<storage, read_write> rest: array<f32>;
@group(0) @binding(7) var<storage, read_write> bones: array<u32>;
@group(0) @binding(8) var<storage, read_write> palette: array<vec4<f32>>;
@group(0) @binding(9) var<storage, read_write> posed: array<f32>;

@compute @workgroup_size(64)
fn cs_main(@builtin(global_invocation_id) id: vec3<u32>, @builtin(num_workgroups) groups: vec3<u32>) {
  let i = id.x + id.y * groups.x * 64u;
  if (i >= u.a.x) { return; }
  let at = i * 11u;
  let bone = i * 6u;
  let p = vec4<f32>(rest[at], rest[at + 1u], rest[at + 2u], 1.0);
  let n = vec4<f32>(rest[at + 3u], rest[at + 4u], rest[at + 5u], 0.0);
  var r0 = vec4<f32>(0.0);
  var r1 = vec4<f32>(0.0);
  var r2 = vec4<f32>(0.0);
  var sum = 0.0;
  for (var k = 0u; k < 4u; k = k + 1u) {
    let w = bitcast<f32>(bones[bone + 2u + k]);
    let pair = bones[bone + (k >> 1u)];
    let j = (u.a.y + ((pair >> ((k & 1u) * 16u)) & 0xffffu)) * 3u;
    r0 = r0 + palette[j] * w;
    r1 = r1 + palette[j + 1u] * w;
    r2 = r2 + palette[j + 2u] * w;
    sum = sum + w;
  }
  var q = p.xyz;
  var m = n.xyz;
  if (sum > 1e-6) {
    q = vec3<f32>(dot(r0, p), dot(r1, p), dot(r2, p)) / sum;
    let t = vec3<f32>(dot(r0, n), dot(r1, n), dot(r2, n));
    let l = length(t);
    if (l > 1e-9) { m = t / l; }
  }
  posed[at] = q.x;
  posed[at + 1u] = q.y;
  posed[at + 2u] = q.z;
  posed[at + 3u] = m.x;
  posed[at + 4u] = m.y;
  posed[at + 5u] = m.z;
  for (var k = 6u; k < 11u; k = k + 1u) { posed[at + k] = rest[at + k]; }
}
