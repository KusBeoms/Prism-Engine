// 물리 하늘 (C4a 218): 지구 대기(레일리, 미, 오존)의 단일 산란을 적분해 하늘 보기 LUT(해 기준 방위 × 고도)를 만든다
// (Hillaire 2020의 sky-view LUT 꼴, 참고 TS 패치 03-atmosphere를 옮김). 해 방향·대기 값이 바뀔 때만 CPU에서 다시 만든다.
// 값은 대기 밖 해 조도 1당 휘도라서, 장면의 해 세기를 곱해 쓴다. 하늘 배경, 환경광(IBL), 먼 거리 공기 원근이 같은 LUT를 읽는다.
#pragma once

#include <array>
#include <vector>

#include "prism/gfx/sky.hpp"

namespace prism::gfx {

struct AtmoParams {
  double rayleigh = 1;    // 레일리 산란 배율 (하늘의 파란 정도)
  double mie = 1;         // 미 산란 배율 (뿌연 정도, 해 둘레 빛무리)
  double altitude = 0.2;  // 관찰자 고도 (km)
  bool operator==(const AtmoParams&) const = default;
};

inline constexpr int kSkyViewW = 64, kSkyViewH = 64;
inline constexpr int kTransW = 128, kTransH = 32;

// 투과율 LUT (고도, 천정 코사인) → 대기 꼭대기까지의 투과율 (땅에 막히면 0). rgb, kTransW × kTransH
std::vector<float> transmittance_lut(const AtmoParams& p);
// 관찰자에서 sun_y(천정 코사인) 쪽으로의 투과율 (해 원반 색, 해질녘 붉어짐)
V3 sun_transmittance(const std::vector<float>& tr, double sun_y, const AtmoParams& p);
// 관찰자에서 고도 elevation(rad)의 천체까지의 투과율을 LUT 없이 바로 적분한다 (지평선 아래는 지평선 값).
// LUT는 지평선 둘레에서 한 칸이 0.9도라 해·달 원반의 색에는 거칠다
V3 disc_transmittance(double elevation, const AtmoParams& p);
// 하늘에 그릴 원반 하나 (해나 달): 대기를 지난 색과, 원반 안에서 아래로 갈수록 붉어지는 정도
struct SkyDisc {
  V3 transmittance{1, 1, 1};
  double slope = 0;  // 파랑 투과율의 로그가 고도 1 rad마다 느는 양 (빨강·초록은 레일리 비로 준다)
};
SkyDisc sky_disc(double elevation, double radius, const AtmoParams& p);
// 하늘 보기 LUT (rgb, kSkyViewW × kSkyViewH): 칸마다 그 방향으로 대기를 32점 적분한다
std::vector<float> sky_view_lut(V3 sun, const AtmoParams& p, const std::vector<float>& tr);
// 방향 → LUT의 (u, v) 0..1 (u는 해와의 방위 차 0..π, v는 고도: 지평선 둘레에 칸을 몰아 준다)
std::array<double, 2> sky_view_uv(V3 d, V3 sun);
// 셰이더와 같은 방식(칸 중심, 쌍선형)으로 읽는다
V3 sample_sky_view(const std::vector<float>& lut, V3 d, V3 sun);
// 땅 가까이의 소광 계수 (1/km): 먼 거리 공기 원근
V3 ground_extinction(const AtmoParams& p);

// 굽힌 물리 하늘 하나: LUT와 장면 단위로 바꾸는 해 조도
struct Atmosphere {
  AtmoParams params;
  V3 sun{0, 1, 0};        // 빛이 오는 쪽 (밤에는 달)
  V3 E{1, 1, 1};          // 대기 밖 조도 (장면 단위, rgb)
  std::vector<float> tr;  // 투과율 LUT
  std::vector<float> lut;  // 하늘 보기 LUT
  // 장면 단위 휘도. 지평선 아래는 땅(반사율 0.2)이 해와 하늘빛을 받아 내는 휘도
  V3 radiance(V3 d) const;
  // 해까지의 투과율 × E (직사광 색)
  V3 direct() const;
};
Atmosphere build_atmosphere(V3 sun, V3 E, const AtmoParams& p);

// 물리 하늘의 빛 (해 높이 −90..90도): 해가 −4도 위면 해(조도 sun_intensity, 흰색)가 대기를 비추고,
// 그 아래로는 반대쪽에 달이 떠서 해 조도의 2% 남짓을 푸르스름하게 비춘다 (해 사이의 어스름은 0으로 이어진다).
struct PhysicalLight {
  V3 dir{0, 1, 0};
  V3 E{0, 0, 0};
  bool moon = false;
};
PhysicalLight physical_light(double elevation_deg, double azimuth_deg, double sun_intensity);

}  // namespace prism::gfx
