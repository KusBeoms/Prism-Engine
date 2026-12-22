// 비 가림 지도의 자리 계산: 비가 떨어지는 쪽으로 기울인 위에서 본 깊이 지도. 칸마다 가장 높은 면의 높이를 적는다.
// 같은 빗줄기 위의 점은 같은 칸을 읽으므로, 점의 높이가 적힌 높이보다 낮으면 지붕·차양이 비를 막은 것이다.
//   uv = (p.xz - k·p.y + off) / extent + 0.5      (p는 카메라 상대, k = 떨어지는 속도 xz / y)
//   깊이 = (p.y - floor) / height                  (높을수록 크다)
// 칸 자리를 월드에 맞춰 끊어 카메라가 움직여도 젖은 자리의 가장자리가 떨리지 않는다. 셰이더의 rain_open·precip.wgsl과 같은 식이다.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

#include "prism/math.hpp"

namespace prism::gfx {

struct RainCover {
  std::array<double, 2> k{0, 0};    // 떨어지는 속도 xz / y (높이 1 m에 옆으로 밀리는 길이)
  std::array<double, 2> off{0, 0};  // 칸에 맞춰 끊고 남은 길이 (m)
  double extent = 1;                // 지도 한 변 (m)
  double floor = -200;              // 깊이 0의 높이 (카메라 상대, m)
  double height = 1200;             // 깊이 1까지의 높이 (m). 이보다 높은 지붕은 못 본다

  // 카메라 상대 점 → (지도 자리 0..1, 깊이 0..1)
  std::array<double, 3> at(const std::array<double, 3>& p) const {
    return {(p[0] - k[0] * p[1] + off[0]) / extent + 0.5, (p[2] - k[1] * p[1] + off[1]) / extent + 0.5,
            (p[1] - floor) / height};
  }
  // 카메라 상대 점 → 클립 좌표 (y는 위쪽이 +, 지도 v는 아래쪽이 +)
  Mat4 clip() const {
    Mat4 m{};
    for (float& v : m.m) v = 0;
    const double s = 2 / extent;
    m.at(0, 0) = float(s);
    m.at(0, 1) = float(-k[0] * s);
    m.at(0, 3) = float(off[0] * s);
    m.at(1, 2) = float(-s);
    m.at(1, 1) = float(k[1] * s);
    m.at(1, 3) = float(-off[1] * s);
    m.at(2, 1) = float(1 / height);
    m.at(2, 3) = float(-floor / height);
    m.at(3, 3) = 1;
    return m;
  }
};

inline RainCover rain_cover(const std::array<double, 3>& eye, const std::array<double, 3>& fall, double extent, int texels) {
  RainCover r;
  const double down = std::min(fall[1], -0.1);
  r.k = {std::clamp(fall[0] / down, -3.0, 3.0), std::clamp(fall[2] / down, -3.0, 3.0)};
  r.extent = extent;
  const double texel = extent / std::max(1, texels);
  for (size_t i = 0; i < 2; ++i) {
    const double n = eye[i * 2] - r.k[i] * eye[1];
    r.off[i] = n - std::floor(n / texel) * texel;
  }
  return r;
}

}  // namespace prism::gfx
