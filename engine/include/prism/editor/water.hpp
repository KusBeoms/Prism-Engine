// 물 (자연현상 7단계): water 컴포넌트가 붙은 노드가 물이다.
//   ocean 바다: 노드 높이에 끝없는 수면 (씬에 하나, 여럿이면 첫째). 노드 크기는 쓰지 않는다
//   lake 호수, river 강, waterfall 폭포: 노드의 로컬 XZ 판 (가로·세로 = 노드 크기 x·z, 1 m 판 기준). 흐름은 노드 -Z 쪽
//   바다가 아닌 물 노드에 curve 컴포넌트가 있으면 판 대신 그 곡선을 따라 폭 width로 흐른다 (첫 점 → 끝 점).
//   이때 노드 크기는 폭에 곱해지지 않는다. water.river가 만들고 curve.point가 점을 고친다
// 값은 scene.set으로 바꾸고, 미리 설정은 water.preset이 통째로 채운다. 수면 높이는 water.height가 CPU에서 같은 식으로 구한다.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"
#include "prism/gfx/water.hpp"

namespace prism::editor {

struct WaterBody {
  NodeId id = 0;
  xf::Affine world;          // 노드 월드 변형 (에디터 좌표)
  gfx::WaterParams params;
  std::shared_ptr<const gfx::WaterStrip> strip;  // 곡선 강이면 띠 (에디터 좌표), 판이면 없음
};

// 씬의 물 (숨긴 노드와 꺼진 컴포넌트는 뺀다). 바다가 여럿이면 첫째만 남긴다
std::vector<WaterBody> water_bodies(const Scene& scene);
// 컴포넌트 값 ⇄ 물 값 (모르는 칸은 기본값)
gfx::WaterParams water_params(const Json& component);
Json water_json(const gfx::WaterParams& p, bool enabled = true, const std::string& preset = "");
// 물 노드의 곡선 강 띠 (곡선이 없거나 바다면 nullptr)
std::shared_ptr<const gfx::WaterStrip> water_node_strip(const Node& node, const xf::Affine& world);
// water 컴포넌트 스키마 (등록용)
const char* water_schema();

// 점 (x, z)(에디터 좌표)를 덮는 물과 그 수면 높이. 판 물은 노드 판 안일 때만, 바다는 어디서나.
// fft면 바다를 FFT 스펙트럼으로 (Editor::ocean_fft). 여럿이 덮으면 수면이 가장 높은 것. waves는 그 물의 파도 묶음 (water_waves)
struct WaterHit {
  NodeId id = 0;
  double height = 0;  // 수면 높이 (에디터 좌표 y)
  double level = 0;   // 파도 없는 수면 높이
};
std::optional<WaterHit> water_at(const std::vector<WaterBody>& bodies, double x, double z, double t, double wind_speed,
                                 double wind_direction, uint32_t seed = 1, bool fft = false);

}  // namespace prism::editor
