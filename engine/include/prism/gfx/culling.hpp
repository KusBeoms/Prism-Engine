// 컬링 (C3c-3 429): 시야 절두체로 화면 밖을 빼고, 낮은 해상도 CPU 깊이 그림(가리개: 건물·큰 상자)으로 가려진 것을 뺀다.
// 모든 값은 월드 좌표(double)로 받고, 안에서 카메라 상대 float로 잰다. 감싸는 구로만 시험하므로 보수적이다:
// 빼는 것은 확실히 안 보이는 것뿐이고, 애매하면 그린다.
//   가리개 삼각형은 세 꼭짓점 중 가장 먼 깊이로 칠한다(실제보다 멀게) → 가린다고 잘못 말하지 않는다.
//   가까운 면을 넘는 가리개 삼각형은 칠하지 않는다. 시험할 구가 가까운 면에 걸리면 보인다고 본다.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "prism/math.hpp"
#include "prism/world/camera.hpp"

namespace prism::gfx {

class Culler {
public:
  enum class Result { Visible, Frustum, Occluded };

  // camera: 컬링 기준 카메라 (얼려 둔 것일 수 있다). aspect: 3D 뷰 가로/세로. occlusion이 거짓이면 절두체만.
  void begin(const Camera& camera, float aspect, bool occlusion, int width = 160, int height = 90);
  // 가리개 상자의 여덟 꼭짓점 (월드). i번째는 x = i&1, y = i&2, z = i&4 쪽.
  void add_box(const std::array<DVec3, 8>& corners);
  // 감싸는 구가 보이는가
  Result test(DVec3 center, double radius) const;
  bool frustum_visible(DVec3 center, double radius) const;

  bool active() const { return active_; }
  void disable() { active_ = false; }
  bool occlusion() const { return occlusion_; }
  int occluders() const { return occluders_; }
  DVec3 eye() const { return eye_; }
  int width() const { return w_; }
  int height() const { return h_; }
  // 시험·보기용: 픽셀 깊이 (가리개가 없으면 아주 큰 값)
  float depth_at(int x, int y) const { return depth_[size_t(y) * size_t(w_) + size_t(x)]; }

private:
  struct Clip {
    float x, y, w;
  };
  Clip project(DVec3 world) const;
  bool active_ = false, occlusion_ = false;
  DVec3 eye_;
  Mat4 vp_;
  float near_ = 0.1f;
  std::array<std::array<float, 4>, 6> planes_{};
  int plane_count_ = 0;
  int w_ = 0, h_ = 0;
  int occluders_ = 0;
  std::vector<float> depth_;
};

}  // namespace prism::gfx
