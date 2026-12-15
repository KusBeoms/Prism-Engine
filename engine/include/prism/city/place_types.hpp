#pragma once
// 배치 단계 공용 형 (city/gen/place-types.ts + obb.ts 이식).
#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/geom.hpp"
#include "prism/city/json.hpp"

namespace prism::city {
// ── 회전 박스: 로컬 +x → (cosθ, -sinθ), 로컬 +z → (sinθ, cosθ) ──
struct Obb { double cx = 0, cz = 0, hw = 0, hd = 0, rot = 0; };
struct Axes { P2 ax, az; };
Axes axes_of(double rot);
P2 to_world(const Obb& o, double lx, double lz);
P2 to_local(const Obb& o, double x, double z);
std::array<P2, 4> corners(const Obb& o);
std::array<double, 4> aabb_of(const Obb& o);
double dist_to_obb(const Obb& o, double x, double z);
bool obb_overlap(const Obb& a, const Obb& b, double gap = 0);
bool seg_hits_obb(const Obb& o, const P2& a, const P2& b, double gap = 0);
inline bool circle_hits_obb(const Obb& o, double x, double z, double r) { return dist_to_obb(o, x, z) < r; }

struct SightAxis {
  std::string id;
  double x = 0, z = 0;
  std::optional<double> y;
  double azimuthDeg = 0, halfDeg = 8, elevDeg = 8, eye = 1.65;
};
struct Reserve { std::string road, side; double s0 = 0, s1 = 0; std::string reason; };
struct PlaceOpts {
  std::optional<std::vector<SightAxis>> sightAxes;
  std::vector<Reserve> reserve;
  bool defaultProps = true;
  std::optional<double> edgeBand, maxTrees, maxSlope, maxAlt, occupancy;
  std::map<std::string, double> coverage;
  bool sightNoBuild = false;
};
struct Lot {
  std::string id, zone, road;
  int ri = 0;
  std::string side;
  double t0 = 0, t1 = 0, depth = 0;
  double cx = 0, cz = 0, ux = 0, uz = 0, vx = 0, vz = 0, w = 0, d = 0, lat0 = 0;
  std::string style;
  bool isExplicit = false;
  std::optional<int> row, corridor;
  std::optional<bool> rowLast;
  double sMid = 0;
};
struct PadRec { std::string id; double cx, cz, hw, hd, rot, y; };
struct PropRec {
  std::string id, owner, profile, kind, road;
  int ri = 0;
  std::string side;
  double s = 0, lat = 0, x = 0, y = 0, z = 0, rot = 0;
  std::string asset;
  double r = 0, h = 0, scale = 1;
  std::optional<Obb> obb;
};
struct PropRej { std::string profile, kind, road, side; double s; std::string code, msg; };
struct Interval { double s0, s1; std::string reason, side; };
/** 배치된 건물: src 는 compiled.buildings 에 그대로 나가는 BuildingSource 객체(키 순서 유지) */
struct PlacedBuilding { Json src; Obb obb; double top = 0; std::string lot, zone; };
/** 나무 등 배치 결과 (compiled Placement) */
struct Placement {
  std::string id, asset, kind;
  double x = 0, y = 0, z = 0, rot = 0;
  std::optional<double> scale;
  std::string owner;
};
Json placement_json(const Placement& p);
}  // namespace prism::city
