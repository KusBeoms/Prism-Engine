#pragma once
// 배치 단계 공용 문맥 (city/gen/place-ctx.ts + sight.ts + route.ts 이식): 도로 점유·교차로 금지 구역·장애물 색인.
#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/junctions.hpp"
#include "prism/city/place_types.hpp"

namespace prism::city {
inline constexpr int kStride = 4;
inline constexpr double kCurbClear = 0.25, kJunctionKeep = 5.5, kLotKeep = 3.4, kCrosswalkExt = 3.6;

struct Hit { int ri; double s, lat, dist, e3, e4, e5; int layer; double y; };
struct Obstacle {
  std::string owner, kind;  // building | parking | lot | prop
  std::optional<Obb> obb;
  double cx = 0, cz = 0, r = 0, y0 = 0, y1 = 0;
};
struct ArmIv { int ri, j, dir; double sNode, trim, s0, s1; bool crosswalk; };
struct AtPt { double x, y, z, tx, tz; };

class PlaceCtx {
 public:
  PlaceCtx(const CitySource& src, const std::vector<RoadGeo>& roads, const std::vector<JunctionGeom>& juncs, const Terrain& terrain, const PlaceOpts& opts);
  const CitySource& src;
  const std::vector<RoadGeo>& roads;
  const std::vector<JunctionGeom>& juncs;
  const Terrain& terrain;
  const PlaceOpts& opts;
  std::map<std::string, int> byId;
  std::vector<std::optional<std::vector<P2>>> keep, lotKeep;
  std::map<int, std::vector<ArmIv>> arms;
  std::vector<P2> bounds;
  std::array<double, 4> box{};
  double maxHW = 0;
  std::vector<std::array<double, 4>> roadBox;

  std::optional<int> road_index(const std::string& id) const { auto it = byId.find(id); if (it == byId.end()) return std::nullopt; return it->second; }
  int layer_of(int ri, int i) const { const auto& r = roads[static_cast<std::size_t>(ri)]; return r.segs[r.segIdx[static_cast<std::size_t>(i)]].layer; }
  int zone_at(double x, double z) const;
  bool buildable_at(double x, double z) const;
  double ground_y(double x, double z) const { return sample_bilinear(terrain, x, z); }
  bool in_bounds(double x, double z) const;
  Edges edges_at(int ri, int i, bool right) const;
  std::vector<Hit> hits(double x, double z, double rad = 0) const;
  std::optional<Hit> on_pavement(double x, double z, double rad, int layer = 0) const;
  bool under_deck(double x, double z, double y, double h, int layer = 0) const;
  int in_junction(double x, double z, double extra = 0) const;
  int in_junction_lot(double x, double z) const;
  std::vector<int> junctions_near(double x, double z, double r) const;
  int junction_near(double x, double z, double r) const;
  void add_obstacle(Obstacle o);
  void remove_owner(const std::string& owner);
  /** kinds 가 비면 전부 */
  std::vector<const Obstacle*> obstacles(double x, double z, double r, double y0 = -1e9, double y1 = 1e9, std::initializer_list<std::string_view> kinds = {}) const;
  const ArmIv* arm_hit(int ri, double s0, double s1, double pad = 0) const;
  AtPt at(int ri, double s, double lat) const;

 private:
  /** 도로를 kStride 표본씩 끊은 조각. (mx, mz)를 중심으로 reach 안에 조각의 폭(e5)까지 모두 든다 */
  struct RoadPiece { double mx, mz, reach, x, z, dx, dz, l2; int ri, i, j; };
  template <class F>
  void near_junctions(double x0, double z0, double x1, double z1, F&& fn) const {
    seenJ_.begin(juncs.size());
    jIdx_.visit(x0, z0, x1, z1, [&](int k) { return !seenJ_.first(k) || fn(k); });
  }
  SpatialHash<int> idx_{24}, jIdx_{32}, obs_{16};
  std::vector<RoadPiece> pieces_;
  std::vector<Obstacle> obsList_;
  // 조회마다 다시 쓰는 자리 (PlaceCtx 하나는 스레드 하나만 쓴다)
  mutable SeenIds seenP_, seenJ_, seenO_;
  mutable std::vector<std::int16_t> zr_;
  mutable bool zrBuilt_ = false;
  mutable int zrCols_ = 0;
};

// ── 시선 축 ──
std::vector<SightAxis> sight_axes_of(const CitySource& src, const std::optional<std::vector<SightAxis>>& override);
bool point_blocks(const SightAxis& ax, double eyeY, double x, double z, double top);
std::optional<std::string> sight_block(const PlaceCtx& ctx, const std::vector<SightAxis>& axes, const Obb& o, double top);
bool tree_blocks(const PlaceCtx& ctx, const std::vector<SightAxis>& axes, double x, double z, double top);
double sight_cap(const PlaceCtx& ctx, const std::vector<SightAxis>& axes, const Obb& o);

// ── 보행 경로 ──
/** 중간 점들. 막힘이 없으면 빈 목록, 길이 없으면 nullopt */
std::optional<std::vector<P2>> route_around(const PlaceCtx& ctx, const P2& from, const P2& to, const Obb& own);
struct DoorTarget { int ri; std::string side; double s, x, z; };
std::optional<DoorTarget> door_target(const PlaceCtx& ctx, double x, double z, double reach = 90);
}  // namespace prism::city
