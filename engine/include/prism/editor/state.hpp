// 노드의 편집 상태: 숨김(눈), 잠금(자물쇠), 클릭 안 됨, 레이어. state 컴포넌트에 있고,
// 조상과 레이어까지 따진 결과를 뷰포트(그리기·고르기·옮기기)와 아웃라이너가 같이 쓴다.
// 아웃라이너 찾기(이름·종류·태그·재질)와 셀 묶기도 여기 있다.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/math.hpp"

namespace prism::editor {

struct NodeFlags {
  bool hidden = false;      // 안 보이고 안 골라짐
  bool locked = false;      // 보이고 골라지지만 옮기거나 지울 수 없음
  bool unpickable = false;  // 보이지만 3D 뷰에서 클릭으로 안 골라짐 (아웃라이너에서는 골라짐)
  bool off = false;         // 게임이 치워 둠 (Node::off). hidden에도 들어 있다
  bool off_only = false;    // 치워 두지 않았으면 보일 것 (effective_flags만)
  std::string layer;        // 비면 기본 레이어
};

// 노드 자신의 state 컴포넌트만
NodeFlags own_flags(const Node& node);
// 조상(숨김·잠금·클릭 안 됨은 아래로 물려준다)과 레이어(보이기·잠금)까지 따진 결과
NodeFlags effective_flags(const Scene& scene, NodeId id);
// 잠긴 노드(조상·레이어 포함)가 있으면 그 이름, 없으면 빈 문자열 (옮기기·지우기 명령이 거절할 때)
std::string first_locked(const Scene& scene, const std::vector<NodeId>& ids);
// 레이어 표에서 이름으로 (없으면 null)
const Json* find_layer(const Scene& scene, std::string_view name);

// 노드 종류: mesh, light, camera, folder(모양 없는 빈 노드), 그 밖은 메시가 없는 이름 그대로
std::string node_kind(const Node& node);

// 아웃라이너 찾기 말: 낱말은 이름에 들어 있는지, t:종류 tag:태그 mat:재질 layer:레이어 comp:컴포넌트 (한글 종류:·태그:·재질:·레이어:·컴포넌트:도 됨)
struct NodeQuery {
  std::vector<std::string> words;
  std::string kind, tag, material, layer, component;
  bool empty() const { return words.empty() && kind.empty() && tag.empty() && material.empty() && layer.empty() && component.empty(); }
};
NodeQuery parse_query(std::string_view text);
bool node_matches(const Node& node, const NodeQuery& q);
// 찾은 노드와 그 조상 (아웃라이너가 펼쳐 보일 것)
std::vector<NodeId> find_nodes(const Scene& scene, const NodeQuery& q);

// 셀 묶기: 맨 위 조상의 월드 위치가 든 셀. origin은 에디터 (0,0,0)의 월드 자리.
struct CellKey {
  int cx = 0, cz = 0;
  bool operator<(const CellKey& o) const { return cx != o.cx ? cx < o.cx : cz < o.cz; }
  bool operator==(const CellKey& o) const = default;
  std::string str() const { return std::to_string(cx) + "_" + std::to_string(cz); }
};
CellKey node_cell(const Scene& scene, NodeId id, DVec3 origin);

// 64비트 FNV-1a (저장할 셀이 바뀌었는지 볼 때)
uint64_t content_hash(std::string_view bytes);

}  // namespace prism::editor
