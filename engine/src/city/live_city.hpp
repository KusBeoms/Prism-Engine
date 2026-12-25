#pragma once
// 도로를 끄는 동안의 도시 미리보기 (붓은 PartialBuild 로 확정 결과를 그대로 보인다. 이어 만들 수 없는 도시에서만 여기로 온다). 생성 결과를 바탕으로 바뀐 자리만 다시 만든다:
//   붓 → 그 둘레의 땅 → 그 땅을 지나는 도로의 높이 → 교차로·깎기·대지 → 바뀐 칸의 메시.
// 통째 생성(build_city)과 같은 함수를 쓰므로 땅과 도로는 손을 뗀 뒤의 결과와 같다.
// 필지·자동 건물은 다시 나누지 않는다: 건물·소품은 땅을 따라 오르내리고, 새 도로가 지나는 것은 숨긴다.
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "prism/city/city_build.hpp"
#include "prism/city/ground_cover.hpp"
#include "prism/city/preview_mesh.hpp"

namespace prism::city {

class LiveCity {
 public:
  LiveCity(const CityBuildResult& built, const CitySource& source, const Json& json, double cell, std::map<CellKey, PreviewCell>& cells);
  // 바뀐 칸이 있으면 참
  bool update(const Json& next);
  void restore();
  const Terrain& ground() const { return final_; }

 private:
  struct Box {
    double x0 = 1e300, z0 = 1e300, x1 = -1e300, z1 = -1e300;
    bool empty() const { return x0 > x1; }
    void add(double x, double z, double r = 0);
    void add(const Box& b);
    Box grown(double r) const;
    bool hits(const Box& b) const { return !empty() && !b.empty() && x0 <= b.x1 && b.x0 <= x1 && z0 <= b.z1 && b.z0 <= z1; }
  };
  struct Road {
    RoadGeo geo;
    Box box;            // 포장 둘레까지
    bool redrawn = false;  // 자리가 바뀌었거나 새 도로
  };
  static Road make_road(RoadGeo g);
  void mark(const Box& b);
  Box edit_box(const TerrainEdit& e) const;
  void copy_box(const Terrain& from, Terrain& to, const Box& b) const;
  Box update_heights(const std::vector<TerrainEdit>& tail);
  Box update_roads(const Json& next, const Box& ground);
  void rebuild_ground(const Box& dirty);
  Box junction_box(const JunctionGeom& j) const;
  void rebuild_cell(CellKey k, const Json& next, const std::map<CellKey, std::vector<PreviewVertex>>& ribbons);

  const CityBuildResult& built_;
  const CitySource& source_;
  const Json& json_;
  double cell_;
  std::map<CellKey, PreviewCell>& cells_;
  std::map<CellKey, std::optional<PreviewCell>> saved_;  // 바꿔 둔 칸의 원래 모습

  Terrain stable_, pre_, final_;  // 다 끝난 붓 자국까지, 지금 붓까지, 도로·대지까지
  std::size_t stable_dabs_ = 0;
  std::optional<TerrainEdit> last_;  // 앞에 받은 붓 (이어지면 새 자국만 더한다)
  double target_ = 0;
  Box touched_;  // 지금까지 땅이 바뀐 곳
  std::vector<Road> roads_;
  std::map<std::string, Json> road_json_;            // 바꿔 둔 도로의 원본
  std::vector<std::unique_ptr<CitySource>> keep_;    // RoadGeo::src가 가리킨다
  std::map<std::string, const TerrainEdit*> corridors_;
  std::vector<Cluster> clusters_;
  std::map<CellKey, std::vector<std::size_t>> colliders_;
  std::vector<GroundBox> blocks_;
  std::vector<std::array<float, 3>> layers0_, layers_;
  Json paint_, foliage_;  // 앞에 받은 새 획들
  Box paint_box_, foliage_box_;
  std::set<CellKey> dirty_;
  bool moved_ = false;                 // 이번에 자리가 바뀐 도로가 있다
  std::vector<Box> junction_boxes_;    // 앞 화면에서 그 도로들이 물린 교차로
  std::map<CellKey, std::vector<PreviewVertex>> ribbons_;
};

}  // namespace prism::city
