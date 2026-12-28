// 거울 (자연현상 4R 반사): mesh 컴포넌트의 mirror를 켜면 그 메시는 매끈한 금속 거울로 칠해진다.
//   반사율(0..1)과 색(유리 뒤 은박이 비치는 연한 초록)이 한 번 비칠 때마다 곱해져, 마주 본 거울 속 겹은
//   갈수록 어둡고 푸르스름해진다 (레이트레이싱·경로 추적).
//   판(plane) 모양 거울은 래스터에서도 평면 반사로 비친다 (노드의 +Y가 비추는 쪽, 한 프레임에 가깝고 이쪽을 보는 하나).
//   그 밖의 거울과 물·바닥 같은 매끈한 면은 화면 반사와 환경광으로 비친다.
#pragma once

#include <functional>
#include <set>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/math.hpp"

namespace prism::editor {

struct MirrorSettings {
  bool mirror = false;
  double reflectance = 0.9;         // 한 번 비칠 때 남는 빛 (0..1)
  DVec3 tint{0.92, 0.97, 0.93};     // 비친 빛에 곱하는 색 (선형)
  double roughness = 0.02;          // 거울 거칠기 (0..0.2)
};
// mesh 컴포넌트의 거울 값 (없으면 기본값, mirror 거짓)
MirrorSettings mirror_settings(const Json& mesh);
// 거울로 칠할 색 = 반사율 × 색
DVec3 mirror_color(const MirrorSettings& m);

// 평면 반사를 할 수 있는 판 거울 하나 (월드 = 에디터 좌표 + origin)
struct MirrorPlane {
  NodeId id = 0;
  DVec3 point;             // 판 가운데
  DVec3 normal{0, 1, 0};   // 비추는 쪽 (노드 +Y, 정규화)
  double radius = 0.5;     // 판을 감싸는 원 반지름 (m)
  DVec3 half_u, half_v;    // 판의 반 가로(노드 X)·반 세로(노드 Z) (m)
};
bool is_mirror_plane(const Node& node);  // 판 거울인가 (NodeFilter 조건)
// 씬의 판 거울 (visible이 있으면 그것이 참인 노드만), 노드 id 차례. among이 있으면 그 노드들만 본다
std::vector<MirrorPlane> scene_mirrors(const Scene& scene, DVec3 origin = {},
                                       const std::function<bool(NodeId)>& visible = {},
                                       const std::set<NodeId>* among = nullptr);

}  // namespace prism::editor
