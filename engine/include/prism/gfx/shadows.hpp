// 해(또는 방향 광원) 단계 그림자 (C3a 183·223): 카메라 앞을 거리로 몇 단계로 나누고, 단계마다 빛 쪽에서 본
// 정사영 그림자 지도를 아틀라스(2×2 칸)의 한 칸에 그린다.
//   - 나누기: 로그 나누기와 고른 나누기를 split(0..1)로 섞는다 (1이면 로그: 가까이 촘촘, 0이면 고르게)
//   - 단계마다 그 거리 구간을 감싸는 구를 잡아 그 구를 덮는 정사영을 쓴다 (카메라가 돌아도 크기가 그대로)
//   - 구의 가운데를 텍셀 단위로 월드에 붙여 카메라가 움직여도 그림자 가장자리가 떨리지 않는다
// 셰이더(pbr.wgsl·material.wgsl의 sun_shadow)는 카메라 상대 위치를 받아 sample 행렬로 아틀라스 픽셀을 찾는다.
#pragma once

#include <array>

#include "prism/math.hpp"

namespace prism::gfx {

inline constexpr int kMaxCascades = 4;

struct CascadeInput {
  DVec3 eye;                 // 카메라 월드 자리 (텍셀 붙이기에만 쓴다)
  Vec3 forward{0, 0, -1};    // 카메라가 보는 쪽 (정규화)
  Vec3 up{0, 1, 0};          // 카메라 위쪽 (forward와 수직이 아니어도 된다)
  float fov_y = 1.0f;        // 라디안
  float aspect = 1.0f;
  float near_plane = 0.1f;
  Vec3 to_light{0, 1, 0};    // 받는 점에서 빛 쪽 (정규화)
  double distance = 200;     // 그림자가 보이는 가장 먼 거리 (m)
  int count = 4;             // 단계 수 (1..4)
  double split = 0.75;       // 로그·고른 나누기 섞기
  int tile = 1024;           // 아틀라스 한 칸 (px)
  double reach = 400;        // 구 밖 빛 쪽으로 얼마나 더 멀리서 드리우는 것까지 넣을지 (m)
};

struct CascadeSet {
  int count = 0;
  std::array<float, kMaxCascades> splits{};  // 단계마다 끝 거리 (카메라에서, m)
  std::array<float, kMaxCascades> texel{};   // 단계마다 그림자 텍셀의 월드 크기 (m)
  std::array<float, kMaxCascades> radius{};  // 단계 구의 반지름 (m)
  std::array<Vec3, kMaxCascades> center{};   // 단계 구의 가운데 (카메라 상대)
  // 카메라 상대 위치 → 클립 (그리기용: x·y는 그 칸 자리, z 0..1 빛에 가까울수록 큼, w 1)
  std::array<Mat4, kMaxCascades> raster{};
  // 카메라 상대 위치 → (아틀라스 x·y 픽셀, 같은 깊이) (셰이더용)
  std::array<Mat4, kMaxCascades> sample{};
};

// 나누기 거리만 (시험·패널 미리보기)
std::array<double, kMaxCascades> cascade_splits(double near_plane, double distance, int count, double split);
CascadeSet compute_cascades(const CascadeInput& in);

// 깊이(0..1) ↔ 아틀라스 RGBA16F 두 칸 (r + g/1024). 셰이더와 같은 식.
inline std::array<float, 2> encode_shadow_depth(float d) {
  const float k = d * 1024.0f;
  const float hi = float(int(k));
  return {hi / 1024.0f, k - hi};
}

}  // namespace prism::gfx
