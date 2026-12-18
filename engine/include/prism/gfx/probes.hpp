// SH 프로브 GI (C4 186): 상자 안 격자 점마다 큐브 면 6장을 그려 조도 SH 9계수(색마다 셋)로 줄인다.
// 셰이더(material.wgsl·pbr.wgsl의 probe_irradiance)가 둘레 프로브 8개를 섞어 하늘 환경광 대신 쓴다.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "prism/gfx/brdf.hpp"
#include "prism/gfx/sky.hpp"

namespace prism::gfx {

struct ProbeGrid {
  V3 origin{0, 0, 0};                // 첫 프로브 (격자 모서리)
  std::array<int, 3> counts{2, 2, 2};  // 축마다 프로브 수 (2 이상)
  V3 spacing{1, 1, 1};               // 프로브 사이 거리 (m)
};

inline constexpr int kProbeFaceSize = 16;  // 큐브 면 한 장의 가로·세로 (px)
inline constexpr int kProbeAxisMax = 32;   // 축마다 프로브 수 상한
inline constexpr int kProbeMax = 4096;     // 프로브 수 상한

// 상자(가운데·크기)의 모서리에서 모서리까지 counts개씩 (수는 2..kProbeAxisMax로, 전체는 kProbeMax 이하로 묶는다)
ProbeGrid grid_in_box(V3 center, V3 size, std::array<int, 3> counts);
// 수를 2..kProbeAxisMax로, 전체를 kProbeMax 이하로 묶는다 (가장 많은 축부터 줄인다)
std::array<int, 3> clamp_probe_counts(std::array<int, 3> counts);
int probe_total(const ProbeGrid& g);
// index = ix + iy·nx + iz·nx·ny
V3 probe_position(const ProbeGrid& g, int index);

// 큐브 면: 보는 쪽, 위, 오른쪽 (오른쪽 = 보는 쪽 × 위, 카메라 화면 오른쪽과 같다)
struct CubeFace {
  V3 dir, up, right;
};
const std::array<CubeFace, 6>& cube_faces();
// 면 face의 화소 (x, y) 가운데가 보는 방향 (y는 위 줄부터)
V3 cube_texel_dir(int face, int x, int y, int size);
// 큐브 6면(면마다 size×size 화소, rgb float, 위 줄부터)을 조도 SH로 (입체각 가중 → 휘도 SH → 코사인 합성곱)
SH9 cube_irradiance_sh(std::span<const float> rgb, int size);

// GPU 프로브 텍스처 (half RGBA, 가로 9·nx, 세로 ny·nz): 화소 (ix·9 + k, iz·ny + iy)에 프로브의 계수 k
std::vector<uint16_t> pack_probe_texture(const ProbeGrid& g, std::span<const SH9> sh);
// 셰이더와 같은 식: p를 법선 쪽으로 bias만큼 민 자리의 조도 (둘레 8개를 세 방향 선형 × 마주 보는 정도로 섞는다).
// 볼륨 밖이면 false
bool sample_probes(const ProbeGrid& g, std::span<const SH9> sh, V3 p, V3 n, double bias, V3* out);

}  // namespace prism::gfx
