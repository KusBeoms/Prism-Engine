#pragma once
// 전체 도시 빌드 (city/gen/place.ts + assemble.ts + build.ts buildCity/finish 이식): 도로·지형 + 배치.
#include <map>
#include <string>
#include <vector>

#include "prism/city/build.hpp"
#include "prism/city/placement.hpp"

namespace prism::city {
inline constexpr const char* kFreeZone = "~free";
struct ZoneRes {
  ZoneSource zone;
  std::vector<Lot> lots;
  std::vector<LotPlan> plans;
  std::vector<LotRej> rej;
  int tried = 0;
  std::vector<Json> slots;
  std::vector<std::pair<int, Interval>> drives;
  std::vector<PadRec> pads;
  std::vector<PlacedBuilding> buildings;
};
struct PlaceModel {
  std::vector<std::pair<std::string, ZoneRes>> zones;  // 삽입 순서 유지
  struct { std::vector<PlacedBuilding> buildings; std::vector<PadRec> pads; std::vector<std::string> warns; std::vector<LotRej> rej; } expl;
  std::map<int, std::vector<Json>> streetPark;
  std::vector<Json> anchorPark;
  std::vector<PropRec> props;
  std::vector<PropRej> propRej;
  std::vector<std::pair<std::string, std::vector<Placement>>> trees;
  std::vector<GreenReport> green;
  std::vector<Placement> edge;
  std::vector<DoorRef> doors;
  ZoneRes* zone(const std::string& id);
};
struct DoorOut { double x, z, nx, nz; };
DoorOut door_out(const PlacedBuilding& b, double out);
void register_building(PlaceCtx& ctx, const PlacedBuilding& b);
std::vector<PropRule> rules_of(const PlaceCtx& ctx);
PlaceModel place_all(PlaceCtx& ctx, const std::vector<SightAxis>& axes);

struct PlaceStats { int lotsTried = 0, lotsAccepted = 0, lotsBuilt = 0, buildings = 0, props = 0, propRejected = 0, treesStreet = 0, treesZone = 0, treesEdge = 0, parking = 0, colliders = 0; GraphStats graph{}; double padDevMax = 0; };
struct CityBuildResult {
  BuildResult base;  // compiled 는 배치까지 합친 결과
  std::vector<Rej> rejected;
  PlaceStats place;
};
/** 완전한 도시 빌드. source 는 결과가 쓰는 동안 살아 있어야 한다 */
CityBuildResult build_city(const CitySource& source, const BuildOptions& opts = {}, const PlaceOpts& popts = {});
}  // namespace prism::city
