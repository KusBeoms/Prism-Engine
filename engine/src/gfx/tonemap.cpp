#include "prism/gfx/tonemap.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {
namespace {

using M3 = std::array<double, 9>;  // 열 우선 (GLSL mat3와 같은 순서)
RGB mul(const M3& m, RGB v) {
  return {m[0] * v[0] + m[3] * v[1] + m[6] * v[2], m[1] * v[0] + m[4] * v[1] + m[7] * v[2],
          m[2] * v[0] + m[5] * v[1] + m[8] * v[2]};
}
constexpr M3 kAcesIn{0.59719, 0.07600, 0.02840, 0.35458, 0.90834, 0.13383, 0.04823, 0.01566, 0.83777};
constexpr M3 kAcesOut{1.60475, -0.10208, -0.00327, -0.53108, 1.10813, -0.07276, -0.07367, -0.00605, 1.07602};
constexpr M3 kAgxIn{0.856627153315983, 0.137318972929847, 0.11189821299995, 0.0951212405381588, 0.761241990602591,
                    0.0767994186031903, 0.0482516061458583, 0.101439036467562, 0.811302368396859};
constexpr M3 kAgxOut{1.1271005818144368, -0.1413297634984383, -0.14132976349843826, -0.11060664309660323, 1.157823702216272,
                     -0.11060664309660294, -0.016493938717834573, -0.016493938717834257, 1.2519364065950405};
constexpr M3 kSrgbTo2020{0.6274, 0.0691, 0.0164, 0.3293, 0.9195, 0.0880, 0.0433, 0.0113, 0.8956};
constexpr M3 k2020ToSrgb{1.6605, -0.1246, -0.0182, -0.5876, 1.1329, -0.1006, -0.0728, -0.0083, 1.1187};
constexpr double kAgxMinEv = -12.47393, kAgxMaxEv = 4.026069;

double rrt_odt(double x) { return (x * (x + 0.0245786) - 0.000090537) / (x * (0.983729 * x + 0.4329510) + 0.238081); }
double agx_curve(double x) {
  const double x2 = x * x, x4 = x2 * x2;
  return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}
double sat(double x) { return std::min(1.0, std::max(0.0, x)); }

}  // namespace

ToneMap tone_map_from_name(std::string_view name) {
  for (size_t i = 0; i < kToneMapNames.size(); ++i)
    if (kToneMapNames[i] == name) return ToneMap(i);
  return ToneMap::Aces;
}

RGB tone_map(ToneMap op, RGB c) {
  switch (op) {
    case ToneMap::Aces: {
      const RGB v = mul(kAcesIn, {c[0] / 0.6, c[1] / 0.6, c[2] / 0.6});
      const RGB o = mul(kAcesOut, {rrt_odt(v[0]), rrt_odt(v[1]), rrt_odt(v[2])});
      return {sat(o[0]), sat(o[1]), sat(o[2])};
    }
    case ToneMap::Agx: {
      RGB v = mul(kAgxIn, mul(kSrgbTo2020, c));
      for (double& x : v) x = agx_curve(sat((std::log2(std::max(x, 1e-10)) - kAgxMinEv) / (kAgxMaxEv - kAgxMinEv)));
      const RGB o = mul(kAgxOut, v);
      const RGB lin = mul(k2020ToSrgb, {std::pow(std::max(0.0, o[0]), 2.2), std::pow(std::max(0.0, o[1]), 2.2),
                                         std::pow(std::max(0.0, o[2]), 2.2)});
      return {sat(lin[0]), sat(lin[1]), sat(lin[2])};
    }
    case ToneMap::Neutral: {
      const double x = std::min({c[0], c[1], c[2]}), offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
      RGB v{c[0] - offset, c[1] - offset, c[2] - offset};
      const double peak = std::max({v[0], v[1], v[2]}), start = 0.76;
      if (peak < start) return {sat(v[0]), sat(v[1]), sat(v[2])};
      const double d = 1 - start, new_peak = 1 - d * d / (peak + d - start);
      for (double& k : v) k = k * new_peak / peak;
      const double g = 1 - 1 / (0.15 * (peak - new_peak) + 1);
      return {sat(v[0] + (new_peak - v[0]) * g), sat(v[1] + (new_peak - v[1]) * g), sat(v[2] + (new_peak - v[2]) * g)};
    }
    case ToneMap::Reinhard:
      return {sat(c[0] / (1 + c[0])), sat(c[1] / (1 + c[1])), sat(c[2] / (1 + c[2]))};
    case ToneMap::None:
      break;
  }
  return {sat(c[0]), sat(c[1]), sat(c[2])};
}

double linear_to_srgb(double c) { return c < 0.0031308 ? c * 12.92 : 1.055 * std::pow(std::max(c, 0.0), 1 / 2.4) - 0.055; }

double luminance(RGB c) { return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]; }

}  // namespace prism::gfx
