// prism_present_check: 창 없이(VK_EXT_headless_surface) 스왑체인 표시 경로를 검사한다.
// 도시를 그려 여러 프레임 보이고, 중간에 크기를 바꿔 스왑체인을 다시 만든다. 검증 오류가 0이어야 한다.
// 종료 코드: 0 통과, 1 실패, 2 headless 표면이나 장치가 없음(건너뜀).
#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "city_renderer.hpp"

int main() {
  using namespace prism;
  uint32_t n = 0;
  vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
  std::vector<VkExtensionProperties> exts(n);
  vkEnumerateInstanceExtensionProperties(nullptr, &n, exts.data());
  bool headless = false;
  for (auto& e : exts)
    if (std::strcmp(e.extensionName, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME) == 0) headless = true;
  if (!headless) {
    std::fprintf(stderr, "VK_EXT_headless_surface가 없어 건너뜀\n");
    return 2;
  }
  gpu::SurfaceDesc surface;
  surface.instance_extensions = {VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME};
  surface.create_surface = [](void* instance) -> uint64_t {
    auto vk_instance = static_cast<VkInstance>(instance);
    auto create = reinterpret_cast<PFN_vkCreateHeadlessSurfaceEXT>(
        vkGetInstanceProcAddr(vk_instance, "vkCreateHeadlessSurfaceEXT"));
    VkHeadlessSurfaceCreateInfoEXT ci{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT, nullptr, 0};
    VkSurfaceKHR s = VK_NULL_HANDLE;
    if (!create || create(vk_instance, &ci, nullptr, &s) != VK_SUCCESS) return 0;
    uint64_t raw = 0;
    std::memcpy(&raw, &s, sizeof s);
    return raw;
  };
  uint32_t validation_errors = 0;
  std::string error;
  auto device = gpu::create_vulkan_device(
      {.validation = true, .validation_error_sink = &validation_errors, .surface = &surface}, &error);
  if (!device) {
    std::fprintf(stderr, "Vulkan 장치를 만들지 못함: %s\n", error.c_str());
    return std::getenv("PRISM_REQUIRE_GPU") ? 1 : 2;
  }
  if (!device->info().validation && std::getenv("PRISM_REQUIRE_VALIDATION")) {
    std::fprintf(stderr, "검증 레이어가 없다\n");
    return 1;
  }
  scene::CityRenderer city;
  if (!city.init(*device, &error)) {
    std::fprintf(stderr, "도시 준비 실패: %s\n", error.c_str());
    return 1;
  }
  scene::OrbitCamera orbit;
  scene::RenderTargets targets;
  bool ok = true;
  const uint32_t sizes[][2] = {{320, 200}, {320, 200}, {320, 200}, {480, 270}, {480, 270}, {200, 320}};
  for (auto [w, h] : sizes) {
    if (!targets.ensure(*device, w, h)) {
      ok = false;
      break;
    }
    city.draw(*device, targets.color, targets.depth, w, h, orbit.camera());
    if (!device->present(targets.color, w, h)) {
      std::fprintf(stderr, "present 실패: %s\n", device->last_error().c_str());
      ok = false;
      break;
    }
    orbit.orbit(10, 2);
  }
  device.reset();
  if (validation_errors) {
    std::fprintf(stderr, "검증 오류 %u개\n", validation_errors);
    ok = false;
  }
  if (ok) std::printf("화면 표시 통과\n");
  return ok ? 0 : 1;
}
