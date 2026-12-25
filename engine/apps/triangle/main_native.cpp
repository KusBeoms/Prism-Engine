// prism_triangle [출력.png]: Vulkan으로 삼각형을 그려 PNG로 쓰고 그림을 검사한다.
// 종료 코드: 0 통과, 1 그림이 틀림 또는 검증 오류, 2 장치 없음.
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "image.hpp"
#include "triangle.hpp"

int main(int argc, char** argv) {
  using namespace prism;
  std::string error;
  uint32_t validation_errors = 0;  // 장치를 지운 뒤에도 센다
  auto device = gpu::create_native_device({.validation = true, .validation_error_sink = &validation_errors}, &error);
  if (!device) {
    std::fprintf(stderr, "Vulkan 장치를 만들지 못함: %s\n", error.c_str());
    return std::getenv("PRISM_REQUIRE_GPU") ? 1 : 2;
  }
  auto info = device->info();
  std::printf("장치: %s (%s), 검증 레이어 %s\n", info.adapter.c_str(), info.driver.c_str(),
              info.validation ? "켜짐" : "없음");
  // CI는 PRISM_REQUIRE_VALIDATION=1로 검증 레이어 없이 통과하는 일을 막는다.
  if (!info.validation && std::getenv("PRISM_REQUIRE_VALIDATION")) {
    std::fprintf(stderr, "검증 레이어가 없다 (vulkan-validationlayers)\n");
    return 1;
  }
  gpu::TextureHandle target = triangle::draw(*device);
  if (target.id == 0) {
    std::fprintf(stderr, "그리기 실패: %s\n", device->last_error().c_str());
    return 1;
  }
  int code = 1;
  device->read_texture(target, [&](bool ok, std::span<const uint8_t> rgba) {
    if (!ok) {
      std::fprintf(stderr, "픽셀 읽기 실패: %s\n", device->last_error().c_str());
      return;
    }
    if (argc > 1 && !image::write_png(argv[1], rgba, triangle::kWidth, triangle::kHeight))
      std::fprintf(stderr, "PNG 쓰기 실패: %s\n", argv[1]);
    std::string why = triangle::check(rgba, triangle::kWidth, triangle::kHeight);
    if (!why.empty()) {
      std::fprintf(stderr, "그림이 틀림: %s\n", why.c_str());
      return;
    }
    code = 0;
  });
  // 기다리지 않는 읽기: 그 사이 장치를 다시 써도(만들고 그려도) 먼저 낸 그림이 그대로 온다
  std::vector<uint8_t> first, second;
  for (int i = 0; i < 2 && code == 0; ++i) {
    bool ok = device->start_read(target);
    if (i == 0) ok = ok && triangle::draw(*device).id != 0;
    else
      while (ok && !device->read_ready()) std::this_thread::yield();
    device->finish_read([&](bool good, std::span<const uint8_t> rgba) {
      ok = ok && good;
      (i ? second : first).assign(rgba.begin(), rgba.end());
    });
    if (!ok || (i ? second != first : !triangle::check(first, triangle::kWidth, triangle::kHeight).empty())) {
      std::fprintf(stderr, "기다리지 않는 읽기가 틀림 (%d번째): %s\n", i + 1, device->last_error().c_str());
      code = 1;
    }
  }
  device.reset();
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("삼각형 통과\n");
  return code;
}
