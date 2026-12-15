#pragma once
// 전시·시험장용 샘플(kit/samples.ts)과 벤치 시험장(kit/proving-ground.ts).
// 같은 시드 → 같은 모양.
#include <cstddef>
#include <array>
#include <optional>

#include "prism/kit/geo.hpp"

namespace prism::kit {

// 조명 받는 면(solid) + 조명 무시 면(glow: 창문·전구)
struct Part {
  Geo solid;
  std::optional<Geo> glow;
};

Part sample_building(int seed);
// kind: 0 소나무, 1 둥근 나무, 2 포플러
Part sample_tree(int kind, int seed = 1);
Part sample_rock(int seed);
Part sample_lamp();

struct Shot {
  const char* id;
  const char* label;
  std::array<double, 3> position;
  std::array<double, 3> target;
};
// 카메라 8곳: 거리, 교차로, 정면, 공원, 낮은 각도, 비스듬한 위, 조감, 먼 지평선
extern const std::array<Shot, 8> kShots;

struct ProvingGround {
  Geo solid;  // 조명 받는 건물·바닥
  Geo props;  // 나무·가로등
  Geo glow;   // 조명 무시(창문·전구)
  int buildings = 0;
};
ProvingGround build_proving_ground(int seed = 1);
// 시간대별 태양 방향(정규화 전, TS의 sun.position과 같은 값)
std::array<double, 3> proving_ground_sun(TimeOfDay time);

}  // namespace prism::kit
