# 도시 표본 원본(JSON)을 헤더로 굳힌다. 웹 빌드에는 파일 시스템이 없어서 바이너리에 담는다.
set(PRISM_CITY_SAMPLE_HPP ${CMAKE_CURRENT_BINARY_DIR}/generated/city_sample_json.hpp)
add_custom_command(OUTPUT ${PRISM_CITY_SAMPLE_HPP}
  COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/city_sample.json -DOUT=${PRISM_CITY_SAMPLE_HPP}
          -DNAME=kCitySampleJson -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_json.cmake
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/city_sample.json ${CMAKE_CURRENT_SOURCE_DIR}/embed_json.cmake
  COMMENT "도시 표본 JSON을 헤더로")

# 달 앞면 그림 (NASA LRO, tools/moon/build_moon_map.py). 웹 빌드에도 파일 없이 들어가게 바이트로 굳힌다.
set(PRISM_MOON_HPP ${CMAKE_CURRENT_BINARY_DIR}/generated/moon_near_png.hpp)
add_custom_command(OUTPUT ${PRISM_MOON_HPP}
  COMMAND ${CMAKE_COMMAND} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/moon_near.png -DOUT=${PRISM_MOON_HPP}
          -DNAME=kMoonNearPng -P ${CMAKE_CURRENT_SOURCE_DIR}/embed_bytes.cmake
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/moon_near.png ${CMAKE_CURRENT_SOURCE_DIR}/embed_bytes.cmake
  COMMENT "달 그림을 헤더로")

add_library(prism_scene_check STATIC scene.cpp city_view.cpp city_renderer.cpp frame.cpp furnace.cpp particles.cpp water.cpp night_sky.cpp fx.cpp clouds.cpp precip.cpp lightning.cpp rt_accel.cpp outline.cpp ${PRISM_CITY_SAMPLE_HPP} ${PRISM_MOON_HPP})
target_include_directories(prism_scene_check PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(prism_scene_check PUBLIC prism_gpu prism_shaders prism_app_common prism_kit prism_gfx PRIVATE prism_city prism_image prism_warnings)

if(EMSCRIPTEN)
  add_executable(prism_scene main_web.cpp)
  target_link_libraries(prism_scene PRIVATE prism_scene_check prism_kernel prism_warnings)
  prism_web_check_app(prism_scene createPrismScene)
else()
  add_executable(prism_scene main_native.cpp)
  target_link_libraries(prism_scene PRIVATE prism_scene_check prism_warnings)
  if(PRISM_BUILD_TESTS)
    add_test(NAME gpu.scene.vulkan COMMAND prism_scene ${CMAKE_CURRENT_BINARY_DIR}/scene.png
      ${CMAKE_CURRENT_BINARY_DIR}/ground.png ${CMAKE_CURRENT_BINARY_DIR}/city.png ${CMAKE_CURRENT_BINARY_DIR}/furnace.png)
    set_tests_properties(gpu.scene.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
    if(APPLE)
      add_test(NAME gpu.scene.metal COMMAND prism_scene ${CMAKE_CURRENT_BINARY_DIR}/scene_metal.png
      ${CMAKE_CURRENT_BINARY_DIR}/ground_metal.png ${CMAKE_CURRENT_BINARY_DIR}/city_metal.png ${CMAKE_CURRENT_BINARY_DIR}/furnace_metal.png)
      set_tests_properties(gpu.scene.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
        ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
    endif()
  endif()
endif()
