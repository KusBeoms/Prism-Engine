// 계산 셰이더 검사 (C7 0단계): 두 백엔드에서 계산 파이프라인, 3D 텍스처(저장·샘플러·CPU 채우기),
// 읽고 쓰는 저장 버퍼, 버퍼 읽어 오기, 정점 셰이더의 저장 버퍼 읽기, 간접 그리기가 같은 결과를 내는지 본다.
// 입자 계산 셰이더(자연현상 2단계)가 CPU 판과 같은 값을 내는지도 본다.
// 인스턴스 버퍼로 한 번에 여러 곳에 그리기(Draw::instance_data, instance_offset)도 본다.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "prism/gfx/particles.hpp"
#include "prism/gpu/device.hpp"

namespace prism::compute_check {

inline constexpr uint32_t kWidth = 128;
inline constexpr uint32_t kHeight = 128;

// 결과: why가 비면 통과. rgba는 그린 그림(kWidth × kHeight, 실패하면 빈 것일 수 있다).
using Done = std::function<void(std::string why, std::span<const uint8_t> rgba)>;

// 검사를 돌린다. 네이티브는 이 안에서, 웹은 나중에 done을 부른다.
void run(gpu::Device& device, Done done);

// 읽은 값 검사 (시험용으로 따로 둔다): 칸 (x, y, z)의 값이 (x, y, z)/7, 마지막은 CPU 텍스처의 위 판 1.0
std::string check_samples(std::span<const float> values);
// 입자 검사 (자연현상 2단계): GPU가 몇 걸음 움직인 입자가 CPU 판(gfx::particle_step)과 같은가
std::string check_particles(std::span<const gfx::GpuParticle> gpu_values);
// 그림 검사: 모서리는 검정, 가운데는 초록
std::string check_image(std::span<const uint8_t> rgba, uint32_t width, uint32_t height);

}  // namespace prism::compute_check
