// 검사 앱들이 같이 쓰는 그림 도구: 픽셀 읽기, NDC→픽셀, PNG 쓰기.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace prism::image {

using Rgba = std::array<uint8_t, 4>;

// 위에서 아래로, 줄마다 width*4 바이트인 RGBA8 이미지의 (x, y) 픽셀.
Rgba at(std::span<const uint8_t> rgba, uint32_t width, uint32_t x, uint32_t y);

// NDC (x 오른쪽, y 위쪽, -1..1)를 픽셀 좌표로. 그림의 위쪽이 0번 줄이다.
std::array<uint32_t, 2> to_pixel(float nx, float ny, uint32_t width, uint32_t height);

// "이름: (r,g,b,a)" 꼴의 설명(실패 이유에 쓴다).
std::string describe(const char* what, Rgba c);

// channel(0 r, 1 g, 2 b)이 v_min 이상이고 다른 두 채널의 ratio배보다 큰가.
bool dominant(Rgba c, int channel, int v_min = 64, float ratio = 1.5f);

// RGBA8 이미지를 PNG로 쓴다 (압축 없는 deflate). 성공하면 true.
bool write_png(const std::string& path, std::span<const uint8_t> rgba, uint32_t width, uint32_t height);

}  // namespace prism::image
