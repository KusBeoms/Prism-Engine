// prism_ui_check [출력.png]: Vulkan으로 ImGui 창을 그려 PNG로 쓰고 그림을 검사한다.
// 종료 코드: 0 통과, 1 그림이 틀림 또는 검증 오류, 2 장치 없음.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "image.hpp"
#include "ui_check.hpp"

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
  std::string why_draw;
  gpu::TextureHandle target = ui_check::draw(*device, &why_draw);
  if (target.id == 0) {
    std::fprintf(stderr, "그리기 실패: %s\n", why_draw.c_str());
    ui_check::shutdown();
    return 1;
  }
  int code = 1;
  device->read_texture(target, [&](bool ok, std::span<const uint8_t> rgba) {
    if (!ok) {
      std::fprintf(stderr, "픽셀 읽기 실패: %s\n", device->last_error().c_str());
      return;
    }
    if (argc > 1 && !image::write_png(argv[1], rgba, ui_check::kWidth, ui_check::kHeight))
      std::fprintf(stderr, "PNG 쓰기 실패: %s\n", argv[1]);
    std::string why = ui_check::check(rgba, ui_check::kWidth, ui_check::kHeight);
    if (!why.empty()) {
      std::fprintf(stderr, "그림이 틀림: %s\n", why.c_str());
      return;
    }
    code = 0;
  });
  ui_check::shutdown();
  device.reset();
  if (validation_errors > 0) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    code = 1;
  }
  if (code == 0) std::printf("UI 그리개 통과\n");
  return code;
}
