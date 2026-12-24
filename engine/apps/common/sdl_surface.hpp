// SDL3 창을 네이티브 GPU 장치의 표면으로 잇는다 (prism_viewer, prism_app).
// macOS는 Metal 레이어, 그 밖(또는 PRISM_GPU=vulkan)은 Vulkan 표면. 창은 장치보다 오래 살아야 한다.
#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>
#if PRISM_VULKAN
#include <vulkan/vulkan.h>
#include <SDL3/SDL_vulkan.h>
#endif

#include <cstdio>
#include <cstring>

#include "prism/gpu/device.hpp"

namespace prism::app {

// SDL_CreateWindow에 줄 깃발
inline SDL_WindowFlags surface_window_flag() {
  return gpu::native_backend() == gpu::Backend::Metal ? SDL_WINDOW_METAL : SDL_WINDOW_VULKAN;
}

inline gpu::SurfaceDesc sdl_surface(SDL_Window* window) {
  gpu::SurfaceDesc surface;
  if (gpu::native_backend() == gpu::Backend::Metal) {
    surface.metal_layer = [window]() -> void* {
      SDL_MetalView view = SDL_Metal_CreateView(window);  // 창을 지울 때 SDL이 함께 지운다
      if (!view) std::fprintf(stderr, "SDL_Metal_CreateView: %s\n", SDL_GetError());
      return view ? SDL_Metal_GetLayer(view) : nullptr;
    };
    return surface;
  }
#if PRISM_VULKAN
  Uint32 count = 0;
  const char* const* exts = SDL_Vulkan_GetInstanceExtensions(&count);
  if (exts) surface.instance_extensions.assign(exts, exts + count);
  surface.create_surface = [window](void* instance) -> uint64_t {
    VkSurfaceKHR s = VK_NULL_HANDLE;
    if (!SDL_Vulkan_CreateSurface(window, static_cast<VkInstance>(instance), nullptr, &s)) {
      std::fprintf(stderr, "SDL_Vulkan_CreateSurface: %s\n", SDL_GetError());
      return 0;
    }
    uint64_t raw = 0;
    std::memcpy(&raw, &s, sizeof s);
    return raw;
  };
#endif
  return surface;
}

}  // namespace prism::app
