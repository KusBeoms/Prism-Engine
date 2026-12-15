// C1 장면 검사: 메시·깊이·유니폼·컬링과 카메라 상대 렌더링이 두 백엔드에서 같은 그림을 내는지 본다.
// 장면은 월드 원점에서 4000 km 떨어진 곳에 있다(float로 바로 올리면 0.5 m 단위로 흔들리는 거리).
#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "furnace.hpp"
#include "prism/gpu/device.hpp"

namespace prism::scene {

inline constexpr uint32_t kWidth = 256;
inline constexpr uint32_t kHeight = 256;

struct Targets {
  gpu::TextureHandle main;   // 장면 그림
  gpu::TextureHandle probe;  // 감김 검사: 왼쪽 앞면 삼각형은 보이고 오른쪽 뒷면 삼각형은 안 보여야 한다
  gpu::TextureHandle ground;  // 키트 시험장(build_proving_ground)을 비스듬한 위 카메라로 본 그림
  gpu::TextureHandle city;    // C++ citygen으로 지은 표본 도시(지형·도로·건물·나무)를 높은 곳에서 본 그림
  FurnaceTargets pbr;         // C2: 흰 노와 톤매핑 (furnace.hpp)
};

// 네 그림을 그린다. 실패하면 id 0이 든다(이유는 device.last_error()).
Targets draw(gpu::Device& device);

// 읽은 픽셀이 기대한 그림인지 본다. 틀리면 이유, 맞으면 빈 문자열.
std::string check_main(std::span<const uint8_t> rgba);
std::string check_probe(std::span<const uint8_t> rgba);
std::string check_ground(std::span<const uint8_t> rgba);
std::string check_city(std::span<const uint8_t> rgba);

}  // namespace prism::scene
