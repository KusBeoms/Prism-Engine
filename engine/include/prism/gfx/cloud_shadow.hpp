// 구름 그림자 지도의 자리 계산. 지도는 카메라 둘레 정사각형이고, 칸 하나는 구름 밑면에서 해 쪽으로 구름 층을 뚫는 광선 하나다.
// 구름 아래의 점은 해 쪽으로 구름 밑면까지 민 자리의 칸을 읽으므로 2D 지도 하나로 높이와 상관없이 맞는다.
//   uv = (p.xz - k·p.y + off) / extent + 0.5      (p는 카메라 상대, k = 해 xz / 해 y)
// 칸 자리를 잡음 자리에 맞춰 끊어 카메라가 움직여도 그림자 가장자리가 떨리지 않는다. 셰이더의 cloud_sun과 같은 식이다.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace prism::gfx {

struct CloudShadowMap {
  std::array<double, 2> k{0, 0};       // 해 xz / 해 y
  std::array<double, 2> off{0, 0};     // 칸에 맞춰 끊고 남은 길이 (m)
  std::array<double, 2> origin{0, 0};  // 지도 가운데의 잡음 자리 (m, 구름 밑면)
  double extent = 1;                   // 지도 한 변 (m)
  double base = 0;                     // 구름 밑면 높이 (카메라 상대, m)

  // 카메라 상대 점 → 지도 자리 0..1
  std::array<double, 2> uv(const std::array<double, 3>& p) const {
    return {(p[0] - k[0] * p[1] + off[0]) / extent + 0.5, (p[2] - k[1] * p[1] + off[1]) / extent + 0.5};
  }
};

// 해가 이보다 낮으면 그림자가 끝없이 길어져 고른 어두움으로 바꾼다 (해 방향의 y)
inline constexpr double kCloudShadowMinSun = 0.08;

// 하늘을 고르게 본 판 구름 (환경광 굽기): 방향 d에서 구름이 덮는 몫과 색. 셰이더 sky.wgsl clouds의 먼 구름(avg_a, avg_col)과 같은 식
struct CloudHaze {
  double alpha = 0;                    // 덮는 몫 0..1 (0이면 구름 없음)
  std::array<double, 3> sun{0, 0, 0};  // 구름에 닿는 직사광
  std::array<double, 3> sun_dir{0, 1, 0};
  std::array<double, 3> amb{0, 0, 0};  // 구름에 닿는 하늘빛 (맑은 하늘의 평균 휘도)
  // 구름 밑으로 나오는 몫: 판 구름은 sky.wgsl의 평균 색, 두꺼운 볼륨 구름은 밑이 어둡다
  double sun_gain = 0.15, amb_gain = 1;
};

inline double cloud_haze_alpha(double cover, double density) {
  const double t = std::clamp((std::clamp(cover, 0.0, 1.0) - 0.15) / 0.7, 0.0, 1.0);
  return t * t * (3 - 2 * t) * std::clamp(density, 0.0, 1.0);
}

inline std::array<double, 3> cloud_haze_over(const CloudHaze& h, const std::array<double, 3>& d, const std::array<double, 3>& sky) {
  if (h.alpha <= 0 || d[1] <= 0) return sky;
  const double t = std::clamp(d[1] / 0.03, 0.0, 1.0), a = h.alpha * t * t * (3 - 2 * t);
  const double c = std::max(0.0, d[0] * h.sun_dir[0] + d[1] * h.sun_dir[1] + d[2] * h.sun_dir[2]);
  const double fwd = 1 + 2.5 * std::pow(c, 8);
  std::array<double, 3> o{};
  for (size_t i = 0; i < 3; ++i) o[i] = sky[i] * (1 - a) + (h.sun[i] * h.sun_gain * fwd + h.amb[i] * h.amb_gain) * a;
  return o;
}

// 해 높이에 따른 구름 그림자의 몫 0..1 (해질녘에는 고른 어두움으로 부드럽게)
inline double cloud_shadow_fade(double sun_y) {
  const double t = std::clamp((sun_y - 0.04) / (0.14 - 0.04), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

inline CloudShadowMap cloud_shadow_map(double eye_y, double noise_x, double noise_z, const std::array<double, 3>& sun,
                                       double bottom, double extent, int texels) {
  CloudShadowMap m;
  const double sy = std::max(sun[1], kCloudShadowMinSun);
  m.k = {sun[0] / sy, sun[2] / sy};
  m.extent = extent;
  m.base = bottom - eye_y;
  const double texel = extent / std::max(1, texels);
  const std::array<double, 2> noise{noise_x, noise_z};
  for (size_t i = 0; i < 2; ++i) {
    const double n = noise[i] + m.k[i] * m.base;
    m.origin[i] = std::floor(n / texel) * texel;
    m.off[i] = n - m.origin[i];
  }
  return m;
}

}  // namespace prism::gfx
