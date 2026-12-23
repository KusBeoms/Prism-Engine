// 볼륨 구름 (자연현상 3단계): 구름 층을 반 해상도로 광선 진행하고(계산 셰이더) 시간으로 쌓은 뒤 HDR 장면에 합친다.
//   잡음  prism.render/clouds  처음 한 번: 모양 부피 64³, 세부 부피 32³ (clouds_noise.wgsl)
//   진행  prism.render/clouds  반 해상도 구름 그림 (clouds.wgsl cs_march), 앞 프레임 그림과 섞기
//   합치기 prism.render/clouds 장면 × 투과율 + 흩어진 빛 → 새 HDR 그림 (알파 = 거리는 그대로)
//   그림자 prism.render/cloud_shadow 카메라 둘레 땅에 닿는 해빛 비율 지도 (cs_shadow). 재질·안개가 해빛에 곱한다
// 볼륨 구름을 그리는 프레임에는 하늘 패스의 판 구름을 끈다.
#pragma once

#include <string>

#include "prism/gfx/cloud_shadow.hpp"
#include "prism/gfx/render_settings.hpp"
#include "prism/gpu/device.hpp"
#include "prism/math.hpp"

namespace prism::scene {

struct CloudFrame {
  Mat4 inv_view_proj;       // 카메라 상대 (흔들림 뺀 것)
  Mat4 prev_view_proj;      // 앞 프레임 (카메라 이동 넣은 것)
  double eye_y = 0;         // 눈 높이 (m)
  double noise_x = 0, noise_z = 0;  // 잡음 자리의 눈 xz (바람 포함, 접은 값)
  Vec3 sun_dir{0, 1, 0};
  Vec3 sun_color{1, 1, 1};  // 구름에 닿는 직사광 (구름 가림 빼고)
  Vec3 amb_top{0.3f, 0.4f, 0.6f};
  Vec3 amb_bottom{0.1f, 0.1f, 0.1f};
  bool reset = false;       // 앞 프레임 그림을 버린다 (장면이 확 바뀜)
};

class CloudRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  bool set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error);
  // scene(HDR, 알파 = 거리)을 읽어 out(같은 크기 HDR)에 구름을 합친다. 성공하면 참
  bool render(gpu::Device& device, const gfx::RenderSettings& s, const CloudFrame& f, gpu::TextureHandle scene,
              gpu::TextureHandle out, uint32_t width, uint32_t height);
  // 구름 그림자 지도를 만든다 (장면보다 먼저). dim은 해빛에 이미 곱해 둔 고른 어두움, strength는 그림자 세기 0..1.
  // flat이면 볼륨 구름 대신 하늘 패스의 판 구름(같은 무늬). 만들지 못하면 빈 손잡이. 자리 계산은 map에 적는다
  gpu::TextureHandle render_shadow(gpu::Device& device, const gfx::RenderSettings& s, const CloudFrame& f, double dim,
                                   double strength, gfx::CloudShadowMap& map, bool flat);
  void release_targets(gpu::Device& device);
  bool noise_ready() const { return noise_ready_; }

private:
  bool make_noise(gpu::Device& device);
  gpu::PipelineHandle shape_, detail_, march_, shadow_, shadow_flat_, apply_;
  gpu::TextureHandle shape_tex_, detail_tex_;
  gpu::TextureHandle cloud_[2];
  uint32_t cw_ = 0, ch_ = 0;
  int ping_ = 0;
  bool history_ = false;
  bool noise_ready_ = false;
  uint32_t frame_ = 0;
  gpu::BufferHandle uniforms_, shadow_uniforms_;
  gpu::TextureHandle shadow_tex_;
  uint32_t shadow_n_ = 0;
};

}  // namespace prism::scene
