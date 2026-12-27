// 노드 관절: 씬의 joint 컴포넌트를 phys::Joint로 바꾼다. 플레이의 물리, 3D 뷰의 관절 선, physics.joint.* 명령이 같이 쓴다.
//
// 관절의 자리는 노드의 원점(+ anchor)이다. 매이는 쪽은 이 노드이거나 가장 가까운 위쪽 몸체, 상대는 to에 적은 이름의
// 노드(이거나 그 위쪽 몸체)다. to가 비면 월드에 매인다. 이름은 가까운 가지부터 찾으므로 장치를 통째로 복사해도 복사본 안에서 이어진다.
#pragma once

#include <string_view>

#include "prism/editor/physics.hpp"
#include "prism/editor/scene.hpp"

namespace prism::editor {

// 관절에 매인 두 몸체 노드. 매일 몸체가 없으면 a = 0, 월드면 b = 0. to를 못 찾으면 missing
struct JointEnds {
  NodeId a = 0, b = 0, to = 0;
  bool missing = false;
};
// from에서 가까운 가지부터 이름이 같은 노드. 없으면 0
NodeId find_near(const Scene& scene, NodeId from, std::string_view name);
JointEnds joint_ends(const Scene& scene, NodeId id);
// 종류·한계·모터·스프링 값 (자리와 틀은 두고)
void joint_values(const Json& comp, phys::Joint* j);
// 지금 모습에서 자리와 틀까지 잡은 관절 (a, b는 채우지 않는다). 몸체는 ends의 것
phys::Joint make_joint(const Scene& scene, NodeId id, const JointEnds& ends, const phys::Body* a, const phys::Body* b);

const char* joint_schema();

}  // namespace prism::editor
