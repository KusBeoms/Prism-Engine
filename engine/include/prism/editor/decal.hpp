// 데칼(204): 낙서·얼룩·도로 표시를 표면에 놓는다.
// 데칼 노드의 decal 컴포넌트가 상자 하나를 정한다(노드 안 좌표: x 가로 ±w/2, y 두께 ±depth/2, z 세로 ±h/2).
// 상자 안에 든 표면(다른 메시 노드, 도시 지형·도로·건물)의 삼각형을 상자 여섯 면으로 잘라 조각 메시를 만들고,
// 노드 안 x·z를 그림 좌표로 쓴다(위 +y에서 내려다본 투영). 그리개는 그 조각을 표면 바로 위에 알파로 섞어 그린다.
// 표면이 움직이면(씬이나 도시가 바뀌면) 조각을 다시 만든다.
#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"

namespace prism::editor {

class Editor;

struct DecalSettings {
  std::string material;           // 재질 에셋 id (비면 색만)
  DVec3 color{1, 1, 1};           // 재질 색에 곱한다
  double width = 1, height = 1;   // 가로(x)·세로(z), m
  double depth = 0.5;             // 투영 두께(y), m
  double opacity = 1;             // 0..1
  double angle = 80;              // 이 각(도)보다 더 기운 면에는 놓지 않는다
  bool world = true;              // 도시·땅에도 놓는다 (거짓이면 메시 노드에만)
};
DecalSettings decal_settings(const Node& node);
// 노드 안 좌표의 데칼 상자
xf::Box decal_box(const Node& node);
// 데칼 단위 상자([-0.5, 0.5]^3) → 월드
xf::Affine decal_frame(const Scene& scene, NodeId id);

struct DecalVertex {
  DVec3 position;  // 월드(에디터 좌표), 표면에서 법선 쪽으로 조금 띄움
  DVec3 normal;    // 월드, 정규화
  std::array<float, 2> uv;
};
// 월드 상자 안의 바깥 표면 삼각형(위치 3개씩)을 넣는다
using DecalWorld = std::function<void(const xf::Box& box, std::vector<DVec3>& triangles)>;
// 데칼 조각 메시 (삼각형 목록). world가 있고 decal.world가 참이면 그 표면에도 놓는다.
std::vector<DecalVertex> decal_surface(const Scene& scene, NodeId id, const DecalWorld& world = {});

// 에디터의 바깥 표면: 도시 미리보기 삼각형 (상자 안 칸들). 도시가 상자에 없거나 city가 거짓(도시를 숨김)이면
// 땅 높이(없으면 y=0)의 평면.
DecalWorld editor_decal_world(Editor& editor, bool city = true);

// 표면 법선 n에 데칼의 +y를 맞추는 회전(도). forward는 데칼의 -z가 향할 쪽 (법선에 거의 나란하면 다른 축을 쓴다)
DVec3 decal_rotation(DVec3 normal, DVec3 forward = {0, 0, -1});

}  // namespace prism::editor
