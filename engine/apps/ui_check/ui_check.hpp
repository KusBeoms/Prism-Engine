// UI 그리개 검사: ImGui 창 몇 개를 RHI로 그려 두 백엔드(Vulkan·WebGPU)가 같은 그림을 내는지 본다.
// 알파 섞기, 그리기마다 잘라내기, 텍스처(글꼴 아틀라스와 앱이 그린 뷰포트 텍스처), 이전 내용 위에 그리기를 본다.
#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "prism/gpu/device.hpp"

namespace prism::ui_check {

inline constexpr uint32_t kWidth = 320;
inline constexpr uint32_t kHeight = 200;

// ImGui 컨텍스트를 만들고 세 프레임을 돌린 뒤 마지막 프레임을 타깃에 그린다. 실패하면 id 0과 이유.
gpu::TextureHandle draw(gpu::Device& device, std::string* error);
// 그린 뒤 ImGui와 그리개를 정리한다(장치를 지우기 전에).
void shutdown();

// 읽은 픽셀이 기대한 그림인지 본다. 틀리면 이유, 맞으면 빈 문자열.
std::string check(std::span<const uint8_t> rgba, uint32_t width, uint32_t height);

}  // namespace prism::ui_check
