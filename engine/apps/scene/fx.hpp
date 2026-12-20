// 자국(GPU 데칼)과 열 아지랑이 그리기 (자연현상 9단계, shaders/fx.wgsl):
//   prism.fx/decals  불투명한 것을 다 그린 뒤 장면을 복사하고, 자국 상자마다 장면 면에 무늬를 곱한다 (가까운 256개)
//   prism.fx/haze    입자까지 그린 장면 복사본을 뜨거운 공(불·폭발)과 먼 땅 위 공기만큼 비틀어 다시 쓴다
#pragma once

#include <array>
#include <string>
#include <vector>

#include "prism/gpu/device.hpp"
#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::scene {

inline constexpr int kMaxDrawnFxDecals = 256;
inline constexpr int kMaxHotSpheres = 8;

struct FxDecalDraw {
  std::array<double, 3> position{0, 0, 0};  // camera.eye와 같은 공간
  std::array<double, 3> normal{0, 1, 0};
  double size = 1;                           // 한 변 (m)
  int kind = 0;                              // 0 그을음, 1 검댕, 2 젖은 자국, 3 금, 4 낙엽, 5 물감
  double alpha = 1;                          // 진하기 (사라질 때 줄어든다)
  double angle = 0;                          // 법선 둘레 돌림 (도)
};

struct FxFrameInput {
  std::vector<FxDecalDraw> decals;
  std::vector<std::array<double, 4>> hot;    // 뜨거운 공: xyz (camera.eye 공간), w 반지름 (m)
  double ground_haze = 0;                    // 먼 땅 위 아지랑이 0..1
  double time = 0;
};

class FxRenderer {
public:
  bool init(gpu::Device& device, std::string* error);
  void shutdown(gpu::Device& device);
  bool set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error);
  // 그린 자국 수
  int draw_decals(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle scene_copy, uint32_t w, uint32_t h,
                  const Camera& cam, const Mat4& view_proj, const FxFrameInput& in);
  // 비틀었으면 참
  bool draw_haze(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle scene_copy, uint32_t w, uint32_t h,
                 const Camera& cam, const Mat4& inv_view_proj, const FxFrameInput& in);
  static bool haze_wanted(const FxFrameInput& in) { return in.ground_haze > 0.001 || !in.hot.empty(); }

private:
  gpu::PipelineHandle decal_, haze_;
  gpu::BufferHandle uniforms_, frame_;
};

}  // namespace prism::scene
