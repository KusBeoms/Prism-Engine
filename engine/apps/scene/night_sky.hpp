// 밤하늘·무지개·오로라 (자연현상 8단계, shaders/night_sky.wgsl, 패스 prism.render/night_sky):
// 하늘 패스 바로 뒤에 하늘 위에 더한다. 별은 지방 항성시·위도로 돌고(gfx::equatorial_from_world), 빛 공해·달·박명이
// 한계 등급을 낮춘다. 달은 진짜 자리와 위상(시간대가 켜져 있으면), 무지개는 해 반대쪽, 오로라는 높은 커튼.
#pragma once

#include <string>

#include "prism/gfx/render_settings.hpp"
#include "prism/gpu/device.hpp"
#include "prism/math.hpp"

namespace prism::scene {

struct NightSkyFrame {
  Mat4 inv_view_proj;
  Mat4 view_proj;   // 카메라 상대 (별 네모)
  float pixel = 1e-3f;  // 화소 하나의 각 (rad)
  Vec4 rect;
  std::array<double, 3> sun_dir{0, 1, 0};     // 진짜 해 쪽 (지평선 아래여도)
  std::array<double, 3> moon_dir{0, 1, 0};
  double moon_phase = 0.5;                    // 0 삭 .. 0.5 보름
  std::array<double, 3> moon_color{0, 0, 0};  // 원반 휘도 (보름, 대기 밖)
  std::array<double, 3> rainbow_light{0, 0, 0};
  double clear_sky = 1;                       // 구름이 가리지 않은 몫
  double time = 0;                            // 초 (반짝임·오로라)
};

struct NightSkyStats {
  bool drawn = false;
  double limiting_magnitude = 0;  // 보이는 가장 흐린 별 등급 (별을 안 그리면 0)
  double rainbow = 0;
  uint32_t stars = 0, planets = 0;  // 그린 수
};

class NightSkyRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  bool set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error);
  // 이 프레임에 그릴 것이 있는가. 없으면 draw는 아무 패스도 열지 않는다
  bool shown(const gfx::RenderSettings& s, const NightSkyFrame& f) const;
  NightSkyStats draw(gpu::Device& device, gpu::TextureHandle color, const gfx::RenderSettings& s, const NightSkyFrame& f);

private:
  gpu::PipelineHandle pipeline_;
  gpu::PipelineHandle star_pipeline_;
  gpu::BufferHandle uniforms_;  // 칸 둘: 밤하늘, 별
  gpu::BufferHandle star_vertices_, planet_vertices_;
  gpu::TextureHandle moon_;  // 달 앞면 (moon_near.png)
};

}  // namespace prism::scene
