#pragma once
// 땅 덮개 (C3b 281·283): 붓으로 칠한 흙·풀·바위 층과 밀도로 칠한 풀·나무.
// 도시 원본의 terrain.paint, terrain.foliage 획을 읽어 지형 점마다 층 무게와 풀·나무 자리를 만든다.
// 같은 원본이면 늘 같은 결과다 (자리는 칸 번호로 정한 흔들기라 같은 곳을 두 번 칠해도 겹치지 않는다).
#include <array>
#include <cstddef>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/city/terrain.hpp"

namespace prism::city {

// 층 이름 (칠하기 순서 = 무게 칸 순서). "clear"는 칠한 것을 지운다
inline constexpr const char* kGroundLayers[] = {"dirt", "grass", "rock"};

// 지형 점마다 흙·풀·바위 무게 (합은 0..1, 나머지는 높이에 따른 바탕색)
std::vector<std::array<float, 3>> layer_weights(const Terrain& t, const Json& paint);
// 획 하나를 이미 있는 무게 위에 칠한다 (끄는 동안 새 획만 더할 때)
void paint_layer(const Terrain& t, const Json& stroke, std::vector<std::array<float, 3>>& w);

struct FoliageItem {
  double x = 0, y = 0, z = 0, scale = 1, yaw = 0;  // yaw: 라디안
  bool tree = false;
};
struct Foliage {
  std::vector<FoliageItem> items;
  std::size_t grass = 0, trees = 0;
  bool capped = false;  // 상한(풀 2만, 나무 1만)에 닿아 덜 심었다
};
inline constexpr std::size_t kMaxGrass = 20000, kMaxTrees = 10000;
// 땅 위의 네모 (심지 않을 자리, 볼 자리)
struct GroundBox { double x0 = 0, z0 = 0, x1 = 0, z1 = 0; };
// 건물 둘레 상자 (높이 3.5m 넘는 obb·aabb)
std::vector<GroundBox> foliage_blocks(const Json& colliders);
// clip이 있으면 그 안에만 심는다 (자리는 전체를 심을 때와 같다)
Foliage scatter_foliage(const Terrain& t, const Json& foliage, const std::vector<GroundBox>& blocks, const GroundBox* clip);
// 풀·나무 자리. 도로 칸과 건물(높이 3.5m 넘는 충돌체) 둘레 상자는 비운다
Foliage scatter_foliage(const Terrain& t, const Json& foliage, const Json& colliders);

}  // namespace prism::city
