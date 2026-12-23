// FFT 바다: 바람이 정한 파도 스펙트럼(Pierson-Moskowitz 꼴, 바람 쪽으로 퍼짐)을 정사각 조각 셋에 나눠 담고 역푸리에 변환으로 수면을 만든다.
// 조각 셋(한 변 700·100·16 m)은 파장 띠를 나눠 맡고 되풀이된다. 파장이 겹치지 않아 더하면 하나의 바다가 된다.
// GPU는 shaders/ocean_fft.wgsl이 같은 식을 풀고 (칸 수는 품질 단계), CPU는 water.height와 물 밑 판정이 부를 때만 64칸으로 푼다.
// 위상은 씨앗과 파수로만 정해지고 바람은 높이만 바꾼다: 날씨가 바뀌어도 수면이 튀지 않고, 칸 수가 달라도 같은 파도다.
#pragma once

#include <array>
#include <complex>
#include <cstdint>
#include <vector>

#include "prism/gfx/water.hpp"

namespace prism::gfx {

inline constexpr int kOceanCascades = 3;
inline constexpr std::array<double, kOceanCascades> kOceanSize{700, 100, 16};     // 조각 한 변 (m)
inline constexpr std::array<double, kOceanCascades + 1> kOceanBand{0, 0.26, 1.6, 1e9};  // 조각이 맡는 파수 (1/m)
inline constexpr double kOceanPeriod = 512;  // 모든 각진동수를 2π/이것의 배수로 맞춘다 (시각을 접어도 이어진다, 초)
inline constexpr int kOceanCpuN = 64;

// 스펙트럼을 정하는 값. 같으면 같은 바다다
struct OceanSea {
  double height = 0;      // 유의 파고 (m, water_waves와 같은 값)
  double peak = 1;        // 가장 센 파수 (1/m)
  double direction = 0;   // 바람이 불어 가는 쪽 (엔진 방위, 라디안)
  double chop = 0;        // 가로 밀림 배율
  uint32_t seed = 1;
  bool operator==(const OceanSea&) const = default;
};
OceanSea ocean_sea(const WaterParams& p, double wind_speed, double wind_direction_deg, uint32_t seed = 1);

// 흰 물마루: 접힘이 표준편차의 몇 배를 넘는 자리가 거품인가. 덮는 넓이가 3.84e-6·U^3.41이 되게 한다
// (Monahan & O'Muircheartaigh 1980. 11 m/s에서 1.4%, 20 m/s에서 10%). 4 m/s 밑은 없다
double whitecap_level(double wind_speed);

// 시각 0의 스펙트럼: 조각마다 n×n칸(줄은 z), 칸마다 h0(k)와 conj(h0(−k)). out 크기 4·3·n·n.
// variance가 있으면 조각마다 면 기울기 제곱 평균(x·z 합)을 넣는다
void ocean_spectrum(const OceanSea& sea, int n, std::vector<float>& out, std::array<double, kOceanCascades>* variance = nullptr);

// CPU에서 푼 수면 (64칸)
class OceanSurface {
public:
  void update(const OceanSea& sea, double t);
  // 원래 자리 (x0, z0)가 옮겨 간 양 (x, 높이, z)
  std::array<double, 3> displacement(double x0, double z0) const;
  // 조각 c의 격자점 하나 (밀림은 배율을 곱하기 전, 시험용)
  std::array<double, 3> cell(int c, int x, int z) const;
  // 자리 (x, z)의 수면 높이 (가로 밀림을 되짚는다)
  double height(double x, double z) const;

private:
  OceanSea sea_;
  double time_ = -1;
  std::vector<float> h0_;
  std::vector<std::complex<float>> flat_, up_;  // 조각마다 n×n: 가로 밀림 x + i z, 높이
};

// 자리의 수면 높이. 같은 바다·시각으로 이어 부르면 한 번만 푼다 (부르는 스레드마다 따로)
double ocean_height(const OceanSea& sea, double x, double z, double t);

}  // namespace prism::gfx
