// 월드 셀 (C3c-1): 256 m 셀 단위로 무엇이 올라와 있는지(불러옴·기다림·내림), 카메라에서의 거리와 LOD 단계,
// 셀마다 폴리곤·노드·메모리, 원점(카메라가 든 셀)과 정밀도를 들고 있다.
// 앱이 매 프레임 update()를 부른다. 한 번도 부르지 않았으면(머리 없는 시험·MCP만) 모든 셀이 올라와 있다고 본다.
// 셀 열쇠는 월드 좌표(편집 좌표 + offset)의 셀이다. offset은 앱이 정한다(도시 앱은 kCityBase, 시험은 0).
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "prism/city/json.hpp"
#include "prism/city/preview_mesh.hpp"
#include "prism/editor/xform.hpp"
#include "prism/math.hpp"
#include "prism/world/origin.hpp"

namespace prism::city {
class CityModel;
}

namespace prism::editor {

class Scene;
struct Node;
using NodeId = uint64_t;
using Json = city::Json;

struct WorldCell {
  enum class State { Unloaded, Queued, Loaded };
  int64_t cx = 0, cz = 0;
  State state = State::Loaded;
  bool user_unloaded = false;  // 사람이 내림 (불러오기 전까지 반경 안이어도 안 올린다)
  bool focus = false;          // 일하는 셀로 고른 것
  int lod = 0;                 // 0 가까움, 1 중간, 2 멀리(임포스터)
  double distance = 0;         // 카메라에서 셀 사각형까지 (m)
  uint64_t city_triangles = 0, node_triangles = 0;
  uint64_t city_bytes = 0, node_bytes = 0;
  int nodes = 0;
  bool over_budget = false;
  uint64_t signature = 0;      // 내용(도시 칸 해시·메시 노드) 지문. 합친 메시가 낡았는지 본다
  uint64_t triangles() const { return city_triangles + node_triangles; }
  uint64_t bytes() const { return city_bytes + node_bytes; }
};

const char* state_name(WorldCell::State s);

// 셀 하나의 합친 메시 (289): LOD 1은 도시와 메시 노드를 한데 모아 줄인 것, LOD 2는 2.5D 기둥 임포스터. 편집 좌표.
struct WorldHlod {
  std::vector<city::PreviewVertex> lod1, lod2;
  uint64_t signature = 0;          // 만들 때의 셀 지문
  uint64_t source_triangles = 0;   // 합치기 전 삼각형
  uint64_t serial = 0;             // 만들 때마다 바뀐다 (GPU에 다시 올릴지)
};

class World {
public:
  using Key = std::pair<int64_t, int64_t>;

  // 편집 좌표 + offset = 월드 좌표
  // 셀 열쇠가 바뀌므로 값이 달라지면 세어 둔 셀을 버리고 다음 refresh에서 다시 센다
  void set_offset(DVec3 o) {
    if (o.x != offset_.x || o.y != offset_.y || o.z != offset_.z) scene_ = nullptr;
    offset_ = o;
  }
  DVec3 offset() const { return offset_; }
  Key cell_of_local(double x, double z) const;

  // 매 프레임: 카메라 위치(편집 좌표)로 셀 상태·LOD를 고친다. 상태가 바뀌었으면 참.
  // settings: world_streaming, world_load_radius, world_lod1, world_lod2, world_loads_per_frame,
  //           world_budget_triangles, world_budget_mb
  // more: 화면을 나눴을 때 다른 카메라들. 셀은 가장 가까운 카메라로 본다 (원점은 camera_local)
  bool update(const Scene& scene, const city::CityModel* city, DVec3 camera_local, const Json& settings, std::span<const DVec3> more = {});
  bool active() const { return active_; }

  // 지금 그리고 고를 수 있는 셀인가 (update를 부르기 전에는 늘 참)
  bool loaded(const Key& k) const;
  bool loaded_local(double x, double z) const { return loaded(cell_of_local(x, z)); }
  bool node_loaded(const Scene& scene, NodeId id) const;
  // 도시 64 m 칸이 든 셀이 올라와 있는가
  bool city_cell_loaded(int ix, int iz, double cell_size) const;
  // 셀의 LOD (0 가까움, 1, 2 멂). update 전이나 내용 없는 셀은 0
  int cell_lod(const Key& k) const;

  // 사람이 올리기·내리기 (반경·일하는 셀 규칙보다 앞선다). 바꾼 셀 수
  int set_user_unloaded(const std::vector<Key>& keys, bool unloaded);
  void set_focus(const std::set<Key>& keys);
  const std::set<Key>& focus() const { return focus_; }

  // 셀 표: 내용(도시·노드)이 있는 셀과 사람이 건드린 셀. 통계는 내용이 바뀔 때 다시 센다.
  const std::map<Key, WorldCell>& cells() const;
  void refresh(const Scene& scene, const city::CityModel* city) const;
  size_t recounted() const { return recounted_; }  // 지난 refresh에서 다시 센 노드 수 (시험·계측)

  // 원점: 카메라가 든 셀 (update를 부른 적 없으면 0,0)
  Key origin() const { return origin_; }
  DVec3 camera_world() const { return camera_world_; }
  bool streaming() const { return streaming_; }
  uint64_t origin_moves() const { return origin_moves_; }
  // 원점 셀 모서리에서 가장 먼 내용까지 (m)와 float 정밀도 (mm)
  double farthest() const;
  double precision_mm() const;
  static constexpr double kPrecisionWarnMm = 1.0;

  uint64_t revision() const { return revision_; }

  // --- 멀리 보이는 셀의 합친 메시 (289) ---
  // keys가 비면 내용이 있는 모든 셀. cluster(m)는 LOD 1 모으기 칸, grid는 LOD 2 기둥 수(한 변). 만든 수
  int build_hlod(const Scene& scene, const city::CityModel* city, const std::vector<Key>& keys, double cluster, int grid);
  void clear_hlod();
  const std::map<Key, WorldHlod>& hlod() const { return hlod_; }
  bool hlod_stale(const Key& k) const;
  // 지금 이 셀을 합친 메시로 그리나: 0 아니오, 1 LOD 1, 2 LOD 2 (멀고, 올라와 있고, 낡지 않고, world_hlod가 켜짐)
  int hlod_level(const Key& k) const;
  // 노드가 합친 메시로 그려지는 셀의 메시 노드인가 (그리기에서 뺀다)
  bool node_in_hlod(const Scene& scene, NodeId id) const;
  uint64_t hlod_revision() const { return hlod_rev_; }

private:
  // 노드 하나가 제 셀에 보탠 것. 노드가 바뀌면 이만큼 빼고 새로 더한다
  struct NodePart {
    Key cell{0, 0};
    uint64_t place = 0;  // 월드 변형의 지문
    uint64_t mesh = 0;   // 메시 컴포넌트의 지문
    uint64_t signature = 0, triangles = 0, bytes = 0;
    bool is_mesh = false, counted = false;
  };
  void count(const Scene& scene, const city::CityModel* city) const;
  void recount(const Scene& scene, std::vector<NodeId>& changed) const;  // 바뀐 노드만
  void measure(const Node& n, const xf::Affine& world, uint64_t place, bool own, NodePart& p) const;
  void put_part(const NodePart& p, bool add) const;
  void settle(const Key& k, WorldCell& c, const WorldCell* was) const;  // 다시 센 셀의 상태를 정한다
  WorldCell& cell(const Key& k) const;

  DVec3 offset_{0, 0, 0};
  bool active_ = false;
  bool streaming_ = true;
  double radius_ = 2048;
  Key origin_{0, 0};
  bool origin_set_ = false;
  DVec3 camera_world_{0, 0, 0};
  uint64_t origin_moves_ = 0;
  std::set<Key> focus_;
  std::set<Key> user_unloaded_;
  uint64_t revision_ = 1;
  bool use_hlod_ = true;
  std::map<Key, WorldHlod> hlod_;
  uint64_t hlod_rev_ = 1, hlod_serial_ = 0;

  // 셀 통계 (내용이 바뀔 때만 다시 센다)
  mutable std::map<Key, WorldCell> cells_;
  mutable const Scene* scene_ = nullptr;
  mutable uint64_t scene_rev_ = ~0ull;
  mutable const city::CityModel* city_ = nullptr;
  mutable uint64_t city_rev_ = ~0ull;
  mutable std::unordered_map<NodeId, NodePart> parts_;
  mutable uint64_t scene_seen_ = 0;        // 여기까지 센 Scene::change_count
  mutable std::vector<NodeId> changed_;
  mutable size_t recounted_ = 0;
  mutable bool prune_ = false;             // 사람이 건드렸던 빈 셀을 치울 차례
};

}  // namespace prism::editor
