// C0 삼각형: 두 백엔드가 같은 코드로 같은 그림을 그리는지 보는 가장 작은 장면.
#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "prism/gpu/device.hpp"

namespace prism::triangle {

inline constexpr uint32_t kWidth = 256;
inline constexpr uint32_t kHeight = 256;

// 오프스크린 타깃에 삼각형을 그리고 그 텍스처를 돌려준다. 실패하면 id 0.
gpu::TextureHandle draw(gpu::Device& device);

// 읽은 픽셀이 기대한 그림인지 본다. 틀리면 이유를 돌려주고, 맞으면 빈 문자열.
// 기준: 모서리는 지운 색(검정), 가운데는 칠해짐, 세 꼭짓점 근처는 빨강/초록/파랑이 가장 세다.
std::string check(std::span<const uint8_t> rgba, uint32_t width, uint32_t height);

// RGBA8 이미지를 PNG로 쓴다 (압축 없는 deflate). 성공하면 true.
bool write_png(const std::string& path, std::span<const uint8_t> rgba, uint32_t width, uint32_t height);

}  // namespace prism::triangle
