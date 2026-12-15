// C2 PBR 검사: GPU 한 프레임 그리기(frame.hpp)가 CPU 기준 계산(prism_gfx)과 같은 값을 내는지 본다.
//   흰 노(white furnace): 하늘이 모든 방향에서 휘도 1이면, 에너지를 지키는 흰 금속 공은 거칠기와 상관없이
//                         배경과 구별되지 않아야 한다(다중 산란 보정 포함, 3% 안).
//   톤매핑: 고른 하늘 휘도를 GPU 후처리(노출 → 톤매핑 → sRGB)에 통과시킨 값이 CPU 식과 같아야 한다.
// TS 기준 그림과의 FLIP 비교 대신, 같은 식을 옮긴 CPU 기준 계산과 견준다.
#pragma once

#include <array>
#include <span>
#include <string>

#include "prism/gpu/device.hpp"

namespace prism::scene {

inline constexpr uint32_t kFurnaceWidth = 240;
inline constexpr uint32_t kFurnaceHeight = 80;
inline constexpr std::array<double, 3> kFurnaceRoughness{0.15, 0.5, 1.0};
// 톤매핑 검사: (톤매핑 번호, 하늘 휘도, 노출 EV)
struct TonemapCase {
  int tonemap;
  double radiance;
  double ev;
};
inline constexpr std::array<TonemapCase, 4> kTonemapCases{{{0, 0.8, 0.0}, {1, 2.0, 0.0}, {2, 0.3, 1.0}, {3, 4.0, -1.0}}};

struct FurnaceTargets {
  gpu::TextureHandle furnace;  // kFurnaceWidth × kFurnaceHeight, 흰 금속 공 셋
  std::array<gpu::TextureHandle, kTonemapCases.size()> tonemap{};  // 16 × 16
};

class CityRenderer;
// 그린다. city는 준비된 도시 그리개(도시는 그리지 않고 패스만 쓴다). 실패하면 id 0이 든다(이유는 device.last_error()).
FurnaceTargets draw_furnace(gpu::Device& device, CityRenderer& city);
std::string check_furnace(std::span<const uint8_t> rgba);
std::string check_tonemap(size_t index, std::span<const uint8_t> rgba);

}  // namespace prism::scene
