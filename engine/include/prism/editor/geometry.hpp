// 노드 모양: 변형 컴포넌트 → 월드 행렬, 메시 컴포넌트 → 기본 도형 삼각형과 상자, 광선으로 고르기.
// 뷰포트(클릭 고르기·끌어 옮기기·표면 스냅), 렌더(노드 그리기), 명령(피벗·바닥 떨어뜨리기)이 같이 쓴다.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor {

// 기본 도형 하나(단위 크기, 가운데가 원점): 삼각형 목록, 정점마다 위치와 법선
struct Primitive {
  std::vector<DVec3> positions;  // 3개씩 삼각형
  std::vector<DVec3> normals;
  std::vector<DVec3> colors;  // 정점색(재질 색). 비면 흰색
  std::vector<std::array<float, 2>> uvs;  // 정점마다 그림 좌표 (메시 에셋에 있으면). 비면 그리개가 상자 투영으로 만든다
  // 재질 슬롯 (정점 범위). 비면 전체가 슬롯 0
  struct Slot {
    uint32_t first = 0, count = 0;  // positions 안 범위 (3의 배수)
    uint32_t material = 0;           // 메시의 재질 번호 = 노드 materials 칸의 번호
  };
  std::vector<Slot> slots;
  xf::Box bounds;
  // 정점 번호 → 슬롯 번호(material)
  uint32_t slot_of(size_t vertex) const;
};
// 상자 투영 그림 좌표: 법선의 가장 큰 축 면에 위치를 비춘다 (단위 도형에서 면마다 0..1)
std::array<float, 2> box_uv(const DVec3& position, const DVec3& normal);
// box, sphere, plane, cylinder, cone, stairs, ramp, 그리고 아이콘용 light(팔면체), camera(사각뿔). 없는 이름은 box.
// "asset:<id>"는 메시 창고의 메시 (아직 없으면 box).
const Primitive& primitive(std::string_view shape);
// 메시 데이터를 삼각형 목록으로 (재질 색을 정점색으로). 뼈대 메시를 포즈대로 굽은 뒤 그릴 때 쓴다
struct MeshData;
Primitive mesh_primitive(const MeshData& m);
// mesh_primitive의 꼭짓점마다 메시의 몇 번째 정점인가 (GPU 스키닝이 뼈 번호·무게를 맞춰 붙인다)
std::vector<uint32_t> mesh_primitive_vertices(const MeshData& m);

xf::Trs node_trs(const Node& node);
void set_trs(Json& transform, const xf::Trs& t);
// 부모 사슬을 모두 곱한 월드 변형
xf::Affine node_world(const Scene& scene, NodeId id);
// 노드의 모양 이름: 메시면 그 도형(메시 에셋이면 "asset:<id>"), 광원·카메라면 아이콘, 아무것도 없으면 빈 문자열
std::string node_shape(const Node& node);
// 노드 안 좌표의 모양: 도형 변형(메시 크기·offset)
xf::Affine shape_local(const Node& node);
// curve 컴포넌트의 점 (노드 안 좌표). smooth면 캣멀롬으로 잘게 나누고, closed면 처음 점으로 돌아온다
std::vector<DVec3> curve_points(const Node& node);
// 노드 안 좌표에서 모양을 감싸는 상자 (빈 노드는 작은 상자)
xf::Box node_local_bounds(const Node& node);
// 월드 축 정렬 상자 (아래 노드는 넣지 않음)
xf::Box node_world_bounds(const Scene& scene, NodeId id);

// 씬을 위에서부터 들르며 월드 변형을 한 번씩만 셈한다. visit(노드, 월드 변형, 노드 자신이 바뀌었나).
using PlaceVisit = std::function<bool(const Node&, const xf::Affine&, bool own)>;
void visit_all(const Scene& scene, const PlaceVisit& visit);  // 모든 노드 (own은 늘 참, 돌려준 값은 보지 않는다)
// 바뀐 노드만 들른다. visit이 참을 돌려주면(자리가 바뀜) 그 아래도 들른다. changed는 Scene::changes_since가 준 것이고
// 차례를 맞추고 겹친 것을 뺀다. 지운 노드는 들르지 않는다
void visit_changed(const Scene& scene, std::vector<NodeId>& changed, const PlaceVisit& visit);
// 월드 변형의 지문. 같은 자리면 같다 (visit_all과 visit_changed가 준 변형끼리만 견준다)
uint64_t place_hash(const xf::Affine& world);

struct Hit {
  NodeId id = 0;
  double t = -1;   // 광선 위 거리
  DVec3 point;     // 월드
  DVec3 normal;    // 월드, 정규화
  uint32_t slot = 0;  // 맞은 삼각형의 재질 슬롯 (메시만)
};
// 광선에 처음 맞는 노드. 메시는 삼각형까지, 광원·카메라·빈 노드는 상자로 잰다. accept가 거짓이면 건너뛴다.
Hit pick(const Scene& scene, const xf::Ray& ray, const std::function<bool(const Node&)>& accept = {});

// 고르기 상자: 노드마다 월드 상자를 들고 있다가 광선이 스치는 것만 pick에 넘긴다. 결과는 pick과 같다.
// 마우스 아래 노드를 프레임마다 찾는 3D 뷰가 쓴다. 바뀐 노드의 상자만 다시 셈한다
class PickBoxes {
public:
  Hit pick(const Scene& scene, const xf::Ray& ray, const std::function<bool(const Node&)>& accept = {});
  size_t updated() const { return updated_; }  // 지난 pick에서 상자를 다시 셈한 노드 수

private:
  struct Entry {
    NodeId id = 0;
    uint64_t place = 0;
    xf::Box box;
  };
  void update(const Scene& scene);
  std::vector<Entry> entries_;  // id 차례 (pick이 같은 거리에서 먼저 것을 고르는 차례)
  std::vector<NodeId> changed_;
  const Scene* scene_ = nullptr;
  uint64_t seen_ = 0, meshes_ = ~0ull;
  size_t updated_ = 0;
};

}  // namespace prism::editor
