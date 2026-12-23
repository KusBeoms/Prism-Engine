# GPU 층 (RHI)

엔진 코드는 Vulkan·WebGPU 타입을 직접 쓰지 않고 `prism::gpu::Device`(`engine/include/prism/gpu/device.hpp`)만 쓴다.
백엔드는 `engine/src/gpu/vulkan/`(리눅스·윈도우), `engine/src/gpu/metal/`(macOS), `engine/src/gpu/webgpu/`(웹)에 있다.

네이티브는 `create_native_device`로 장치를 만든다. macOS는 Metal, 그 밖은 Vulkan이다. macOS에서 `PRISM_GPU=vulkan`을 주면 MoltenVK로 돈다(두 백엔드를 견줄 때). 쓰는 백엔드는 `viewer.stats`의 `backend`에 나온다.
Metal 셰이더(MSL)도 WGSL 한 벌에서 naga로 만든다. Metal의 검사 층은 `MTL_DEBUG_LAYER=1`로 켠다.

## 그리기

`create_pipeline`으로 그리기 파이프라인을 만들고 `render(pass, draws)`로 패스 하나를 그린다.
바인딩 규칙(유니폼 binding 0, 텍스처 1·3~7·12~15, 샘플러 2, 프레임 유니폼 8, 읽기 전용 저장 버퍼 9~11)은 `PipelineDesc` 주석에 있다.
저장 버퍼는 정점 셰이더에서도 읽을 수 있다 (계산 셰이더가 만든 입자 목록을 그릴 때).

`Draw::indirect`를 주면 간접 그리기다. 그릴 정점 수·인스턴스 수를 GPU가 `BufferUsage::Indirect` 버퍼에 적어 둔다.

## 하드웨어 광선 추적

`Device::ray_query()`가 참인 장치(Vulkan의 `VK_KHR_ray_query`와 `VK_KHR_acceleration_structure`, macOS의 Metal 광선 추적)에서만 된다. MoltenVK와 웹은 거짓이다.

- `build_mesh_accels`가 메시마다 아래층을, `build_scene_accel`이 인스턴스 목록으로 위층을 짓는다. `Draw::accel`에 위층을 주면 셰이더의 광선 질의 판으로 그리고 binding 18에 묶는다. 비우면 소프트웨어 판이다.
- 엔진에서 가속 구조를 만들고 지우는 곳은 `engine/apps/scene/rt_accel.cpp` 하나다. 소프트웨어 BVH(`gfx::RtScene`)와 같은 삼각형·인스턴스 순서를 쓰고, 재질은 그 버퍼에서 읽는다.
- 셰이더는 원문 한 벌이다. `rt_trace` 안의 `rt sw begin … rt sw end` 구간을 빌드가 `shaders/rt_query.inc.wgsl`로 바꿔 두 번째 SPIR-V(macOS는 MSL도)를 만든다(`prism_add_shaders`의 `RAY_QUERY`). 광선은 모두 이 함수를 지난다.
- 짓는 시간은 성능 창에 `prism.render/accel`로 나온다. 가속 구조 메모리는 버퍼 메모리에 든다. 지은 뒤 압축은 아직 하지 않는다.
- `gpu.material`은 장치가 광선 질의를 받으면 같은 장면을 두 방식으로 그려 견준다(`PRISM_REQUIRE_RAY_QUERY=1`이면 못 받을 때 실패). lavapipe는 광선 질의 셰이더에서 죽을 때가 있어(25.2.8은 늘, 26.3.2는 CPU에 따라) 엔진이 하드웨어 경로를 끈다. 그래서 CI는 하드웨어 경로를 검사하지 않는다.

## 계산 셰이더 (자연현상·효과 0단계)

구름 잡음, 볼륨 안개, 바람 격자, 입자, 바다 파도처럼 GPU가 데이터를 만드는 일은 계산 셰이더로 한다.

```cpp
gpu::ComputePipelineDesc cd;
cd.shader = &shaders::my_effect;   // WGSL, 진입점 cs_main
cd.uniform_size = sizeof(MyUniforms);
cd.textures = 1;                   // binding 2: 샘플러로 읽는 텍스처 (binding 1이 샘플러)
cd.texture_3d[0] = true;           // 3D 텍스처
cd.buffers = 1;                    // binding 6: 읽고 쓰는 저장 버퍼
cd.images = 1;                     // binding 10: 쓰기 전용 저장 텍스처
cd.image_format[0] = gpu::Format::RGBA16Float;
gpu::PipelineHandle p = device.create_compute_pipeline(cd);

gpu::Dispatch d;
d.pipeline = p;
d.x = 16; d.y = 16; d.z = 1;       // 일 묶음 수
d.uniforms = ubo;
d.textures[0] = noise_volume;
d.buffers[0] = particles;
d.images[0] = output;
device.compute(std::span(&d, 1), "my effect");  // GPU 타이머에 이 이름으로 보인다
```

| binding | 내용 | 상한 |
|---|---|---|
| 0 | 유니폼 블록 (동적 오프셋) | 하나 |
| 1 | 샘플러 (선형, `repeat`면 되풀이) | 하나 |
| 2~5 | 샘플러로 읽는 텍스처 (2D 또는 3D) | 4 |
| 6~9 | 읽고 쓰는 저장 버퍼 | 4 |
| 10~11 | 쓰기 전용 저장 텍스처 (2D 또는 3D) | 2 |

- 한 번의 `compute`에 디스패치 여럿을 넘기면 차례로 돌고, 앞 디스패치가 쓴 것을 뒤 디스패치가 읽는다.
- 3D 텍스처는 `TextureDesc::depth > 1`로 만든다. 그리기 대상은 될 수 없고 계산 셰이더만 읽고 쓴다. `write_texture`로 CPU에서 채울 수도 있다 (판을 깊이 순서로 잇는다).
- 저장 텍스처(`TextureDesc::storage`)의 꼴은 RGBA8, RGBA16F, R32F, RGBA32F다 (WebGPU 기본 저장 꼴). R32F·RGBA32F는 샘플러로 걸러 읽을 수 없다.
- `read_buffer`로 저장 버퍼를 CPU로 읽는다. Vulkan은 바로, WebGPU는 다음 이벤트 루프에 콜백이 불린다. 매 프레임 쓰면 프레임이 기다리므로 시험과 드문 사건(입자 부딪힘 모음)에만 쓴다.

검사 앱 `prism_compute`(`engine/apps/compute/`)가 두 백엔드에서 이 기능을 모두 본다: ctest `gpu.compute.vulkan`, 웹 CI "계산 셰이더".
