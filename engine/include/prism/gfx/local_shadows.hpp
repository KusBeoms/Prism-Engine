// 점·스포트·면광의 그림자 지도: 그림자를 드리우는 광원 가운데 가깝고 센 몇 개만 골라, 광원에서 본 깊이를
// 해 그림자 아틀라스 아래쪽 자리에 칸으로 그린다. 칸 자리는 프레임마다 다시 나눈다.
//   스포트(바깥 각 120도 이하)  칸 하나
//   점·넓은 스포트              큐브 여섯 면 (넓은 스포트는 뒤쪽 면을 뺀다)
//   면광                        앞쪽 반구라 뒤를 뺀 다섯 면. 가운데에서 본 지도를 면 크기만큼 흐리게 읽는다
// 면마다 (u, v, w) 축은 광원 틀(R 가로, U = F × R, F 비추는 쪽)을 돌려 쓴다. 셰이더(pbr·material.wgsl의 local_face)와 같다:
//   0 (R, U, F)  1 (U, F, R)  2 (U, F, -R)  3 (F, R, U)  4 (F, R, -U)  5 (R, U, -F)
// 칸 안 자리 = 가운데 + (u, v)/w · cot · 크기/2 (px). 담는 깊이 = 1 - w / 닿는 거리.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "prism/gfx/lights.hpp"
#include "prism/math.hpp"

namespace prism::gfx {

inline constexpr int kMaxLocalShadows = 8;
inline constexpr int kLocalShadowFaces = 6;
inline constexpr uint32_t kLocalShadowMinTile = 128;
inline constexpr float kLocalShadowNear = 0.05f;  // 이보다 가까운 것(전구 알)은 드리우지 않는다 (m)

struct LocalShadowFace {
  int light = 0;                 // 넘겨받은 목록의 번호
  int face = 0;
  uint32_t x = 0, y = 0, size = 0;  // 아틀라스 자리 안에서 (px)
  float cot = 1;
};

struct LocalShadowPlan {
  std::vector<LocalShadowFace> faces;
  uint32_t height = 0;  // 쓴 높이 (px)
};

// 이 광원이 쓰는 면인가
bool local_shadow_face_used(const Light& l, int face);
// lights: 중요한 것부터. 폭 width × 높이 max_height 안에 들어갈 때까지 덜 중요한 것부터 칸을 반으로 줄인다.
// 큐브 면 한 칸은 광원 해상도의 반이다 (여섯 장이라). 한 칸은 max_tile을 넘지 않는다.
LocalShadowPlan plan_local_shadows(std::span<const Light> lights, uint32_t width, uint32_t max_height, uint32_t max_tile);

// 면의 축 셋 (u, v, w)
std::array<Vec3, 3> local_shadow_axes(const Light& l, int face);
// 광원 상대 위치 → 아틀라스(atlas_w × atlas_h) 클립. 칸은 (x, y)에서 size만큼. w는 면 축 거리
Mat4 local_shadow_matrix(const Light& l, const LocalShadowFace& f, uint32_t x, uint32_t y, uint32_t atlas_w,
                         uint32_t atlas_h);
// 광원 상대 구가 이 면의 절두체에 걸치는가
bool local_shadow_sees(const Light& l, const LocalShadowFace& f, Vec3 center, float radius);

}  // namespace prism::gfx
