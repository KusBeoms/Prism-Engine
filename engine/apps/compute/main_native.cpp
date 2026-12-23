// prism_compute [출력.png]: Vulkan으로 계산 셰이더 검사를 돌린다 (C7 0단계).
// 종료 코드: 0 통과, 1 틀림 또는 검증 오류, 2 장치 없음.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "compute_check.hpp"
#include "image.hpp"

int main(int argc, char** argv) {
  using namespace prism;
  std::string error;
  uint32_t validation_errors = 0;
  auto device = gpu::create_native_device({.validation = true, .validation_error_sink = &validation_errors}, &error);
  if (!device) {
    std::fprintf(stderr, "Vulkan 장치를 만들지 못함: %s\n", error.c_str());
    return std::getenv("PRISM_REQUIRE_GPU") ? 1 : 2;
  }
  auto info = device->info();
  std::printf("장치: %s (%s), 검증 레이어 %s\n", info.adapter.c_str(), info.driver.c_str(),
              info.validation ? "켜짐" : "없음");
  if (!info.validation && std::getenv("PRISM_REQUIRE_VALIDATION")) {
    std::fprintf(stderr, "검증 레이어가 없다 (vulkan-validationlayers)\n");
    return 1;
  }
  int code = 1;
  bool called = false;
  compute_check::run(*device, [&](std::string why, std::span<const uint8_t> rgba) {
    called = true;
    if (argc > 1 && !rgba.empty())
      image::write_png(argv[1], rgba, compute_check::kWidth, compute_check::kHeight);
    if (!why.empty()) {
      std::fprintf(stderr, "계산 셰이더 검사 실패: %s\n", why.c_str());
      return;
    }
    code = 0;
  });
  if (!called) std::fprintf(stderr, "검사가 끝나지 않음\n");
  device.reset();
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("계산 셰이더 검사 통과\n");
  return code;
}
