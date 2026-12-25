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
struct ExplicitRes { std::vector<PlacedBuilding> buildings; std::vector<PadRec> pads; std::vector<std::string> warns; std::vector<LotRej> rej; };
struct PlaceModel {
  std::vector<std::pair<std::string, ZoneRes>> zones;  // 삽입 순서 유지
  ExplicitRes expl;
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
// place_all·build_city 를 이루는 조각. 바뀐 자리만 다시 만들 때도 같은 함수를 쓴다 (partial_build)
ExplicitRes place_explicit(PlaceCtx& ctx);
std::map<std::string, std::string> style_overrides(const CitySource& src);
/** 구역이 없는 필지가 있으면 그것들을 담을 구역 */
std::optional<ZoneSource> free_zone(const CitySource& src);
std::optional<std::string> style_of(const ZoneSource& z);
Json parcel_json(const Lot& l, bool built);
Rej prop_rej(const PropRej& r);
Rej warn_rej(const std::string& w);
std::optional<Rej> green_rej(const GreenReport& g);
struct DoorOut { double x, z, nx, nz; };
DoorOut door_out(const PlacedBuilding& b, double out);
void register_building(PlaceCtx& ctx, const PlacedBuilding& b);
/** 건물 문이 이어질 도로 자리. 없으면 rej 에 이유를 적는다 */
std::optional<DoorRef> door_ref(const PlaceCtx& ctx, const PlacedBuilding& b, std::vector<LotRej>& rej);
/** 구역 한 단계(front back infill)의 필지를 나눠 res 에 더한다. back 은 prevLots 의 앞줄을 고친다 */
void zone_lots(PlaceCtx& ctx, ZoneRes& res, const std::string& phase, std::vector<Lot>* prevLots);
/** res 의 필지(와 front·all 이면 원본 필지)에 건물·대지·주차를 놓는다 */
void zone_buildings(PlaceCtx& ctx, ZoneRes& res, const std::vector<SightAxis>& axes, const std::map<std::string, std::string>& styleOver, const std::string& phase);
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
