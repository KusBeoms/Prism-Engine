#pragma once
// 배치 단계 공용 문맥 (city/gen/place-ctx.ts + sight.ts + route.ts 이식): 도로 점유·교차로 금지 구역·장애물 색인.
#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "prism/city/junctions.hpp"
#include "prism/city/place_types.hpp"
#include "prism/city/tiles.hpp"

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

/** 일감 하나(구역의 한 단계, 도로 하나의 소품 …)가 놓은 장애물. ord 가 일의 차례다 */
struct ObUnit {
  std::uint32_t ord = 0;
  std::vector<int> obs;
};
/** 장애물 색인. 칸마다 (일의 차례, 놓은 차례)로 줄을 세워 두어, 일감 하나를 다시 돌려도 처음부터 놓은 것과 같은 차례로 찾는다 */
class ObstacleStore {
 public:
  void add(ObUnit& u, Obstacle o);
  /** 일감이 놓은 것을 모두 걷어 놓은 차례로 돌려준다 */
  std::vector<Obstacle> take(ObUnit& u);
  /** 칸 차례로 fn(번호) */
  template <class F>
  void visit(double x0, double z0, double x1, double z1, F&& fn) const { idx_.visit(x0, z0, x1, z1, fn); }
  const Obstacle& at(int n) const { return list_[static_cast<std::size_t>(n)].o; }
  Obstacle& at(int n) { return list_[static_cast<std::size_t>(n)].o; }
  std::uint32_t ord(int n) const { return list_[static_cast<std::size_t>(n)].unit->ord; }
  std::size_t size() const { return list_.size(); }

 private:
  struct Slot { Obstacle o; ObUnit* unit; std::uint32_t k; };
  static std::array<double, 4> box(const Obstacle& o);
  std::vector<Slot> list_;
  std::vector<int> free_;
  SpatialHash<int> idx_{16};
};

class PlaceCtx {
 public:
  /** prev 가 있으면 장애물 색인과 구역 판을 이어 쓴다 (구역·경계가 같을 때만) */
  PlaceCtx(const CitySource& src, const std::vector<RoadGeo>& roads, const std::vector<JunctionGeom>& juncs, const Terrain& terrain, const PlaceOpts& opts,
           const PlaceCtx* prev = nullptr);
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
  double ground_y(double x, double z) const { read_ground(x, z, 0); return sample_bilinear(terrain, x, z); }
  double slope(double x, double z) const { read_ground(x, z, terrain.cell / 2); return slope_at(terrain, x, z); }
  SiteReport site(double cx, double cz, double w, double d, double rot, double maxSlope, double maxAlt) const;
  // ── 읽은 자리 적기: track 이 있으면 조회마다 본 자리를 적는다 ──
  mutable ReadTrack* track = nullptr;
  void read_roads(double x, double z, double r) const { if (track) track->roads.mark(x - r, z - r, x + r, z + r); }
  void read_ground(double x, double z, double r) const {
    if (!track) return;
    // 격자 밖은 가장자리 값을 읽는다
    const double x1 = terrain.x0 + (terrain.cols - 1) * terrain.cell, z1 = terrain.z0 + (terrain.rows - 1) * terrain.cell;
    track->ground.mark(clamp(x - r, terrain.x0, x1), clamp(z - r, terrain.z0, z1), clamp(x + r, terrain.x0, x1), clamp(z + r, terrain.z0, z1));
  }
  bool in_bounds(double x, double z) const;
  Edges edges_at(int ri, int i, bool right) const;
  std::vector<Hit> hits(double x, double z, double rad = 0) const;
  std::optional<Hit> on_pavement(double x, double z, double rad, int layer = 0) const;
  bool under_deck(double x, double z, double y, double h, int layer = 0) const;
  int in_junction(double x, double z, double extra = 0) const;
  int in_junction_lot(double x, double z) const;
  std::vector<int> junctions_near(double x, double z, double r) const;
  int junction_near(double x, double z, double r) const;
  void add_obstacle(Obstacle o) { store->add(*unit, std::move(o)); }
  /** 지금 도는 일감. 이보다 뒤 일감의 장애물은 보이지 않는다 */
  ObUnit* unit = nullptr;
  std::shared_ptr<ObstacleStore> store;
  bool foreign_owner = false;  // remove_owner 가 다른 일감의 것을 지워야 했다 (id 가 겹친 원본)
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
  SpatialHash<int> idx_{24}, jIdx_{32};
  std::vector<RoadPiece> pieces_;
  std::shared_ptr<ObUnit> own_;
  // 조회마다 다시 쓰는 자리 (PlaceCtx 하나는 스레드 하나만 쓴다)
  mutable SeenIds seenP_, seenJ_, seenO_;
  struct ZoneRaster { std::vector<std::int16_t> v; bool built = false; int cols = 0; };
  std::shared_ptr<ZoneRaster> zr_;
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
