// 노드 충돌체·물리 몸체 (C5-1 315–319): 씬 노드의 body·collider 컴포넌트를 phys::Body로 바꾸고, 시뮬레이션이 옮긴 몸체를
// 노드 변형으로 되돌린다. 3D 뷰의 충돌체 선(315)·손잡이(317), physics.* 명령(316·319), 플레이의 물리(318)가 같이 쓴다.
//
// 몸체 종류: body.type이 dynamic(중력으로 떨어지고 돈다)·kinematic(처음 속도로 스스로 움직이고 밀리지 않는다)·
// static(움직이지 않는다). body가 없는 메시 노드도 static으로 친다. collider.enabled가 false면 빠진다.
// 충돌체 모양(collider.shape): box·sphere·convex(점들의 볼록 껍질)·mesh(삼각형 그대로, 움직이는 몸체에서는 볼록으로).
// collider가 없으면 메시를 감싸는 상자(구 도형은 구). 값은 모두 노드 안 좌표(크기를 곱하기 전)다.
#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/physics.hpp"
#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor {

enum class BodyKind { None, Static, Dynamic, Kinematic };
const char* body_kind_name(BodyKind k);
BodyKind body_kind(const Node& node);

// 노드 안 좌표의 충돌체 값
struct ColliderSpec {
  std::string shape = "box";  // box, sphere, convex, mesh
  DVec3 center{0, 0, 0};
  DVec3 size{1, 1, 1};  // 상자 (convex·mesh는 감싸는 상자, 보기용)
  double radius = 0.5;
  bool trigger = false;  // 막지 않고 닿은 것만 알린다 (문 앞 감지, 줍는 물건)
  bool fitted = false;  // collider 컴포넌트에서 읽었다 (아니면 메시에서 저절로)
};
ColliderSpec collider_spec(const Node& node);
// 모양에 맞춰 메시에서 새로 잰 값 (shape: box·sphere·convex·mesh)
ColliderSpec fit_collider(const Node& node, const std::string& shape);
Json collider_json(const ColliderSpec& s, bool enabled = true);

// 월드의 몸체 하나
struct NodeBody {
  NodeId id = 0;
  BodyKind kind = BodyKind::None;
  ColliderSpec spec;
  DVec3 scale{1, 1, 1};  // 노드 월드 크기 (축마다, 돌림을 뺀 것)
  phys::Body body;       // 자리 = 충돌체 가운데 (월드), rot = 노드 월드 돌림
};
// 노드가 옮겨진 뒤 몸체의 자리·돌림만 다시 맞춘다. 크기가 바뀌었으면 거짓 (몸체를 새로 만들어야 한다)
bool pose_body(const Scene& scene, NodeBody& nb);
std::optional<NodeBody> node_body(const Scene& scene, NodeId id);
// 씬의 몸체 (숨긴 노드는 뺀다), id 순
std::vector<NodeBody> scene_bodies(const Scene& scene);

// 충돌 층: 0은 늘 있는 "기본", 나머지는 씬의 물리 설정에 든 차례. 없는 이름이면 -1
inline constexpr const char* kDefaultLayer = "기본";
int layer_index(const Scene& scene, std::string_view name);
std::array<uint32_t, 32> layer_masks(const Scene& scene);  // phys::World::masks
// 몸체의 자리·돌림을 노드 변형(부모 기준)으로. 크기는 그대로
xf::Trs body_trs(const Scene& scene, const NodeBody& nb, const phys::Body& now);

const char* body_schema();
const char* collider_schema();

}  // namespace prism::editor
