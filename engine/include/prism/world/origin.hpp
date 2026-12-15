// 큰 월드 좌표: 셀(정수) + 셀 안 위치. TS 판 world/origin.ts와 같은 규칙이다(셀 256 m, x·z만 나눈다).
// 셀은 스트리밍과 저장(셀 장면 파일)의 단위이고, 렌더는 camera.hpp의 카메라 상대 좌표로 한다.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>

#include "prism/math.hpp"

namespace prism {

inline constexpr double kCellSize = 256.0;

struct CellPos {
  int64_t cx = 0, cz = 0;
  double x = 0, z = 0;  // 셀 안 위치 [0, size)
  bool operator==(const CellPos&) const = default;
};

inline CellPos to_cell(double wx, double wz, double size = kCellSize) {
  double fx = std::floor(wx / size), fz = std::floor(wz / size);
  return {int64_t(fx), int64_t(fz), wx - fx * size, wz - fz * size};
}

inline DVec3 from_cell(const CellPos& p, double y = 0, double size = kCellSize) {
  return {double(p.cx) * size + p.x, y, double(p.cz) * size + p.z};
}

// 셀 열쇠("cx,cz"). 셀 장면 파일 이름과 맵 열쇠에 쓴다(TS cellKey와 같다).
inline std::string cell_key(int64_t cx, int64_t cz) { return std::to_string(cx) + "," + std::to_string(cz); }

}  // namespace prism
