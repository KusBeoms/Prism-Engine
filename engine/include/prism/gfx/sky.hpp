// 해석적 하늘과 환경광(IBL) 굽기 (gfx/ibl/*.ts 이식).
//   하늘 모델: 위 반구는 지평선→천정, 아래 반구는 지평선→땅, 해 둘레 달무리. 해 원반은 넣지 않는다(직사광이 맡는다).
//   조도: 하늘을 구면 조화(SH) 9계수로 투영하고 코사인 합성곱(Ramamoorthi·Hanrahan 2001)
//   스펙큘러: 팔면체로 편 방향 지도를 거칠기 단계마다 GGX로 사전 필터해 세로로 쌓은 아틀라스
// 값은 선형 복사 휘도. shaders/sky.wgsl·pbr.wgsl이 같은 식과 같은 배치를 읽는다.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace prism::gfx {

using V3 = std::array<double, 3>;

struct SkyParams {
  V3 sun_dir{0.5, 0.8, 0.3};  // 해 쪽 단위 벡터 (y 위)
  V3 zenith{0.12, 0.2, 0.32};
  V3 horizon{0.3, 0.32, 0.34};
  V3 ground{0.1, 0.1, 0.1};
  V3 halo{0.2, 0.18, 0.14};
  double halo_power = 8;
  double horizon_sharpness = 0.45;
  bool operator==(const SkyParams&) const = default;
};

V3 normalize3(V3 v);
// 해 높이(도, 0 지평선 90 머리 위)와 방위(도, +z에서 +x 쪽으로)에서 해 쪽 단위 벡터
V3 sun_direction(double elevation_deg, double azimuth_deg);

// 해·달 (C3a 184): 해 높이 −90..90도. 해가 지면(높이 < 0) 반대쪽 하늘에 달이 뜨고 직사광은 달빛으로 바뀐다.
// 하늘 색은 한낮(20도 위) → 노을(2도 둘레) → 밤(−12도 아래)으로 섞인다.
struct DirectLight {
  V3 dir{0, 1, 0};      // 빛이 오는 쪽 단위 벡터
  V3 color{1, 1, 1};    // 해 세기 1일 때의 색 × 세기 (달은 아주 어둡다)
  bool moon = false;
  const char* phase = "day";  // day, dusk, night
};
DirectLight direct_light(double elevation_deg, double azimuth_deg);
// 해 높이에 맞춘 하늘 (색과 달무리, 밤에는 달 둘레 옅은 무리)
SkyParams sky_for_sun(double elevation_deg, double azimuth_deg);
// 방향 d(단위, y 위)의 하늘 휘도
V3 sky_radiance(const SkyParams& p, V3 d);

// SH 9계수 (색마다 셋, [c0.rgb, c1.rgb, ...] 27개)
using SH9 = std::array<double, 27>;
std::array<double, 9> sh_basis(V3 d);
SH9 project_sh(const SkyParams& p, int samples = 2048);
SH9 irradiance_sh(const SH9& radiance);  // 코사인 합성곱
V3 eval_sh(const SH9& sh, V3 d);
// 무차별 조도 E(n) = ∫ L max(0, n·ω) dω (검사용)
V3 brute_irradiance(const SkyParams& p, V3 n, int samples = 20000);

// 팔면체 사상
std::array<double, 2> oct_encode(V3 d);
V3 oct_decode(double u, double v);

inline constexpr int kEnvSize = 32;    // 단계 하나의 가로·세로
inline constexpr int kEnvLevels = 6;   // 거칠기 단계 (i / (단계 수 - 1))
// 환경 텍스처의 세로: 단계들 + SH 줄 하나 (맨 아래 줄 x = 0..8에 조도 SH 계수)
inline constexpr int kEnvHeight = kEnvSize * kEnvLevels + 1;

// 거칠기 단계를 쌓은 아틀라스 (RGBA float, 가로 kEnvSize, 세로 kEnvSize·kEnvLevels). 0단계가 맨 위 줄부터.
std::vector<float> prefilter_atlas(const SkyParams& p, int samples = 64);
// 아틀라스를 셰이더와 같은 방식으로 읽는다 (칸 안 쌍선형, 단계 사이 선형)
V3 sample_atlas(const std::vector<float>& atlas, V3 d, double roughness);

// GPU에 올릴 환경 텍스처 (half RGBA, kEnvSize × kEnvHeight): 아틀라스 + 조도 SH 줄. scale은 휘도에 곱한다.
struct EnvBake {
  SkyParams sky;
  SH9 sh{};                    // 조도 SH
  std::vector<uint16_t> half;  // kEnvSize*kEnvHeight*4
  double ms = 0;               // 굽는 데 걸린 시간
};
EnvBake bake_environment(const SkyParams& p);
// 고른 흰 환경(세기 1): 백색로 검사용
EnvBake bake_uniform_environment(double radiance);

// 아무 하늘이나 굽기 (C4a 218: 물리 하늘, HDR 그림 하늘): 방향 → 휘도 함수를 받는다
using RadianceFn = std::function<V3(V3)>;
SH9 project_sh(const RadianceFn& radiance, int samples = 2048);
EnvBake bake_environment(const RadianceFn& radiance);

// HDR 그림 하늘 (등장방형, 선형 rgb). 가로 u = atan2(x, z)/2π + 0.5 (+ 돌림), 세로 v = acos(y)/π (위가 0)
struct SkyImage {
  int width = 0, height = 0;
  std::vector<float> rgb;  // width*height*3
};
// 방향 d의 그림 좌표 (0..1). rotation_deg만큼 하늘을 +y 둘레로 돌린다 (셰이더와 같은 식)
std::array<double, 2> equirect_uv(V3 d, double rotation_deg);
// 쌍선형으로 읽는다 (가로는 이어 붙이고 세로는 끝에서 멈춘다)
V3 sample_equirect(const SkyImage& img, V3 d, double rotation_deg);
// 가로가 max_width보다 크면 상자 평균으로 줄인다 (굽기·올리기용)
SkyImage downsample_equirect(const SkyImage& img, int max_width);

}  // namespace prism::gfx
