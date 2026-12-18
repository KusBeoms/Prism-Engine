// 후처리 구역 (C4b 221): post_volume 컴포넌트가 붙은 노드는 상자(노드 변형 × size) 안에서 블룸·노출·채도·대비·
// 색온도·색 곱하기·비네트를 장면 기본값 대신 자기 값으로 바꾼다. 상자 밖 blend 미터 안에서는 거리에 따라 섞이고,
// 우선순위가 낮은 것부터 차례로 덮는다 (같으면 id 순). unbound면 어디서나 (상자를 안 따진다).
// 값마다 set_* 이 참인 것만 바꾼다 (나머지는 그 아래 값 그대로).
#pragma once

#include <utility>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"
#include "prism/gfx/render_settings.hpp"

namespace prism::editor {

struct PostVolume {
  NodeId id = 0;
  xf::Affine world;          // 노드 월드 변형
  DVec3 half{5, 5, 5};       // 노드 안 반 크기 (size/2)
  double blend = 2;          // 상자 밖에서 섞이는 거리 (m)
  double priority = 0;
  double weight = 1;         // 0..1 최대 섞임
  bool unbound = false;
  bool enabled = true;
  Json values;               // 컴포넌트 그대로 (set_* 와 값)
};

// 씬의 후처리 구역 (꺼진 것, 숨긴 노드는 뺀다)
std::vector<PostVolume> post_volumes(const Scene& scene);
// 점 p에서 이 구역이 얼마나 먹는지 0..weight
double post_volume_weight(const PostVolume& v, DVec3 p);

struct PostBlend {
  gfx::RenderSettings settings;                     // 섞은 결과
  std::vector<std::pair<NodeId, double>> active;    // 먹은 구역과 섞임 (우선순위 순)
};
// 장면 설정 위에 p에서 먹는 구역을 차례로 섞는다
PostBlend blend_post_volumes(const gfx::RenderSettings& base, const std::vector<PostVolume>& volumes, DVec3 p);
PostBlend blend_post_volumes(const gfx::RenderSettings& base, const Scene& scene, DVec3 p);

// post_volume 컴포넌트 스키마 (등록용)
const char* post_volume_schema();

}  // namespace prism::editor
