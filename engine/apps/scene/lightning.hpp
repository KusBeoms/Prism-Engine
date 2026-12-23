// 번개 줄기 그리개: gfx::lightning_bolt의 토막을 카메라 쪽을 보는 네모로 세워 장면 빛에 더한다 (shaders/lightning.wgsl).
#pragma once

#include <string>

#include "prism/gfx/environment.hpp"
#include "prism/gfx/rain_cover.hpp"
#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

struct BoltFrame {
  gfx::LightningFlash flash;  // intensity는 지금 밝기, started가 같으면 앞 프레임과 같은 번개다
  double cloud_base = 1500;   // m
  int detail = 7;             // 품질 단계 (gfx::lightning_bolt)
  double fog_density = 0;     // 안개 소광 (1/m)
  double luminance = 90;      // 심의 휘도
  uint32_t height = 1;        // 그리는 그림 높이 (px): 멀어도 줄기가 화소보다 가늘어지지 않게
};

class LightningRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  bool set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error);
  // 그린 토막 수. 줄기는 번개가 칠 때 한 번 만들고, 그때 눈 자리에 매여 카메라가 움직여도 따라오지 않는다
  uint32_t draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, const Camera& cam,
                const Mat4& view_proj, const BoltFrame& f);

private:
  gpu::PipelineHandle pipeline_;
  gpu::BufferHandle uniforms_, vertices_;
  uint64_t capacity_ = 0;
  uint32_t segments_ = 0;
  double started_ = -1, azimuth_ = 0, base_ = 0;
  int detail_ = 0;
  DVec3 origin_{};
};

}  // namespace prism::scene
