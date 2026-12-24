// 비·진눈깨비·눈 (자연현상 5단계): 카메라 둘레 상자 안 빗줄기·눈송이 (shaders/precip.wgsl, 패스 prism.render/precip).
// 방울 수는 세기에 비례하고 품질 단계의 최대를 넘지 않는다.
// 비 가림 지도(위에서 본 깊이)가 있으면 지붕·차양 밑의 방울을 지우고, 비가 닿는 자리에 튀는 물방울을 세운다.
#pragma once

#include <string>

#include "prism/gfx/environment.hpp"
#include "prism/gfx/rain_cover.hpp"
#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

struct PrecipFrame {
  double intensity = 0;        // 0..1
  gfx::PrecipKind kind = gfx::PrecipKind::Auto;  // 못 박은 종류 (Sleet이면 느린 빗줄기 한 겹)
  double snow = 0;             // 눈의 몫 0..1: 빗줄기와 눈송이를 이만큼 나눠 그린다
  Vec3 wind{0, 0, 0};          // 바람 (m/s, 엔진 좌표)
  Vec3 light{0, 0, 0};         // 방울이 받는 빛 (선형)
  double time = 0;             // 초
  uint32_t max_drops = 16000;  // 품질 단계의 최대
  gpu::TextureHandle cover_map;  // 비 가림 지도 (꺼져도 1×1 그림은 있어야 한다)
  const gfx::RainCover* cover = nullptr;  // 지도의 자리. 없으면 가리지 않고 튀지도 않는다
  bool streaks = true;
  bool splashes = true;
};

struct PrecipStats {
  uint32_t drops = 0, splashes = 0;
};

// 떨어지는 속도 (m/s): 종류마다의 빠르기 + 바람을 따르는 몫
Vec3 precip_fall(gfx::PrecipKind kind, const Vec3& wind);
// 가림 지도를 만들 방향: 비와 눈이 섞이면 두 기울기를 눈의 몫으로 섞는다
Vec3 precip_slant(gfx::PrecipKind kind, double snow, const Vec3& wind);

class PrecipRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  bool set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error);
  // 장면 색·깊이에 이어 그린다. 그린 수를 돌려준다
  PrecipStats draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, const Camera& cam,
                const Mat4& view_proj, const PrecipFrame& f);

private:
  gpu::PipelineHandle pipeline_;
  gpu::BufferHandle uniforms_;
};

}  // namespace prism::scene
