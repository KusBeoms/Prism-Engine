# 플러그인 ABI만 담은 헤더 타깃. 플러그인은 이것만 링크한다.
add_library(prism_abi INTERFACE)
target_include_directories(prism_abi INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

# 커널: 로그, 명령 층, 메시지 버스, 플러그인 로더
add_library(prism_kernel STATIC
  src/kernel/log.cpp
  src/kernel/commands.cpp
  src/kernel/bus.cpp
  src/kernel/plugins.cpp
  src/kernel/kernel.cpp)
target_link_libraries(prism_kernel PUBLIC prism_abi PRIVATE prism_warnings)
if(NOT EMSCRIPTEN AND NOT WIN32)
  target_compile_definitions(prism_kernel PRIVATE PRISM_HAS_DLOPEN=1)
  target_link_libraries(prism_kernel PRIVATE ${CMAKE_DL_LIBS})
endif()

# kit: 로우폴리 프리미티브·팔레트·병합·샘플·시험장. GPU에 기대지 않는 순수 지오메트리.
add_library(prism_kit STATIC
  src/kit/rng.cpp
  src/kit/palette.cpp
  src/kit/geo.cpp
  src/kit/samples.cpp)
target_include_directories(prism_kit PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(prism_kit PRIVATE prism_warnings)

# GPU 층 (RHI). 헤더만 담은 API 타깃과 백엔드 구현.
add_library(prism_gpu_api INTERFACE)
target_include_directories(prism_gpu_api INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

if(EMSCRIPTEN)
  # emdawnwebgpu: Dawn이 관리하는 webgpu.h 구현(브라우저 WebGPU 위). Emscripten 4.0.10 이상.
  add_library(prism_gpu STATIC src/gpu/webgpu/wgpu_device.cpp)
  target_link_libraries(prism_gpu PUBLIC prism_gpu_api PRIVATE prism_warnings)
  target_compile_options(prism_gpu PUBLIC --use-port=emdawnwebgpu)
  target_link_options(prism_gpu PUBLIC --use-port=emdawnwebgpu)
else()
  find_package(Vulkan REQUIRED)
  add_library(prism_gpu STATIC src/gpu/vulkan/vk_device.cpp)
  target_link_libraries(prism_gpu PUBLIC prism_gpu_api PRIVATE prism_warnings Vulkan::Vulkan)
  # Vulkan 구조체는 {sType}만 주고 나머지를 0으로 채우는 관용구를 쓴다.
  set_source_files_properties(src/gpu/vulkan/vk_device.cpp PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
endif()

# 엔진 공용 셰이더
prism_add_shaders(prism_shaders SHADERS
  triangle=shaders/triangle.wgsl
  mesh=shaders/mesh.wgsl)

add_subdirectory(apps/common)
add_subdirectory(apps/triangle)
add_subdirectory(apps/scene)
