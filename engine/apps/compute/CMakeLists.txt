# 계산 셰이더 검사 (C7 0단계): 계산 파이프라인, 3D 텍스처, 저장 버퍼, 간접 그리기를 두 백엔드에서 본다.
add_library(prism_compute_check STATIC compute_check.cpp)
target_include_directories(prism_compute_check PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_compute_check PUBLIC prism_gpu prism_gfx prism_shaders prism_app_common PRIVATE prism_warnings)

if(EMSCRIPTEN)
  add_executable(prism_compute main_web.cpp)
  target_link_libraries(prism_compute PRIVATE prism_compute_check prism_kernel prism_warnings)
  prism_web_check_app(prism_compute createPrismCompute)
else()
  add_executable(prism_compute main_native.cpp)
  target_link_libraries(prism_compute PRIVATE prism_compute_check prism_warnings)
  if(PRISM_BUILD_TESTS)
    # GPU 테스트: 장치가 없으면(종료 코드 2) 건너뛴 것으로 친다.
    add_test(NAME gpu.compute.vulkan COMMAND prism_compute ${CMAKE_CURRENT_BINARY_DIR}/compute.png)
    set_tests_properties(gpu.compute.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
    if(APPLE)
      add_test(NAME gpu.compute.metal COMMAND prism_compute ${CMAKE_CURRENT_BINARY_DIR}/compute_metal.png)
      set_tests_properties(gpu.compute.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
        ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
    endif()
  endif()
endif()
