#pragma once
// 지형 래스터 (city/gen/terrain.ts + city/city-terrain-codec.ts 높이 부분 이식).
#include <cstdint>
#include <string>
#include <vector>

#include "prism/city/schema.hpp"

namespace prism::city {
// ── 코덱: 정수 cm, 행 우선 델타 → 지그재그 varint → base64 ──
std::string encode_heights(const std::vector<double>& cm);
std::vector<std::int32_t> decode_heights(std::string_view b64, std::size_t n);
std::string encode_land(const std::vector<std::uint8_t>& land);
std::vector<std::uint8_t> decode_land(std::string_view b64, std::size_t n);
std::string checksum_cm(const std::vector<std::int32_t>& cm);

struct Terrain {
  double cell = 5, x0 = 0, z0 = 0;
  int cols = 0, rows = 0;
  std::vector<double> h;
  std::vector<std::uint8_t> road;
  // 칸 번호로 자르는 창 [i0, i1] × [j0, j1]. 깎기·찍기·대지가 이 안의 칸만 고친다 (바뀐 자리만 다시 셈할 때)
  struct Window { int i0 = 0, j0 = 0, i1 = 1 << 30, j1 = 1 << 30; } window;
};
Terrain make_terrain(const HeightGridRef& g, const std::vector<std::int32_t>& cm);
/** 원본 격자(인라인 data 또는 base) → 지형. 해시가 있으면 검증한다 */
Terrain terrain_from_source(const CitySource& src, const std::vector<std::int32_t>* base = nullptr);

double sample_bilinear(const Terrain& t, double x, double z);
double sample_bicubic(const Terrain& t, double x, double z);
double slope_at(const Terrain& t, double x, double z);
std::vector<float> slope_map(const Terrain& t);

struct SiteReport {
  double maxSlope, meanSlope, planeSlope, minH, maxH, relief, centerH;
  bool okSlope, okAlt, ok;
};
SiteReport site_report(const Terrain& t, double cx, double cz, double w, double d, double rotDeg = 0,
                       double maxSlope = defaults::kBuildingMaxSlope, double maxAlt = defaults::kBuildingMaxAlt);

double warp_at(const TerrainWarp& w, double x, double z);
void apply_pad(Terrain& t, const TerrainEdit& e);
void apply_brush(Terrain& t, const TerrainEdit& e);
// 누르고 있는 붓 (times): 점마다 머문 시간만큼 차례로 쌓는다. 같은 시간이면 프레임 수와 상관없이 같은 결과다
// from번째 자국부터 쌓는다. target은 평평하게의 목표 높이 (없으면 첫 점의 지금 땅 높이)
void apply_dabs(Terrain& t, const TerrainEdit& e, std::size_t from = 0, std::optional<double> target = {});
// 길 깎고 메우기 (C3b 284): 시작·끝 높이를 잇는 평평한 길 (도로 표시는 하지 않는다)
void apply_path(Terrain& t, const TerrainEdit& e);
void apply_pre_edits(Terrain& t, const std::vector<TerrainEdit>& edits);

struct CorridorVertex { double x, z, y, wcL, wcR, hwL, hwR; };
inline constexpr double kPaveDrop = 0.12;
inline constexpr double kVergeRise = 0.05;
void carve_corridor(Terrain& t, const std::vector<CorridorVertex>& v, double cut, double fill, double shoulder,
                    bool mark_road = true, double pave_drop = kPaveDrop, double verge_rise = kVergeRise);
void raster_triangles(Terrain& t, const std::vector<double>& tris, double drop);

std::vector<std::uint8_t> terrain_mask(const Terrain& t);
/** TerrainCompiled 객체 */
Json encode_terrain_compiled(const Terrain& t, bool withMask = true);
inline bool inside_grid(const Terrain& t, double x, double z) {
  return x >= t.x0 && z >= t.z0 && x <= t.x0 + (t.cols - 1) * t.cell && z <= t.z0 + (t.rows - 1) * t.cell;
}
}  // namespace prism::city
