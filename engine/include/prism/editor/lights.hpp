// 광원 노드와 도시 가로등 (C3a 177~185):
//   광원은 보통 노드다(고르기·옮기기·돌리기·묶기·복제·프리팹이 그대로 된다). light 컴포넌트가 종류·색·세기를 정하고,
//   노드의 -Y가 빛이 나가는 쪽, +X가 면광의 가로다. 새 광원은 돌리지 않으면 아래를 비춘다.
//   도시 가로등은 lamp 소품마다 기둥 꼭대기에서 아래로 비추는 스포트 하나다 (render.settings street_lights로 한꺼번에 켜고 끔).
#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"
#include "prism/gfx/lights.hpp"
#include "prism/gfx/render_settings.hpp"

namespace prism::city {
class CityModel;
}

namespace prism::editor {

// light 컴포넌트의 값 (모르는 칸은 기본값)
struct LightSettings {
  gfx::LightType type = gfx::LightType::Point;
  DVec3 color{1, 0.95, 0.85};
  bool use_temperature = false;
  double temperature = 6500;  // K
  double intensity = 800;
  gfx::LightUnit unit = gfx::LightUnit::Lumen;
  double range = 20;
  double cone_deg = 45, inner_deg = 30;
  double width = 1, height = 1;
  bool cast_shadow = false;
  int shadow_resolution = 1024;
  double shadow_distance = 100;
  bool enabled = true;
};
LightSettings light_settings(const Json& light);
// 실제로 내는 색 (색 × 색온도, 선형)
DVec3 light_color(const LightSettings& s);

// 노드의 광원 (월드 위치 = 에디터 좌표 + origin). light 컴포넌트가 없거나 꺼져 있으면 없음.
std::optional<gfx::Light> node_light(const Scene& scene, NodeId id, DVec3 origin = {});
// 씬의 모든 광원 (visible이 있으면 그것이 참인 노드만)
std::vector<gfx::Light> scene_lights(const Scene& scene, DVec3 origin = {},
                                     const std::function<bool(NodeId)>& visible = {});

// 가로등 기둥 높이 (도시 소품에는 높이가 없어 한 값으로 둔다)
inline constexpr double kStreetLampHeight = 8.0;
// 도시 lamp 소품마다 등 자리 (기둥 꼭대기, 에디터 좌표). 도시가 바뀔 때만 다시 구하면 된다.
std::vector<DVec3> street_lamps(const city::CityModel& city);
// 가로등 광원 (street_lights가 꺼져 있으면 비어 있음)
std::vector<gfx::Light> street_lights(const std::vector<DVec3>& lamps, const gfx::RenderSettings& s, DVec3 origin = {});

// 노드의 -Y를 dir(월드)로 돌리는 transform.rotation (부모 회전을 뺀 노드 자리 값, 도)
DVec3 light_aim_rotation(const Scene& scene, NodeId id, DVec3 dir);

}  // namespace prism::editor
