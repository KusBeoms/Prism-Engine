// prism_scene [출력.png [시험장.png [도시.png [흰노.png]]]]: Vulkan으로 C1 검사 장면을 그려 PNG로 쓰고 그림을 검사한다.
// 종료 코드: 0 통과, 1 그림이 틀림 또는 검증 오류, 2 장치 없음.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "image.hpp"
#include "scene.hpp"

int main(int argc, char** argv) {
  using namespace prism;
  std::string error;
  uint32_t validation_errors = 0;  // 장치를 지운 뒤에도 센다
  auto device = gpu::create_vulkan_device({.validation = true, .validation_error_sink = &validation_errors}, &error);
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
  scene::Targets t = scene::draw(*device);
  if (!t.main.id || !t.probe.id || !t.ground.id || !t.city.id) {
    std::fprintf(stderr, "그리기 실패: %s\n", device->last_error().c_str());
    return 1;
  }
  std::string why;
  device->read_texture(t.main, [&](bool ok, std::span<const uint8_t> rgba) {
    if (!ok) {
      why = "픽셀 읽기 실패: " + device->last_error();
      return;
    }
    if (argc > 1 && !image::write_png(argv[1], rgba, scene::kWidth, scene::kHeight))
      std::fprintf(stderr, "PNG 쓰기 실패: %s\n", argv[1]);
    why = scene::check_main(rgba);
  });
  if (why.empty()) {
    device->read_texture(t.probe, [&](bool ok, std::span<const uint8_t> rgba) {
      why = ok ? scene::check_probe(rgba) : "감김 검사 픽셀 읽기 실패";
    });
  }
  if (why.empty()) {
    device->read_texture(t.ground, [&](bool ok, std::span<const uint8_t> rgba) {
      if (!ok) {
        why = "시험장 픽셀 읽기 실패";
        return;
      }
      if (argc > 2 && !image::write_png(argv[2], rgba, scene::kWidth, scene::kHeight))
        std::fprintf(stderr, "PNG 쓰기 실패: %s\n", argv[2]);
      why = scene::check_ground(rgba);
    });
  }
  if (why.empty()) {
    device->read_texture(t.city, [&](bool ok, std::span<const uint8_t> rgba) {
      if (!ok) {
        why = "도시 픽셀 읽기 실패";
        return;
      }
      if (argc > 3 && !image::write_png(argv[3], rgba, scene::kWidth, scene::kHeight))
        std::fprintf(stderr, "PNG 쓰기 실패: %s\n", argv[3]);
      why = scene::check_city(rgba);
    });
  }
  // C2: 흰 노와 톤매핑 (GPU 한 프레임 그리기 = CPU 기준 계산)
  if (why.empty()) {
    if (!t.pbr.furnace.id) why = "흰 노 그리기 실패: " + device->last_error();
    else
      device->read_texture(t.pbr.furnace, [&](bool ok, std::span<const uint8_t> rgba) {
        if (!ok) {
          why = "흰 노 픽셀 읽기 실패";
          return;
        }
        if (argc > 4 && !image::write_png(argv[4], rgba, scene::kFurnaceWidth, scene::kFurnaceHeight))
          std::fprintf(stderr, "PNG 쓰기 실패: %s\n", argv[4]);
        why = scene::check_furnace(rgba);
      });
  }
  for (size_t k = 0; why.empty() && k < t.pbr.tonemap.size(); ++k) {
    if (!t.pbr.tonemap[k].id) {
      why = "톤매핑 그리기 실패";
      break;
    }
    device->read_texture(t.pbr.tonemap[k], [&](bool ok, std::span<const uint8_t> rgba) {
      why = ok ? scene::check_tonemap(k, rgba) : "톤매핑 픽셀 읽기 실패";
    });
  }
  device.reset();
  if (why.empty() && validation_errors > 0) why = "검증 오류 " + std::to_string(validation_errors) + "개";
  if (!why.empty()) {
    std::fprintf(stderr, "장면 실패: %s\n", why.c_str());
    return 1;
  }
  std::printf("장면 통과\n");
  return 0;
}
