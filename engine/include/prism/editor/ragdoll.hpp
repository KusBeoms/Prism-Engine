// 래그돌: 뼈대를 몸체와 공 관절로 바꾼다. 뼈마다 그 뼈를 가장 많이 따르는 정점(또는 뼈에 달린 메시)을 감싸는 상자를 만들고,
// 작은 뼈(손가락, 목)는 위 뼈에 붙인다. 벌어지는 한계는 씬에 저장된 자세(기본자세)에서 잰다.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "prism/editor/colliders.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor {

struct RagdollPart {
  NodeBody body;     // id는 뼈 노드. 자리와 돌림은 지금 자세
  int parent = -1;   // parts 번호. 부모가 먼저 온다
  phys::Joint joint; // 부모와 잇는 관절 (a = 이 뼈, b = 부모. 몸체 번호는 쓰는 쪽이 채운다)
};
struct Ragdoll {
  std::vector<RagdollPart> parts;
  std::vector<std::pair<int, int>> apart;  // 처음부터 겹쳐 있어 서로 부딪히지 않게 할 짝
  std::string error;                       // 만들지 못한 까닭
};
// root는 animator 노드. 설정은 root의 ragdoll 컴포넌트 (없으면 기본값)
// bones는 애니메이터가 움직이는 노드 (메시의 뼈는 스스로 찾는다)
Ragdoll build_ragdoll(const Scene& scene, NodeId root, std::span<const NodeId> bones);
// 게임이 얹은 포즈가 아니라 씬에 저장된 변형
xf::Trs saved_trs(const Node& n);

const char* ragdoll_schema();

}  // namespace prism::editor
