#include "prism/gfx/lights.hpp"

#include "prism/gfx/tonemap.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {
namespace {

constexpr double kPi = 3.14159265358979323846;

double dot3(V3 a, V3 b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

template <size_t N>
int name_index(const std::array<std::string_view, N>& names, std::string_view s) {
  for (size_t i = 0; i < N; ++i)
    if (names[i] == s) return int(i);
  return 0;
}

double dist2(const std::array<double, 3>& a, const std::array<double, 3>& b) {
  const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
  return dx * dx + dy * dy + dz * dz;
}

// 닿는 거리 창: 가운데는 1, 끝에서 부드럽게 0 (Frostbite·Unreal의 (1-(d/r)^4)^2)
double range_window(double d2, double range) {
  if (range <= 0) return 1;
  const double q = d2 / (range * range);
  const double w = std::clamp(1.0 - q * q, 0.0, 1.0);
  return w * w;
}

bool is_local(LightType t) { return t != LightType::Directional && t != LightType::Sky; }

}  // namespace

LightType light_type(std::string_view name) { return LightType(name_index(kLightTypeNames, name)); }
LightUnit light_unit(std::string_view name) { return LightUnit(name_index(kLightUnitNames, name)); }

V3 kelvin_to_rgb(double kelvin) {
  const double t = std::clamp(kelvin, 1000.0, 25000.0);
  // 플랑크 곡선의 CIE 1931 xy (Kim, Kim, Lee, Lee 2002 삼차 근사; 1667 K 아래는 1667 K 식을 늘려 쓴다)
  const double t2 = t * t, t3 = t2 * t;
  const double x = t <= 4000 ? -0.2661239e9 / t3 - 0.2343589e6 / t2 + 0.8776956e3 / t + 0.179910
                             : -3.0258469e9 / t3 + 2.1070379e6 / t2 + 0.2226347e3 / t + 0.240390;
  const double x2 = x * x, x3 = x2 * x;
  const double y = t <= 2222   ? -1.1063814 * x3 - 1.34811020 * x2 + 2.18555832 * x - 0.20219683
                   : t <= 4000 ? -0.9549476 * x3 - 1.37418593 * x2 + 2.09137015 * x - 0.16748867
                               : 3.0817580 * x3 - 5.87338670 * x2 + 3.75112997 * x - 0.37001483;
  // xyY(Y=1) → XYZ → 선형 sRGB (D65)
  const double X = x / y, Y = 1.0, Z = (1.0 - x - y) / y;
  V3 rgb{3.2404542 * X - 1.5371385 * Y - 0.4985314 * Z, -0.9692660 * X + 1.8760108 * Y + 0.0415560 * Z,
         0.0556434 * X - 0.2040259 * Y + 1.0572252 * Z};
  for (double& c : rgb) c = std::max(c, 0.0);
  const double l = luminance(rgb);
  if (l > 0)
    for (double& c : rgb) c /= l;
  return rgb;
}

double to_candela(LightType type, double intensity, LightUnit unit) {
  const double v = std::max(intensity, 0.0);
  switch (type) {
    case LightType::Directional:
    case LightType::Sky:
      return v;
    case LightType::Rect:
    case LightType::Disk:
      return unit == LightUnit::Lumen ? v / kPi : v;
    case LightType::Point:
    case LightType::Spot:
      return unit == LightUnit::Lumen ? v / (4 * kPi) : v;
  }
  return v;
}

double from_candela(LightType type, double candela, LightUnit unit) {
  const double one = to_candela(type, 1.0, unit);
  return one > 0 ? candela / one : candela;
}

PackedLight pack_light(const Light& l, const std::array<double, 3>& camera) {
  PackedLight p{};
  const bool local = is_local(l.type);
  for (int i = 0; i < 3; ++i) {
    p.pos[i] = local ? float(l.position[size_t(i)] - camera[size_t(i)]) : 0.0f;
    p.color[i] = float(l.color[size_t(i)] * l.candela * kLuxScale);
    p.dir[i] = float(l.forward[size_t(i)]);
    p.right[i] = float(l.right[size_t(i)]);
  }
  p.pos[3] = local ? float(std::max(l.range, 0.01)) : 0.0f;
  p.color[3] = float(int(l.type));
  const double outer = std::clamp(l.outer_deg, 1.0, 179.0);
  const double inner = std::clamp(l.inner_deg, 0.0, outer);
  p.dir[3] = float(std::cos(outer * 0.5 * kPi / 180.0));
  p.shape[0] = float(std::cos(inner * 0.5 * kPi / 180.0));
  p.shape[1] = float(std::max(l.width, 0.0) * 0.5);
  p.shape[2] = float(std::max(l.type == LightType::Disk ? l.width : l.height, 0.0) * 0.5);
  p.shape[3] = -1.0f;
  return p;
}

double light_importance(const Light& l, const std::array<double, 3>& camera) {
  const double power = l.candela * luminance(l.color);
  if (power <= 0 || l.type == LightType::Sky) return 0;
  if (l.type == LightType::Directional) return 1e30 * power;
  const double d2 = dist2(l.position, camera);
  if (l.range > 0 && d2 > l.range * l.range) {
    // 카메라는 빛 밖이어도 보이는 곳은 빛 안일 수 있다: 빛 가장자리까지 거리로 잰다
    const double edge = std::sqrt(d2) - l.range;
    return power / std::max(edge * edge, 1.0) * 1e-3;
  }
  return power / std::max(d2, 1.0);
}

std::vector<size_t> select_lights(const std::vector<Light>& lights, const std::array<double, 3>& camera, size_t max) {
  std::vector<std::pair<double, size_t>> keyed;
  keyed.reserve(lights.size());
  for (size_t i = 0; i < lights.size(); ++i) {
    const double k = light_importance(lights[i], camera);
    if (k > 0) keyed.push_back({k, i});
  }
  std::stable_sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  if (keyed.size() > max) keyed.resize(max);
  std::vector<size_t> out;
  out.reserve(keyed.size());
  for (auto& [k, i] : keyed) out.push_back(i);
  return out;
}

double illuminance_at(const Light& l, const std::array<double, 3>& p) {
  if (l.type == LightType::Sky) return 0;
  if (l.type == LightType::Directional) return l.candela;
  const double d2 = std::max(dist2(l.position, p), 1e-4);
  double e = l.candela / std::max(d2, 0.01) * range_window(d2, l.range);
  const double d = std::sqrt(d2);
  const V3 to{(p[0] - l.position[0]) / d, (p[1] - l.position[1]) / d, (p[2] - l.position[2]) / d};
  const double c = dot3(to, normalize3(l.forward));
  if (l.type == LightType::Spot) {
    const double outer = std::cos(std::clamp(l.outer_deg, 1.0, 179.0) * 0.5 * kPi / 180.0);
    const double inner = std::cos(std::clamp(l.inner_deg, 0.0, std::clamp(l.outer_deg, 1.0, 179.0)) * 0.5 * kPi / 180.0);
    const double t = std::clamp((c - outer) / std::max(inner - outer, 1e-4), 0.0, 1.0);
    e *= t * t;
  } else if (l.type == LightType::Rect || l.type == LightType::Disk) {
    e *= std::max(c, 0.0);  // 한쪽 면으로만, 비스듬하면 약하게
  }
  return e;
}

}  // namespace prism::gfx
