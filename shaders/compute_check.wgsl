// 계산 셰이더 검사 (C7 0단계): RHI의 계산 파이프라인·3D 텍스처·저장 버퍼·간접 그리기를 두 백엔드에서 본다.
// cs_fill   입력: 없음. 출력: binding(10) 3D 저장 텍스처(rgba16float, 8×8×8)에 칸마다 (x, y, z)/7.
// cs_read   입력: binding(1) 샘플러, binding(2) cs_fill이 채운 3D 텍스처, binding(3) CPU가 채운 3D 텍스처(rgba8, 2×2×2).
//           출력: binding(6) 칸 512개의 읽은 값 + CPU 텍스처의 위 판 가운데 값 하나,
//                 binding(7) 간접 그리기 인자 (정점 3, 인스턴스 1, 0, 0),
//                 binding(8) 삼각형 꼭짓점 셋 (클립 좌표).
// 일 묶음 하나는 4×4×4 칸이다.

@group(0) @binding(1) var lin: sampler;
@group(0) @binding(2) var filled: texture_3d<f32>;
@group(0) @binding(3) var uploaded: texture_3d<f32>;
@group(0) @binding(6) var<storage, read_write> samples: array<vec4<f32>>;
@group(0) @binding(7) var<storage, read_write> args: array<u32>;
@group(0) @binding(8) var<storage, read_write> corners: array<vec4<f32>>;
@group(0) @binding(10) var volume: texture_storage_3d<rgba16float, write>;

const N: u32 = 8u;

@compute @workgroup_size(4, 4, 4)
fn cs_fill(@builtin(global_invocation_id) id: vec3<u32>) {
  if (any(id >= vec3<u32>(N))) { return; }
  textureStore(volume, id, vec4<f32>(vec3<f32>(id) / f32(N - 1u), 1.0));
}

@compute @workgroup_size(4, 4, 4)
fn cs_read(@builtin(global_invocation_id) id: vec3<u32>) {
  if (any(id >= vec3<u32>(N))) { return; }
  // 칸 가운데를 걸러 읽으면 그 칸 값이 그대로 나온다
  let uvw = (vec3<f32>(id) + 0.5) / f32(N);
  samples[id.x + N * (id.y + N * id.z)] = textureSampleLevel(filled, lin, uvw, 0.0);
  if (all(id == vec3<u32>(0u))) {
    samples[N * N * N] = textureSampleLevel(uploaded, lin, vec3<f32>(0.5, 0.5, 0.75), 0.0);
    args[0] = 3u;
    args[1] = 1u;
    args[2] = 0u;
    args[3] = 0u;
    corners[0] = vec4<f32>(0.0, 0.8, 0.0, 1.0);
    corners[1] = vec4<f32>(-0.8, -0.8, 0.0, 1.0);
    corners[2] = vec4<f32>(0.8, -0.8, 0.0, 1.0);
  }
}
