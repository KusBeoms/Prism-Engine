#pragma once
// 편집하는 도시 한 벌: 원본 JSON → 검증 → 생성 결과 → 미리보기 메시·칸(셀).
// 원본 내용이 같으면 다시 만들지 않는다. 땅 편집·칠하기·풀·도로만 바뀌었으면 바뀐 자리만 다시 만들고(PartialBuild),
// 그 밖에는 처음부터 만든다. 어느 쪽이든 결과는 같다. 칸마다 해시를 비교해 바뀐 칸만 알려 준다.
// 에디터 명령(city.*)과 뷰포트가 같이 쓴다. 에디터 좌표 = 도시 좌표 (미터, 동쪽 +x).
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "prism/city/city_build.hpp"
#include "prism/city/preview_mesh.hpp"
#include "prism/city/schema.hpp"
#include "prism/city/validate.hpp"

namespace prism::city {

// 검증 오류·생성이 거른 것·경고 한 줄. 자리를 알 수 있으면 (x, z)
struct CityIssue {
  std::string level;  // "error" 검증 오류, "reject" 생성이 거름, "warning" 경고
  std::string where;  // 검증 오류는 경로(roads[2].pts[1]), 그 밖에는 주인 id
  std::string code, msg;
  bool has_pos = false;
  double x = 0, z = 0;
};

// 붙이기 결과
struct SnapHit {
  bool ok = false;
  double x = 0, y = 0, z = 0;
  std::string road, kind;  // kind: center lane edge walk
  double s = 0, offset = 0;  // 도로 따라 거리, 가운데 선에서 오른쪽(+)으로 떨어진 거리
};

// 도로 위 가장 가까운 자리
struct RoadHit {
  std::string road;
  double s = 0, dist = 0, x = 0, z = 0;
  bool right = true;  // 점이 도로 오른쪽에 있다
};

// 생성된(또는 원본) 건물 하나
struct BuildingHit {
  std::string id;
  double x = 0, z = 0, w = 0, d = 0, rot = 0, y0 = 0, y1 = 0;
  bool generated = false;  // 필지에서 자동으로 나온 건물
  std::string style;
  int floors = 1;
};

// 건물 충돌 상자 (높이 3.5 m 넘는 것). 가림 컬링의 가리개로 쓴다. rot_deg는 in_obb와 같은 방향.
struct BuildingBox {
  double cx = 0, cz = 0, hw = 0, hd = 0, rot_deg = 0, y0 = 0, y1 = 0;
};

// 블록 앞면: 점을 둘러싼 도로의 한 토막
struct Frontage {
  std::string road;
  double s0 = 0, s1 = 0;
  bool right = true;  // 블록이 도로의 오른쪽에 있다
  double dist = 0;    // 점에서 도로까지
};

class LiveCity;
class PartialBuild;

class CityModel {
 public:
  CityModel();
  ~CityModel();
  CityModel(const CityModel&) = delete;
  CityModel& operator=(const CityModel&) = delete;

  // 원본이 바뀌었으면 다시 검증·생성한다. 다시 만들었으면 참. null이면 도시 없음(empty): 오류가 아니라 빈 모델이다.
  bool update(const Json& city, double cell = 64);
  // 원본을 읽지 못했거나 검증에 걸렸으면 거짓 (issues에 이유가 있다)
  bool ok() const { return built_ != nullptr; }
  const std::string& error() const { return error_; }
  // 도시가 없는 씬 (원본이 null). 미리보기(live) 중에는 ok()도 참일 수 있다
  bool empty() const { return source_json_.is_null(); }
  const Json& source_json() const { return source_json_; }
  const CitySource* source() const { return source_.get(); }
  // 생성 결과. compiled의 ribbons(도로 띠)는 메시로 만든 뒤 지운다
  // 가벼운 것만 늘 들어 있다: placements colliders parking buildings parcels, debug, 수.
  // compiled의 header terrain roads junctions graph rejected와 rejected 목록은 full_result()가 채운다
  const CityBuildResult* result() const { return built_.get(); }
  const CityBuildResult* full_result() const;
  // 생성이 거른 것 모두 (길 그래프를 만들어 봐야 알 수 있어 물을 때 만든다)
  const std::vector<Rej>& rejects() const;
  uint64_t revision() const { return revision_; }   // 다시 만들 때마다 는다
  // 끄는 동안의 미리보기: 원본에 붓 획·도로를 더하거나 도로 점을 옮긴 판을 받아 바뀐 칸과 땅 높이만 다시 만든다.
  // source_json()과 revision은 그대로다. end_live()가 처음으로 돌린다. 원본이 틀렸으면 거짓.
  // 도로가 그대로면(붓·칠하기) result()까지 그 판의 것이 되어 확정한 결과와 똑같고,
  // 도로를 고치는 동안은 필지·건물을 다시 나누지 않는 가벼운 미리보기(LiveCity)다.
  bool live(const Json& next);
  void end_live();
  bool is_live() const { return live_ != nullptr || exact_live_; }
  uint64_t live_revision() const { return live_revision_; }  // 미리보기 칸이 바뀔 때마다 는다
  double build_ms() const { return build_ms_; }

  // 메시의 수와 범위. 삼각형은 칸으로 나눈 뒤 비운다 (cells()에 있다)
  const PreviewMesh& mesh() const { return mesh_; }
  const std::map<CellKey, PreviewCell>& cells() const { return cells_; }
  const CellDiff& last_diff() const { return diff_; }
  double cell_size() const { return cell_; }

  std::vector<CityIssue> issues() const;

  // 땅 높이 (지형 밖이면 없음)
  std::optional<double> ground(double x, double z) const;
  // 반지름 안의 가장 가까운 도로
  std::optional<RoadHit> road_at(double x, double z, double radius = 30) const;
  // 도로에 붙이기. mode: center lane edge walk any
  SnapHit snap(double x, double z, std::string_view mode, double radius = 12) const;
  // 점이 든 건물 (생성된 것 포함)
  std::optional<BuildingHit> building_at(double x, double z) const;
  std::optional<BuildingHit> building(std::string_view id) const;
  std::vector<BuildingBox> building_boxes() const;
  // 점을 둘러싼 도로 토막들 (64 방향으로 가장 가까운 도로 가운데 선을 본다)
  std::vector<Frontage> frontages(double x, double z, double max_dist = 250) const;
  // 점이 든 구역 id (없으면 빈 글)
  std::string zone_at(double x, double z) const;

 private:
  void locate(CityIssue& is) const;
  void rebuild(const Json& city);
  void drop_all();

  Json source_json_;
  std::unique_ptr<CitySource> source_;
  std::unique_ptr<CityBuildResult> built_;
  std::vector<ValidationError> verrors_;
  std::string error_;
  uint64_t revision_ = 0;
  bool have_ = false;
  double build_ms_ = 0, cell_ = 64;
  PreviewMesh mesh_;
  std::map<CellKey, PreviewCell> cells_;
  std::map<CellKey, uint64_t> committed_;  // 확정한 판의 칸 해시
  std::unique_ptr<PartialBuild> partial_;  // source_·built_·mesh_·cells_를 제자리에서 고친다. 통째로 만들었으면 없음
  std::unique_ptr<LiveCity> live_;
  bool exact_live_ = false;  // 붓을 끄는 동안: partial_이 미리 보는 판에 있다
  bool exact_off_ = false;   // 이 판에서는 이어 만들 수 없었다
  uint64_t live_revision_ = 0;
  CellDiff diff_;
};

// 다각형 안인가 (짝홀 규칙)
bool point_in_poly(const std::vector<P2>& poly, double x, double z);
// 점들을 감싸는 볼록 다각형 (반시계)
std::vector<P2> hull_of(std::vector<P2> pts);

}  // namespace prism::city
