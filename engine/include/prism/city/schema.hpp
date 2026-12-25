#pragma once
// city.source.json 스키마 (city/city-schema.ts 이식): 상수와 형 있는 구조체, Json → 구조체 읽기.
// 원본 Json 트리는 해시·그대로 넘기기에 쓰고, 생성기는 이 구조체를 읽는다.
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/geom.hpp"
#include "prism/city/json.hpp"

namespace prism::city {
inline constexpr int kCitySchemaVersion = 1;
inline constexpr int kCityCompiledVersion = 1;

namespace scale {
inline constexpr double kCurbH = 0.15;
inline constexpr double kCrosswalkW = 3.0;
}  // namespace scale
namespace limits {
inline constexpr double kCurveMaxErr = 0.1;
inline constexpr double kSamplesPerRoad = 20000;
inline constexpr double kSampleStep = 1.0;
}  // namespace limits
namespace defaults {
inline constexpr double kBuildingMaxSlope = 0.12;
inline constexpr double kBuildingMaxAlt = 40;
}  // namespace defaults
inline constexpr double kRangeCell = 5;

struct RoadProfile {
  double lanes, laneW, median, parkL, parkR, walk, plant, shoulder, maxGrade;
  bool pedAllowed;
};
/** 등급 기본 단면. 모르는 등급이면 local */
const RoadProfile& road_class_defaults(const std::string& cls);

/** 구간별 단면 덮어쓰기: lanes laneW median parkL parkR walk plant shoulder 순 */
struct LanesOverride {
  std::array<std::optional<double>, 8> v{};
  bool any() const { for (const auto& x : v) if (x) return true; return false; }
};
RoadProfile merge_profile(const RoadProfile& base, const LanesOverride& a, const LanesOverride& b);

struct HeightKey { double s, y; };
struct RoadSegment {
  std::string id;
  int from = 0, to = 0;
  int layer = 0;
  std::string kind = "ground";
  std::vector<HeightKey> heights;
  bool hasHeights = false;
  LanesOverride lanes;
  std::optional<bool> oneWay;
  std::vector<std::string> noTurn;
};
struct RoadSource {
  std::string id, cls, curve;
  std::vector<P2> pts;
  std::vector<RoadSegment> segments;
  LanesOverride lanes;
  std::optional<bool> oneWay;
};
struct NodeSource {
  std::string id, kind;
  P2 at{};
  int layer = 0;
  std::vector<std::string> roads;
  std::optional<double> y;
};
struct RampSource { std::string id, road, fromNode, toNode; };
struct TerrainWarp { double amp, lambda, seed; };
inline constexpr int kMaxBrushPoints = 5000;  // 붓 한 획의 점 상한
struct TerrainEdit {
  std::string kind, id;
  // pad
  double x = 0, z = 0, r = 0, falloff = 0;
  std::optional<double> y;
  std::optional<TerrainWarp> warp;
  // corridor
  std::string roadId;
  double cut = 0, fill = 0, shoulder = 0;
  // brush
  std::string mode;
  double strength = 0;
  std::vector<P2> pts;
  // path (C3b 284): pts를 따라 폭만큼 평평한 길을 내고 둘레는 cut·fill 기울기로 깎고 메운다
  double width = 0;
  // brush: 점마다 머문 시간(초). 있으면 점 하나하나가 붓 자국이고 amount는 1초에 올리는 높이(m/s)다
  std::vector<double> times;
  std::optional<double> amount;  // brush 올리기·내리기 높이(m) (C3b 280). 없으면 strength
  std::optional<double> y0, y1;  // 시작·끝 높이 (없으면 그 자리 땅 높이)
};
struct HeightGridRef {
  double cell = 5, x0 = 0, z0 = 0;
  int cols = 0, rows = 0;
  std::optional<std::string> data, hash;
};

// ── 구역·필지·앵커·주차·녹지·소품·예외 ──
struct ZoneSource {
  std::string id, use;
  std::optional<std::string> name, style;
  std::vector<P2> poly;
  std::optional<double> density;
  /** 층수 규칙 [최소, 최대] (C++ 판에서 더함) */
  std::optional<std::array<double, 2>> floors;
};
struct ParcelSource {
  std::string id, road, side;
  double t0 = 0, t1 = 0, depth = 0;
  std::optional<std::string> zone;
};
struct AnchorSource {
  std::string id, kind;
  double x = 0, z = 0;
  std::optional<double> y, rot;
  bool fixed = false;
  double flattenRadius = 0;
};
struct ParkingSlotSource {
  std::string id, kind;
  double x = 0, z = 0, rot = 0;
  int layer = 0;
  std::optional<std::string> road, vehicleId;
};
struct Spacing { double min = 0, target = 0, max = 0; };
struct GreenRule {
  std::string id, kind;
  std::optional<std::string> roadClass, zoneUse, zone;
  std::vector<std::string> species;
  Spacing spacing;
  double clearance = 0;
  std::optional<double> coverage;
};
struct PropProfile {
  std::string id, kind, roadClass, side;
  Spacing spacing;
  double offset = 0, clearance = 0;
  std::optional<std::string> asset;
};
struct ExceptionSource {
  std::string kind, id;  // noBuild | fixed | style
  std::vector<P2> poly;
  std::optional<std::string> reason;
  std::string target, style;
  double x = 0, z = 0;
  std::optional<double> rot;
};

/** 원본 중 생성기가 형으로 읽는 부분. 나머지는 json 에 남는다 */
struct CitySource {
  Json json;
  double schemaVersion = 1, cityRevision = 0, generatorVersion = 1, seed = 0;
  std::vector<P2> bounds;
  HeightGridRef grid;
  std::vector<TerrainEdit> edits;
  std::vector<RoadSource> roads;
  std::vector<NodeSource> nodes;
  std::vector<RampSource> ramps;
  std::vector<ZoneSource> zones;
  std::vector<ParcelSource> parcels;
  /** BuildingSource 객체 그대로(키 순서 유지: 배치 결과로 나간다) */
  std::vector<Json> buildings;
  std::vector<AnchorSource> anchors;
  std::vector<ParkingSlotSource> parking;
  std::vector<GreenRule> greenery;
  std::vector<PropProfile> props;
  std::vector<ExceptionSource> exceptions;
};
/** Json → CitySource. validate 면 먼저 원본을 검증해 실패 시 BuildError(validate.hpp), 그 밖에 형이 어긋나면 std::runtime_error */
CitySource read_source(Json j, bool validate = true);
P2 read_pt(const Json& j);
std::vector<P2> read_pts(const Json& j);
}  // namespace prism::city
