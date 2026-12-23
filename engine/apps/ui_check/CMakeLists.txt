# UI 그리개 검사: ImGui 창을 RHI로 그려 섞기·잘라내기·텍스처가 두 백엔드에서 같은지 본다.
add_library(prism_ui_check_scene STATIC ui_check.cpp)
target_include_directories(prism_ui_check_scene PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_ui_check_scene PUBLIC prism_ui prism_app_common PRIVATE prism_warnings)

if(EMSCRIPTEN)
  add_executable(prism_ui_check main_web.cpp)
  target_link_libraries(prism_ui_check PRIVATE prism_ui_check_scene prism_kernel prism_warnings)
  prism_web_check_app(prism_ui_check createPrismUiCheck)
else()
  add_executable(prism_ui_check main_native.cpp)
  target_link_libraries(prism_ui_check PRIVATE prism_ui_check_scene prism_warnings)
  if(PRISM_BUILD_TESTS)
    add_test(NAME gpu.ui.vulkan COMMAND prism_ui_check ${CMAKE_CURRENT_BINARY_DIR}/ui.png)
    set_tests_properties(gpu.ui.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
    if(APPLE)
      add_test(NAME gpu.ui.metal COMMAND prism_ui_check ${CMAKE_CURRENT_BINARY_DIR}/ui_metal.png)
      set_tests_properties(gpu.ui.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
        ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
    endif()
  endif()
endif()
