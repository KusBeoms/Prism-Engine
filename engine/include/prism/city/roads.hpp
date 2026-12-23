#pragma once
// 도로 해석 (city/gen/roads.ts + road-profile.ts 이식): RoadSource → 조밀 표본(s·좌표·종단·단면·구간).
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/schema.hpp"
#include "prism/city/terrain.hpp"

namespace prism::city {
struct Rej { std::string owner, code, msg; };

// ── 종단 ──
double key_y(const std::vector<HeightKey>& keys, double s);
struct ProfileInput {
  const std::vector<double>* s;
  std::vector<std::uint8_t> mode;
  std::vector<double> fixedY, terrainY;
  double maxGrade, terrainWin, curveWin;
};
struct ProfileResult { std::vector<double> y; double earthwork, limitedLen; };
ProfileResult solve_profile(const ProfileInput& inp);
std::vector<double> grades_of(const std::vector<double>& s, const std::vector<double>& y, int span = 2);

// ── 도로 ──
struct BuildOpts { double step = limits::kSampleStep, sectionBlend = 12, maxEarthwork = 10; };
int kind_code(const std::string& kind);
namespace sec {
inline constexpr int kMed = 0, kLanesW = 1, kLanesN = 2, kParkL = 3, kParkR = 4, kShoulder = 5, kWalk = 6, kPlant = 7, kOneWay = 8, kN = 9;
}
inline constexpr double kMedianRaisedMin = 1.0;
inline constexpr double kCurbH = scale::kCurbH;

struct SegGeo {
  std::string id;
  int i0 = 0, i1 = 0;
  double s0 = 0, s1 = 0;
  int layer = 0;
  std::string kind;
  bool isExplicit = false;
  std::vector<HeightKey> keys;
  std::vector<double> sec;
  bool oneWay = false;
};
struct RoadGeo {
  std::string id, cls;
  const RoadSource* src = nullptr;
  int n = 0;
  double length = 0;
  std::vector<double> s, x, z, y, tx, tz, grade, kappa, sec;
  std::vector<std::uint16_t> segIdx;
  std::vector<SegGeo> segs;
  double maxGrade = 0;
  std::vector<int> ctrl;
  double limitedLen = 0, earthwork = 0;
};
struct Edges { double e0, e1, e2, e3, e4, e5; };
Edges side_edges(const double* sec, bool right);
inline Edges side_edges(const std::vector<double>& sec, std::size_t o, bool right) { return side_edges(sec.data() + o, right); }
inline Edges side_edges(const std::array<double, sec::kN>& sec, bool right) { return side_edges(sec.data(), right); }

struct ResolveResult { std::optional<RoadGeo> road; std::vector<Rej> rejected, warnings; };
ResolveResult resolve_road(const RoadSource& src, const Terrain& terrain, const BuildOpts& o = {});

struct Loc { int i; double f; };
Loc locate(const RoadGeo& r, double s);
struct PointAt { double s, x, y, z, tx, tz; std::array<double, sec::kN> sec; int seg; };
PointAt point_at(const RoadGeo& r, double s);
std::pair<double, double> half_widths(const RoadGeo& r, int i);
struct Nearest { double s, dist; };
Nearest nearest_on_road(const RoadGeo& r, double x, double z, double s0 = 0, double s1 = js::kInf);

struct ThinTol { double pos, y, w, maxStep; };
inline constexpr ThinTol kDefaultThin{0.04, 0.025, 0.05, 12};
std::vector<int> thin_indices(const RoadGeo& r, int a, int b, const ThinTol& tol = kDefaultThin);
Json to_compiled_road(const RoadGeo& r, const ThinTol& tol = kDefaultThin);
inline double yaw_of(double tx, double tz) { return wrap_pi(jsmath::atan2(tx, tz)); }
}  // namespace prism::city
