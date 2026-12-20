// 메시 소켓: 메시 겉면의 이름 붙은 자리. 다른 노드를 그 자리에 붙인다.
//  - 소켓은 노드의 sockets 컴포넌트에 {"list":[{"name","triangle","bary":[u,v,w],"offset","align"}]}로 산다.
//    삼각형 번호와 무게중심 좌표로 적어 두므로, 뼈대 메시가 포즈를 바꾸면 소켓도 겉면을 따라 움직인다.
//  - 붙은 노드는 소켓 노드의 자식이 되고 attach 컴포넌트 {"socket","position","rotation"}를 갖는다.
//    붙은 노드의 로컬 변형 = 소켓 자리(노드 안 좌표) × 덧붙인 위치·회전. 크기는 그 노드 것을 둔다.
// 명령은 editor_socket_commands.cpp (socket.*, attach.*), 매 프레임 따라가기는 Editor::sockets_tick.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor {
struct MeshData;
}

namespace prism::editor::sockets {

struct Socket {
  std::string name;
  uint32_t triangle = 0;
  DVec3 bary{1, 0, 0};  // 삼각형 세 점의 무게 (합 1)
  double offset = 0;    // 겉면 법선 쪽으로 띄우는 거리(m)
  bool align = true;    // 참이면 소켓 y축이 겉면 법선을 따른다. 거짓이면 노드 축 그대로
};

std::vector<Socket> parse(const Json& component);  // sockets 컴포넌트 → 목록
Json to_json(const std::vector<Socket>& list);     // 목록 → sockets 컴포넌트
const Socket* find(const std::vector<Socket>& list, const std::string& name);

// 노드의 지금 모양을 노드 안 좌표로: 뼈대 메시면 지금 포즈, 아니면 편집 메시. 메시가 없으면 거짓
bool posed_mesh(const Scene& sc, NodeId id, MeshData* out);

struct Closest {
  uint32_t triangle = 0;
  DVec3 bary{1, 0, 0};
  DVec3 point;
  double distance = 0;
};
// p(노드 안 좌표)에 가장 가까운 겉면 점. 삼각형이 없으면 거짓
bool closest(const MeshData& m, DVec3 p, Closest* out);
// 정점 번호 vertex를 쓰는 첫 삼각형에서 그 정점 자리. 없으면 거짓
bool at_vertex(const MeshData& m, uint32_t vertex, Closest* out);

// 소켓 자리(노드 안 좌표): 위치와 축(정규 직교, 크기 없음). 삼각형 번호가 메시 밖이면 거짓
bool frame(const MeshData& m, const Socket& s, xf::Affine* out);

// 노드의 소켓을 월드에서: 이름, 자리, 법선 (그리기·목록용)
struct WorldSocket {
  std::string name;
  DVec3 point;
  DVec3 normal;
  bool valid = false;
};
std::vector<WorldSocket> world_sockets(const Scene& sc, NodeId id);

// attach 컴포넌트가 있는 노드를 부모의 소켓 자리로 옮긴다. 값이 바뀐 노드 수.
// only가 0이 아니면 그 노드만. 기록은 부르는 쪽 몫 (명령 안이면 남고, 매 프레임이면 남지 않는다)
int update_attached(Scene& sc, NodeId only = 0);

}  // namespace prism::editor::sockets
