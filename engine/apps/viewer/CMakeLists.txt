# C1-4 뷰어: 창(네이티브, SDL3)과 캔버스(웹)에 같은 도시를 그린다.
# 둘 다 같은 C++ 명령(viewer.camera.*, viewer.stats)을 커널에 등록한다. TS 에디터와 MCP는 그 명령을 부른다.
add_library(prism_viewer_core STATIC viewer_commands.cpp)
target_include_directories(prism_viewer_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_viewer_core PUBLIC prism_scene_check prism_kernel prism_editor PRIVATE prism_city prism_warnings)

if(EMSCRIPTEN)
  # 웹 뷰어: 캔버스에 그리고, 명령 C API를 JS에 내보낸다(editor/native-bridge.ts가 쓴다).
  add_executable(prism_viewer main_web.cpp)
  target_link_libraries(prism_viewer PRIVATE prism_viewer_core prism_warnings)
  prism_link_plugins(prism_viewer)
  prism_web_check_app(prism_viewer createPrismViewer
    PAGE ${CMAKE_CURRENT_SOURCE_DIR}/web/index.html.in
    EXPORTS _prism_command_call _prism_command_call_as _prism_command_list _prism_string_free _malloc _free
    RUNTIME stringToNewUTF8)
  return()
endif()

if(PRISM_BUILD_TESTS)
  add_executable(prism_viewer_command_tests ${PROJECT_SOURCE_DIR}/engine/tests/main.cpp viewer_commands_test.cpp)
  target_include_directories(prism_viewer_command_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/tests)
  target_link_libraries(prism_viewer_command_tests PRIVATE prism_viewer_core prism_city prism_warnings)
  prism_link_plugins(prism_viewer_command_tests)
  add_test(NAME prism_viewer_command_tests COMMAND prism_viewer_command_tests)
endif()

# 창 없는 표시 검사(VK_EXT_headless_surface). SDL3 없이도 늘 빌드한다.
add_executable(prism_present_check present_check.cpp)
target_link_libraries(prism_present_check PRIVATE prism_scene_check Vulkan::Vulkan prism_warnings)
set_source_files_properties(present_check.cpp PROPERTIES COMPILE_OPTIONS
  $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wno-missing-field-initializers>)
if(PRISM_BUILD_TESTS)
  add_test(NAME gpu.present.vulkan COMMAND prism_present_check)
  set_tests_properties(gpu.present.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endif()

# SDL3: 설치된 것을 먼저 찾고(brew install sdl3, vcpkg 등), PRISM_FETCH_SDL3=ON이면 소스를 받아 함께 빌드한다.
option(PRISM_FETCH_SDL3 "SDL3가 없으면 소스를 받아 빌드한다 (CI용)" OFF)
find_package(SDL3 CONFIG QUIET)
if(NOT SDL3_FOUND AND PRISM_FETCH_SDL3)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.2.26/SDL3-3.2.26.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  FetchContent_MakeAvailable(SDL3)
  set(SDL3_FOUND ON)
endif()
if(NOT SDL3_FOUND)
  message(STATUS "SDL3가 없어 prism_viewer(창)를 건너뜀. 설치: brew install sdl3 / apt 3.2+ / -DPRISM_FETCH_SDL3=ON")
  return()
endif()

add_executable(prism_viewer main_native.cpp)
target_link_libraries(prism_viewer PRIVATE prism_viewer_core SDL3::SDL3 Vulkan::Vulkan prism_warnings)
prism_link_plugins(prism_viewer)
set_source_files_properties(main_native.cpp PROPERTIES COMPILE_OPTIONS
  $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wno-missing-field-initializers>)
if(PRISM_BUILD_TESTS)
  # 창을 띄울 수 없는 곳(헤드리스 CI)은 SDL_VIDEO_DRIVER=offscreen으로 돌린다.
  add_test(NAME gpu.viewer.window COMMAND prism_viewer --frames 30 --png ${CMAKE_CURRENT_BINARY_DIR}/viewer.png)
  set_tests_properties(gpu.viewer.window PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endif()
