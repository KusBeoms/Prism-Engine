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

