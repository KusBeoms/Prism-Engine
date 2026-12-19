// 비·진눈깨비·눈 (자연현상 5단계): 카메라 둘레 상자 안 빗줄기·눈송이 (shaders/precip.wgsl, 패스 prism.render/precip).
// 방울 수는 세기에 비례하고 품질 단계의 최대를 넘지 않는다. 지붕 밑 가림은 아직 없다.
#pragma once

#include <string>

#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

struct PrecipFrame {
  double intensity = 0;        // 0..1
  int kind = 0;                // 0 비, 1 진눈깨비, 2 눈
  Vec3 wind{0, 0, 0};          // 바람 (m/s, 엔진 좌표)
  Vec3 light{0, 0, 0};         // 방울이 받는 빛 (선형)
  double time = 0;             // 초
  uint32_t max_drops = 16000;  // 품질 단계의 최대
};

class PrecipRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  bool set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error);
  // 장면 색·깊이에 이어 그린다. 그린 방울 수를 돌려준다
  uint32_t draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, const Camera& cam,
                const Mat4& view_proj, const PrecipFrame& f);

private:
  gpu::PipelineHandle pipeline_;
  gpu::BufferHandle uniforms_;
};

}  // namespace prism::scene
