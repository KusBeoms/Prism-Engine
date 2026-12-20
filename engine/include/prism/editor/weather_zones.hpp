// 날씨 구역 (자연현상 1단계): weather_zone 컴포넌트가 붙은 노드는 상자(노드 변형 × size) 안에서 전체 날씨 대신
// 자기 미리 설정(preset)의 날씨를 쓴다 (산 위만 눈, 사막만 모래바람). 상자 밖 blend 미터 안에서는 거리에 따라 섞이고,
// 우선순위가 낮은 것부터 차례로 덮는다 (같으면 id 순). 쌓이는 값(젖음·웅덩이·눈 덮임)은 전체 날씨 값을 그대로 둔다.
#pragma once

#include <string>
#include <vector>

#include "prism/editor/scene.hpp"
#include "prism/editor/xform.hpp"
#include "prism/gfx/environment.hpp"

namespace prism::editor {

struct WeatherZone {
  NodeId id = 0;
  xf::Affine world;          // 노드 월드 변형
  DVec3 half{50, 50, 50};    // 노드 안 반 크기 (size/2)
  double blend = 20;         // 상자 밖에서 섞이는 거리 (m)
  double priority = 0;
  double weight = 1;         // 0..1 최대 섞임
  std::string preset = "rain";
};

// 씬의 날씨 구역 (꺼진 것, 숨긴 노드, 모르는 미리 설정은 뺀다). 우선순위 순
std::vector<WeatherZone> weather_zones(const Scene& scene);
// 점 p에서 이 구역이 얼마나 먹는지 0..weight
double weather_zone_weight(const WeatherZone& z, DVec3 p);
// 전체 날씨 위에 p에서 먹는 구역을 섞는다
gfx::WeatherState blend_weather_zones(const gfx::WeatherState& base, const std::vector<WeatherZone>& zones, DVec3 p);

// weather_zone 컴포넌트 스키마 (등록용)
const char* weather_zone_schema();

}  // namespace prism::editor
