# GPU 층 (RHI)

엔진 코드는 Vulkan·WebGPU 타입을 직접 쓰지 않고 `prism::gpu::Device`(`engine/include/prism/gpu/device.hpp`)만 쓴다.
백엔드는 `engine/src/gpu/vulkan/`(네이티브)과 `engine/src/gpu/webgpu/`(웹)에 있다.

## 그리기

`create_pipeline`으로 그리기 파이프라인을 만들고 `render(pass, draws)`로 패스 하나를 그린다.
바인딩 규칙(유니폼 binding 0, 텍스처 1·3~7·12~15, 샘플러 2, 프레임 유니폼 8, 읽기 전용 저장 버퍼 9~11)은 `PipelineDesc` 주석에 있다.
저장 버퍼는 정점 셰이더에서도 읽을 수 있다 (계산 셰이더가 만든 입자 목록을 그릴 때).

`Draw::indirect`를 주면 간접 그리기다. 그릴 정점 수·인스턴스 수를 GPU가 `BufferUsage::Indirect` 버퍼에 적어 둔다.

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
