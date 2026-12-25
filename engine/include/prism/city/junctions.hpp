#pragma once
// 교차로 검출과 형상 (city/gen/junctions.ts + junction-geom.ts 이식).
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/roads.hpp"

namespace prism::city {
inline constexpr double kClusterR = 3.0, kNodeMergeR = 8.0, kNodeRoadR = 12.0, kEndSnap = 2.0;

struct Arm {
  int ri = 0;
  std::string roadId;
  int dir = 1;
  double sNode = 0, ox = 0, oy = 0, oz = 0, ux = 0, uz = 0, angle = 0;
  double wP = 0, wM = 0, walkP = 0, walkM = 0, lM0 = 0, lM1 = 0;
  bool oneWay = false;
  std::string cls;
  int layer = 0;
  double trim = 0;
};
struct Member { int ri; double s; };
struct Cluster {
  std::string id, kind;
  int layer = 0;
  double x = 0, z = 0, y = 0;
  std::optional<std::string> nodeId;
  std::vector<Member> members;
  std::vector<Arm> arms;
};
// window [x0, z0, x1, z1]가 있으면 그 안을 지나는 토막만 본다 (바뀐 둘레만 다시 찾을 때)
std::vector<Cluster> detect_clusters(const std::vector<RoadGeo>& roads, const std::vector<NodeSource>& nodes,
                                     const std::vector<RampSource>& ramps, std::vector<Rej>& warn,
                                     const std::array<double, 4>* window = nullptr);
void build_arms(Cluster& c, const std::vector<RoadGeo>& roads);

using V3 = std::array<double, 3>;
struct Band { std::vector<V3> inner, outer; };
struct Island { double cx, cz, r, y; };
struct JunctionArmOut { std::string roadId; int dir; double sNode, trim; };
struct JunctionGeom {
  std::string id, kind;
  int layer = 0;
  double x = 0, y = 0, z = 0;
  std::vector<P2> polygon;
  std::vector<double> pave;
  std::vector<Band> bands;
  std::optional<Island> island;
  std::vector<std::vector<V3>> crosswalks, stops;
  std::vector<JunctionArmOut> arms;
  bool passThrough = false;
  double dyMax = 0;
  bool fan = true;
  std::vector<std::string> warnings;
};
inline constexpr double kTMax = 60;
JunctionGeom build_junction(Cluster& cl, const std::vector<RoadGeo>& roads, bool crosswalks = true);
}  // namespace prism::city
