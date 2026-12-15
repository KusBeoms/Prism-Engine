#pragma once
// 배치 단계 설정표 (city/gen/place-cfg.ts 이식): 건물 양식별 대지·건물 치수, 용도별 밀도·녹지율, 소품 점유, 수종.
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "prism/city/schema.hpp"

namespace prism::city {
struct StyleCfg {
  double pitch, depth, front, side, rear;
  std::array<double, 2> w, d;
  std::vector<double> floors, fw;
  double floorH;
  double doorW, doorH;
  std::string_view park;  // none | forecourt | lot
  double minInterior;
};
/** 모르는 양식이면 house */
const StyleCfg& style_cfg(std::string_view style);
bool is_style(std::string_view style);
struct Setback { double front, rear; };
Setback fit_setback(std::string_view style, double lotD);
double min_lot_d(std::string_view style);
double fit_side(std::string_view style, double lotW);
double use_density(std::string_view use);
bool buildable(std::string_view use);
double density_of(const ZoneSource& z);
/** 구역 기본 양식(건축 불가 용도면 빈 값) */
std::optional<std::string> zone_style(const ZoneSource& z);
/** 녹지율 [하한, 목표, 상한]. 없으면 nullptr */
const std::array<double, 3>* coverage_tab(std::string_view key);
struct Foot { double r, h, hw, hd; bool rect; std::string_view asset; };
const Foot* foot(std::string_view key);
struct Species { std::string_view name, asset; std::array<double, 2> crown; double trunk, h; };
const Species* species(std::string_view name);
inline constexpr std::array<std::string_view, 5> kWalls{"plaster", "brick", "stone", "bone", "clay"};
inline constexpr std::array<std::string_view, 3> kRoofs{"tileRed", "slate", "coal"};
inline constexpr std::array<std::string_view, 4> kTallWalls{"steel", "slate", "stone", "bone"};
/** 한 단계 작은 양식(없으면 빈 값) */
std::optional<std::string> fallback_style(std::string_view style);
}  // namespace prism::city
