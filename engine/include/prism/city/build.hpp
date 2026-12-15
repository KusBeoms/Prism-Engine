#pragma once
// citygen 진입점 (city/gen/build.ts 이식): 원본 → 도로·지형·교차로·리본 → city.compiled 일부.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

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
  double compiledJsonBytes = 0;
};
struct BuildDebug {
  std::vector<RoadGeo> roads;
  std::vector<JunctionGeom> junctions;
  Terrain terrainPre, terrainFinal;
};
struct BuildResult {
  Json compiled;
  std::vector<Rej> rejected, warnings;
  BuildStats stats;
  BuildDebug debug;
};
/** 도로·지형 단계. source 는 결과가 쓰는 동안 살아 있어야 한다(RoadGeo 가 원본 도로를 가리킨다) */
BuildResult build_roads_and_terrain(const CitySource& source, const BuildOptions& opts = {});
Json rej_json(const std::vector<Rej>& r);
}  // namespace prism::city
