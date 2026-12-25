#pragma once
// citygen 진입점 (city/gen/build.ts 이식): 원본 → 도로·지형·교차로·리본 → city.compiled 일부.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/place_types.hpp"
#include "prism/city/ribbons.hpp"

namespace prism::city {
inline constexpr int kGeneratorVersionCitygen = 1;

struct BuildOptions {
  const std::vector<std::int32_t>* baseHeights = nullptr;
  double chunkSize = 64;
  std::optional<double> step;
  bool uv = true;
  double maxVertices = 4000000;
  bool surfaceMask = true;
  /** 빌드 전에 원본을 검증하고 실패하면 BuildError */
  bool validate = true;
};
struct BuildStats {
  double roadsIn = 0, roadsOut = 0, roadsRejected = 0, roadLengthM = 0, junctions = 0, ribbonChunks = 0, ribbonVertices = 0, ribbonTriangles = 0;
  std::map<std::string, double> verticesBySurface;
  bool overflow = false;
};
struct BuildDebug {
  std::vector<RoadGeo> roads;
  std::vector<JunctionGeom> junctions;
  Terrain terrainPre, terrainFinal;
  std::vector<PadRec> pads;         // 건물·필지 자리를 고른 것 (terrainFinal에 들어 있다)
  double base_lo = 0, base_hi = 0;  // 편집 전 원본 땅의 가장 낮고 높은 곳 (미리보기 땅 빛깔의 기준)
};
struct BuildResult {
  Json compiled;
  std::vector<Rej> rejected, warnings;
  BuildStats stats;
  BuildDebug debug;
};
/** 도로·지형 단계. source 는 결과가 쓰는 동안 살아 있어야 한다(RoadGeo 가 원본 도로를 가리킨다) */
BuildResult build_roads_and_terrain(const CitySource& source, const BuildOptions& opts = {});
// 도로 하나가 땅을 깎는 토막들 (다리·터널은 빼고)
std::vector<std::vector<CorridorVertex>> corridor_runs(const RoadGeo& r, const Terrain& terrain);
// 교차로 포장과 모퉁이를 땅에 눌러 찍는다
void raster_junction(Terrain& t, const JunctionGeom& j);
Json rej_json(const std::vector<Rej>& r);
// compiled 의 조각
Json junction_json(const JunctionGeom& j);
Json compiled_header(const CitySource& source, double chunk);
Json compiled_bounds(const CitySource& source);
}  // namespace prism::city
