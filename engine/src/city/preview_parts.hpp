#pragma once
// 미리보기 메시의 조각 만들기. 도시 통째(preview_mesh.cpp)와 끄는 동안 바뀐 칸(live_city.cpp)이 같은 함수를 쓴다.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "prism/city/ground_cover.hpp"
#include "prism/city/preview_mesh.hpp"

namespace prism::city::parts {
// 땅 격자의 네모 범위 [i0, i1) × [j0, j1)
struct QuadRange {
  std::size_t i0 = 0, j0 = 0, i1 = SIZE_MAX, j1 = SIZE_MAX;
};
void add_terrain(PreviewMesh& m, const Terrain& t, const std::vector<std::array<float, 3>>& layers, double lo, double hi, QuadRange q = {});
void add_ribbons(PreviewMesh& m, const Json& ribbons);
void add_ribbon(PreviewMesh& m, const std::string& surface, const std::vector<double>& pos, const std::vector<double>& idx);
void add_collider(PreviewMesh& m, const Json& c, double dy = 0);
void add_foliage(PreviewMesh& m, const Foliage& f);
std::uint64_t hash_cell(const std::vector<PreviewVertex>& v);
}  // namespace prism::city::parts
