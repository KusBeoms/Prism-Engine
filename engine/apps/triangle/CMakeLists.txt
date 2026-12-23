add_library(prism_triangle_scene STATIC triangle.cpp)
target_include_directories(prism_triangle_scene PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_triangle_scene PUBLIC prism_gpu prism_shaders prism_app_common PRIVATE prism_warnings)

if(EMSCRIPTEN)
  add_executable(prism_triangle main_web.cpp)
  target_link_libraries(prism_triangle PRIVATE prism_triangle_scene prism_kernel prism_warnings)
  prism_web_check_app(prism_triangle createPrismTriangle)
else()
  add_executable(prism_triangle main_native.cpp)
  target_link_libraries(prism_triangle PRIVATE prism_triangle_scene prism_warnings)
  if(PRISM_BUILD_TESTS)
    # GPU 테스트: 장치가 없으면(종료 코드 2) 건너뛴 것으로 친다.
    add_test(NAME gpu.triangle.vulkan COMMAND prism_triangle ${CMAKE_CURRENT_BINARY_DIR}/triangle.png)
    # lavapipe(llvmpipe)는 드라이버 스레드 메모리를 남긴 채 내려가서 LSan이 이름 없는 모듈의 누수로 잡는다.
    # GPU 테스트에서만 누수 검사를 끈다. 엔진 쪽 Vulkan 객체를 안 지운 건 검증 레이어가 오류로 센다.
    set_tests_properties(gpu.triangle.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
    if(APPLE)
      add_test(NAME gpu.triangle.metal COMMAND prism_triangle ${CMAKE_CURRENT_BINARY_DIR}/triangle_metal.png)
      set_tests_properties(gpu.triangle.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
        ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
    endif()
  endif()
endif()
