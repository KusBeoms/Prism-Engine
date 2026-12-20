// 물 (자연현상 7단계): 미리 설정과 Gerstner 파도 식. 셰이더 shaders/water.wgsl의 water_disp와 한 줄씩 같다.
#include "prism/gfx/water.hpp"

#include <algorithm>
#include <cmath>

namespace prism::gfx {
namespace {

constexpr double kPi = 3.14159265358979323846;

struct Preset {
  std::string_view name;
  WaterParams p;
};

const std::array<Preset, 4>& presets() {
  static const std::array<Preset, 4> list = [] {
    std::array<Preset, 4> a{};
    a[0].name = "ocean";
    a[0].p.kind = WaterKind::Ocean;
    a[0].p.color = {0.015, 0.09, 0.16};
    a[0].p.clarity = 14;
    a[0].p.waves = 1;
    a[0].p.choppiness = 0.7;
    a[0].p.foam = 0.6;
    a[1].name = "lake";
    a[1].p.kind = WaterKind::Lake;
    a[1].p.color = {0.04, 0.16, 0.14};
    a[1].p.clarity = 6;
    a[1].p.waves = 1;
    a[1].p.choppiness = 0.4;
    a[1].p.foam = 0.25;
    a[2].name = "river";
    a[2].p.kind = WaterKind::River;
    a[2].p.color = {0.12, 0.13, 0.08};
    a[2].p.clarity = 1.5;
    a[2].p.waves = 1;
    a[2].p.choppiness = 0.3;
    a[2].p.foam = 0.35;
    a[2].p.flow_speed = 1.5;
    a[2].p.roughness = 0.06;
    a[3].name = "waterfall";
    a[3].p.kind = WaterKind::Waterfall;
    a[3].p.color = {0.5, 0.58, 0.6};
    a[3].p.clarity = 0.6;
    a[3].p.waves = 0;
    a[3].p.choppiness = 0;
    a[3].p.foam = 1;
    a[3].p.flow_speed = 6;
    a[3].p.roughness = 0.12;
    return a;
  }();
  return list;
}

uint32_t hash32(uint32_t x) {
  x ^= x >> 16;
  x *= 0x7feb352du;
  x ^= x >> 15;
  x *= 0x846ca68bu;
  x ^= x >> 16;
  return x;
}
double hash01(uint32_t x) { return double(hash32(x)) / 4294967296.0; }

}  // namespace

bool water_preset(std::string_view name, WaterParams& out) {
  for (const Preset& p : presets())
    if (p.name == name) {
      out = p.p;
      return true;
    }
  return false;
}

std::span<const std::string_view> water_preset_names() {
  static const std::array<std::string_view, 4> names = [] {
    std::array<std::string_view, 4> n{};
    for (size_t i = 0; i < presets().size(); ++i) n[i] = presets()[i].name;
    return n;
  }();
  return names;
}

WaterWaves water_waves(const WaterParams& p, double wind_speed, double wind_direction_deg, uint32_t seed) {
  WaterWaves out;
  const double u = std::clamp(wind_speed, 0.0, 40.0);
  // 바람이 만드는 유의 파고 (Pierson-Moskowitz 어림 0.21 U²/g)와 가장 센 파장 (2π U² / g / 0.77²)
  double hs = 0.21 * u * u / kWaterGravity;
  double peak = std::max(2.0 * kPi * u * u / kWaterGravity / (0.77 * 0.77), 1.0);
  double lo = 1.2, hi = 160;  // 파장 범위 (m)
  switch (p.kind) {
    case WaterKind::Ocean: hs = std::max(hs, 0.08); break;
    case WaterKind::Lake:  // 바람이 닿는 거리가 짧아 짧은 파도만 작게
      hs = std::min(hs * 0.12, 0.35) + 0.01;
      peak = std::min(peak, 4.0);
      hi = 12;
      break;
    case WaterKind::River:
      hs = std::min(hs * 0.04, 0.08) + 0.005;
      peak = std::min(peak, 2.0);
      hi = 4;
      break;
    case WaterKind::Waterfall: hs = 0; break;
  }
  hs *= std::max(0.0, p.waves);
  const double wind_az = wind_direction_deg * kPi / 180;
  // 꼭대기 뾰족함은 바람이 셀수록 (잔잔한 날 파도는 둥글다)
  const double choppy = std::clamp(p.choppiness, 0.0, 1.0) * std::clamp(u / 8.0, 0.15, 1.0);
  double weights[kWaterWaves];
  double total = 0;
  for (int i = 0; i < kWaterWaves; ++i) {
    WaterWave& w = out.w[size_t(i)];
    // 파장: lo..hi를 로그로 고르게 (씨앗으로 조금 흔듦), 방향: 바람 쪽 둘레로 퍼짐 (짧은 파도일수록 넓게)
    const double f = (double(i) + 0.3 + 0.4 * hash01(seed * 977u + uint32_t(i) * 13u)) / double(kWaterWaves);
    const double lambda = lo * std::pow(hi / lo, f);
    const double spread = (0.35 + 0.9 * (1.0 - f)) * (hash01(seed * 331u + uint32_t(i) * 7u + 1u) * 2 - 1);
    const double az = wind_az + spread;
    w.dir_x = std::sin(az);
    w.dir_z = std::cos(az);
    w.k = 2 * kPi / lambda;
    w.omega = std::sqrt(kWaterGravity * w.k);
    w.phase0 = 2 * kPi * hash01(seed * 131u + uint32_t(i) * 29u + 3u);
    // 높이 무게: 가장 센 파장 둘레 로그 정규 분포 × 바람 쪽일수록 큼
    const double d = std::log(lambda / peak);
    const double c = std::cos(spread);
    weights[i] = std::exp(-d * d / (2 * 0.55 * 0.55)) * (0.15 + 0.85 * c * c);
    total += weights[i];
  }
  double sum2 = 0;
  for (int i = 0; i < kWaterWaves; ++i) {
    WaterWave& w = out.w[size_t(i)];
    // 유의 파고 Hs = 4·√(Σ a²/2)를 맞추도록 무게의 제곱근으로 나눈다
    w.amp = total > 0 ? hs / 4.0 * std::sqrt(2.0 * weights[i] / total) : 0.0;
    sum2 += w.amp * w.amp;
    // 가로 밀림: 꼭대기가 겹쳐 고리가 생기지 않게 q·k·amp ≤ 1/N
    w.q = w.amp > 0 ? choppy / (w.k * w.amp * kWaterWaves) : 0.0;
  }
  out.significant_height = 4.0 * std::sqrt(sum2 / 2.0);
  return out;
}

std::array<double, 3> water_displacement(const WaterWaves& waves, double x0, double z0, double t) {
  std::array<double, 3> d{0, 0, 0};
  for (const WaterWave& w : waves.w) {
    if (w.amp <= 0) continue;
    const double th = w.k * (w.dir_x * x0 + w.dir_z * z0) - w.omega * t + w.phase0;
    const double c = std::cos(th), s = std::sin(th);
    d[0] += w.q * w.amp * w.dir_x * c;
    d[2] += w.q * w.amp * w.dir_z * c;
    d[1] += w.amp * s;
  }
  return d;
}

double water_height(const WaterWaves& waves, double x, double z, double t) {
  // 고정점 되풀이: x0 = x − 가로 밀림(x0). q·k·amp 합이 1보다 작아 수렴한다
  double x0 = x, z0 = z;
  for (int i = 0; i < 8; ++i) {
    const std::array<double, 3> d = water_displacement(waves, x0, z0, t);
    x0 = x - d[0];
    z0 = z - d[2];
  }
  return water_displacement(waves, x0, z0, t)[1];
}

double water_phase(const WaterWave& w, double ox, double oz, double t) {
  const double th = w.k * (w.dir_x * ox + w.dir_z * oz) - w.omega * t + w.phase0;
  const double two_pi = 2 * kPi;
  return th - two_pi * std::floor(th / two_pi);
}

}  // namespace prism::gfx
