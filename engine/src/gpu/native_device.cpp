// 네이티브에서 쓸 GPU 백엔드를 고른다.
#include <cstdlib>
#include <string_view>

#include "prism/gpu/device.hpp"

namespace prism::gpu {

std::unique_ptr<Device> create_native_device(const DeviceDesc& desc, std::string* error) {
  const char* want = std::getenv("PRISM_GPU");
  const std::string_view w = want ? want : "";
#if defined(__APPLE__)
  if (w == "metal") return create_metal_device(desc, error);
#endif
  if (!w.empty() && w != "vulkan") {
    if (error) *error = "PRISM_GPU: 모르는 백엔드 " + std::string(w);
    return nullptr;
  }
  return create_vulkan_device(desc, error);
}

}  // namespace prism::gpu
