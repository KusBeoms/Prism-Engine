// 밤하늘의 별 목록과 행성 자리 (자연현상 8단계). 별은 V 6.5등까지의 진짜 별(tools/stars/build_star_catalog.py),
// 행성은 JPL의 어림 궤도 요소(1800~2050년, 오차 몇 분각)로 그때그때 계산한다.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "prism/gfx/environment.hpp"

namespace prism::gfx {

struct CatalogStar {
  int16_t x, y, z;  // J2000 적도 방향 × 32767
  int16_t mag;      // V 등급 × 100
  int16_t bv;       // 색 지수 B−V × 100 (작을수록 푸르다)
};
// 밝은 것부터
std::span<const CatalogStar> star_catalog();
// 한계 등급보다 밝은 별 수 (목록 앞에서부터)
uint32_t stars_brighter_than(double limit);

struct Planet {
  std::string_view name;             // mercury, venus, mars, jupiter, saturn, uranus
  std::string_view title;            // 수성, 금성 …
  std::array<double, 3> dir{};       // J2000 적도 방향 (지구에서 본)
  double magnitude = 0;              // 겉보기 등급
  double distance = 0;               // 지구까지 (천문단위)
  double elongation = 0;             // 해에서 떨어진 각 (도)
  double bv = 0.7;                   // 색 지수
};
inline constexpr size_t kPlanetCount = 6;
std::array<Planet, kPlanetCount> planets(double julian_day);

// J2000 적도 방향 → 그날의 적도 방향 3×3 행렬 (행 우선). 세차 (IAU 1976): 100년에 1.4도
std::array<double, 9> precession(double julian_day);

// 그날 하늘에 뜬 자리: 높이·엔진 방위 (도)
std::array<double, 2> horizon_position(const std::array<double, 3>& j2000_dir, const TimeOfDay& t);

}  // namespace prism::gfx
