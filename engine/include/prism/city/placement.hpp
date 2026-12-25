#pragma once
// 배치 단계 (city/gen/parcels.ts, lotpack.ts, lotinfill.ts, buildings.ts, parking.ts, props.ts, green.ts, graph.ts,
// colliders.ts, place.ts, assemble.ts 이식). 같은 입력 → 같은 출력.
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/place_cfg.hpp"
#include "prism/city/place_ctx.hpp"

namespace prism::city {
// ── 필지 (parcels.ts) ──
inline constexpr double kJunctionReserve = 0.5, kLotFrontGap = 0.3, kPadSlope = 0.5, kPadMargin = 4.0;
using LotRej = Rej;
struct LotBad { std::string code, msg; };
double rot_of_u(double ux, double uz);
Obb lot_obb(const Lot& l);
struct Frame { double cx, cz, ux, uz, vx, vz, w, lat0, sMid; };
std::optional<Frame> lot_frame(const PlaceCtx& ctx, int ri, const std::string& side, double s0, double s1, double depth);
struct LotBox { double cx, cz, ux, uz, vx, vz, w, d; };
std::vector<P2> lot_samples(const LotBox& l, double inset = 0, bool skipFront = false);
inline LotBox box_of(const Lot& l) { return {l.cx, l.cz, l.ux, l.uz, l.vx, l.vz, l.w, l.d}; }
std::optional<LotBad> check_lot(const PlaceCtx& ctx, const Lot& lot, bool needBuildable, std::optional<int> selfRoad = std::nullopt);
struct LotOrRej { std::optional<Lot> lot; std::optional<LotRej> rej; };
LotOrRej lot_from_parcel(const PlaceCtx& ctx, const ParcelSource& p, const std::string& style);
struct SiteCheck { std::string code; std::string msg; double y; };  // code 빈 값이면 통과
SiteCheck site_check(const PlaceCtx& ctx, const Obb& o);
PadRec make_pad(const std::string& id, const Obb& o, double y);
int apply_pads(Terrain& t, const std::vector<PadRec>& pads);

// ── 자동 필지 (lotpack.ts, lotinfill.ts) ──
inline constexpr double kCorridorW = 4.5;
inline constexpr int kInfillRow = 5;
double min_front(const std::string& st);
double min_depth(const std::string& st);
double chain_min_depth(const std::string& st);
std::vector<std::array<double, 2>> free_runs(const PlaceCtx& ctx, int ri, const std::string& side, int zi, const std::string& style);
std::vector<double> pack_run(double L, double pitch, double minF);
struct LotsOut { std::vector<Lot> lots; std::vector<LotRej> rej; int tried = 0; };
/** phase: all | front | back | infill. back 단계는 prev(앞줄 포함 기존 필지)를 바꾼다(통로 쪽 표시) */
LotsOut gen_lots(PlaceCtx& ctx, const ZoneSource& zone, const std::string& style, const std::string& phase, std::vector<Lot>* prev = nullptr);
void infill_lots(PlaceCtx& ctx, const ZoneSource& zone, int zi, const std::string& style, LotsOut& out);
}  // namespace prism::city

namespace prism::city {
// ── 건물 (buildings.ts) ──
inline constexpr double kRoofExtra = 1.5;
inline double r2(double v) { return js::round(v * 100) / 100; }
struct LotPlan {
  Lot lot;
  std::string zone;
  std::vector<PlacedBuilding> buildings;
  std::vector<PadRec> pads;
  std::string parkKind;  // "" | lot | forecourt
  double parkDepth = 0;
  bool vacant = false;
  std::optional<LotRej> rej;
};
double facing_rot(double vx, double vz);
LotPlan plan_lot(const PlaceCtx& ctx, const Lot& lot, const ZoneSource& zone, const std::vector<SightAxis>& axes,
                 const std::map<std::string, std::string>* styleOver = nullptr, bool down = false);
struct ExplicitOut { PlacedBuilding pb; PadRec pad; std::optional<std::string> warn; };
ExplicitOut explicit_building(const PlaceCtx& ctx, const Json& b, const std::string& zone);
void apply_exceptions(const PlaceCtx& ctx, std::vector<PlacedBuilding*>& list, const std::vector<ExceptionSource>& ex, std::vector<LotRej>& out);

// ── 주차 (parking.ts) ──
inline constexpr double kBayLen = 6.0, kAisle = 6.0, kStreetClear = 8, kDrivewayW = 6.5;
std::optional<std::string> slot_blocked(const PlaceCtx& ctx, const Obb& o, bool ignoreRoad = false);
struct LotParking { std::vector<Json> slots; std::optional<Interval> drive; };
LotParking lot_parking(PlaceCtx& ctx, const LotPlan& plan);
std::vector<Json> street_parking(PlaceCtx& ctx, int ri, const std::vector<Interval>& drives);
std::vector<Json> anchor_parking(PlaceCtx& ctx, const AnchorSource& a, int cols = 20, int rows = 4);
}  // namespace prism::city

namespace prism::city {
// ── 소품 (props-profiles.ts, props.ts) ──
struct PropRule : PropProfile {
  std::string band;  // "" | plant | walk | curb | median
  std::vector<std::string> species;
  std::optional<double> prio;
};
const std::vector<PropRule>& default_props();
double prop_prio(const std::string& kind);
std::optional<double> lat_for(const PropRule& rule, const double* sec, bool right, double rad);
struct DoorIv { int ri; std::string side; double s, half; };
struct PropsResult { std::vector<PropRec> props; std::vector<PropRej> rej; };
struct PropsIn {
  const std::vector<PropRule>* rules;
  const std::vector<DoorIv>* doors;
  const std::map<int, std::vector<Interval>>* drives;
  const std::vector<SightAxis>* axes;
};
struct Layout { int n; double g; };
std::optional<Layout> layout(double l, double mn, double target, double mx);
PropsResult place_props(PlaceCtx& ctx, const PropsIn& inp);
// place_props 를 이루는 일감: 교차로 하나, 도로 하나(규칙은 rules_by_prio 로 줄 세운 것, doors·drives 는 이 도로의 것만)
PropsResult junction_props(PlaceCtx& ctx, const JunctionGeom& j, const std::vector<SightAxis>& axes);
std::vector<PropRule> rules_by_prio(std::vector<PropRule> rules);
PropsResult road_props(PlaceCtx& ctx, int ri, const std::vector<PropRule>& rules, const std::vector<const DoorIv*>& doors, const std::vector<Interval>& drives,
                       const std::vector<SightAxis>& axes);
}  // namespace prism::city

namespace prism::city {
// ── 녹지 (green.ts) ──
inline constexpr double kGreenCell = 2.5, kTreeMaxSlope = 0.4;
struct GreenReport { std::string zone, key; double target, lo, hi, coverage, availM2; int trees; bool shortfall; };
struct GreenOut { std::vector<Placement> trees; std::vector<GreenReport> report; };
std::string coverage_key(const ZoneSource& z);
inline constexpr double kStreetTreeReach = 6;  // 구역 둘레 이만큼까지의 가로수 그늘을 센다
struct StreetTree { double x, z, r; };
StreetTree street_tree(const PropRec& t);
GreenOut green_zones(PlaceCtx& ctx, const std::vector<ZoneSource>& zones, const std::vector<StreetTree>& streetTrees, const std::vector<SightAxis>& axes);
/** 구역에서 나무를 심을 수 있는 자리(도로·건물 밖). 칸마다 따로 정해지므로 간직해 두고, 도로나 장애물이 바뀐 타일의 칸만 다시 본다 */
struct GreenAvail {
  enum : std::uint8_t { kNo, kYes, kNever };  // kNever: 구역 밖이거나 물
  std::vector<std::uint8_t> cell;
};
/** 구역 하나의 나무를 out 에 더한다. before: out 에 없는 앞 구역들의 나무 수 (온 도시 상한을 같이 쓴다) */
void green_zone(PlaceCtx& ctx, const ZoneSource& zone, const std::vector<ZoneSource>& zones, const std::vector<StreetTree>& streetTrees, const std::vector<SightAxis>& axes,
                std::size_t before, GreenOut& out,
                GreenAvail* avail = nullptr, const ReadTrack* changed = nullptr);
std::vector<Placement> edge_forest(PlaceCtx& ctx, const std::vector<ZoneSource>& zones, const std::vector<SightAxis>& axes, double budget);

// ── 충돌체 (colliders.ts) ──
Json prop_collider(const PropRec& p);
Json tree_collider(const Placement& t);
Json building_collider(const PlacedBuilding& b);
Placement prop_placement(const PropRec& p);
Placement building_placement(const PlacedBuilding& b);
}  // namespace prism::city

namespace prism::city {
// ── 길찾기 그래프 (graph.ts, graph-stitch.ts) ──
struct DoorRef { std::string id; double x, z; int ri; std::string side; double s; Obb own; };
struct GNode { int id; double x, y, z; int layer; std::string door; };
struct GEdge { int a, b; std::string mode; double len; bool oneWay; std::string tag; };
struct GraphStats { int stitchedPed, stitchedCar, pedComponents, carComponents, pedMinDeg, pedLowDeg, doorNodes, doorUnreachable, nodes, edges; };
struct GraphOut { std::vector<GNode> nodes; std::vector<GEdge> edges; GraphStats stats; std::vector<Rej> rej; };
GraphOut build_graph(const PlaceCtx& ctx, const std::vector<DoorRef>& doors);
Json graph_json(const GraphOut& g);
}  // namespace prism::city
