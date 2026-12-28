# C1-4 뷰어: 창(네이티브, SDL3)과 캔버스(웹)에 같은 도시를 그린다.
# 둘 다 같은 C++ 명령(viewer.camera.*, viewer.stats)을 커널에 등록한다. TS 에디터와 MCP는 그 명령을 부른다.
# editor_view: 에디터 화면(ImGui 패널)을 도시 위에 겹쳐 그린다. 창과 캔버스가 같이 쓴다.
add_library(prism_viewer_core STATIC viewer_commands.cpp editor_view.cpp node_renderer.cpp node_batches.cpp node_blend.cpp node_outline.cpp texture_cache.cpp)
target_include_directories(prism_viewer_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_viewer_core PUBLIC prism_scene_check prism_kernel prism_editor prism_ui PRIVATE prism_city prism_image prism_warnings)

if(EMSCRIPTEN)
  # 웹 뷰어: 캔버스에 그리고, 명령 C API를 JS에 내보낸다(editor/native-bridge.ts가 쓴다).
  add_executable(prism_viewer main_web.cpp)
  target_link_libraries(prism_viewer PRIVATE prism_viewer_core ${PRISM_ENGINE_PLUGINS} prism_warnings)
  prism_link_plugins(prism_viewer ${PRISM_ENGINE_PLUGINS})
  prism_web_check_app(prism_viewer createPrismViewer
    PAGE ${CMAKE_CURRENT_SOURCE_DIR}/web/index.html.in
    EXPORTS _prism_command_call _prism_command_call_as _prism_changes _prism_command_list _prism_string_free _prism_storage_ready _prism_drop_file _prism_file_picked _prism_audio_mix _prism_audio_ready _malloc _free
    RUNTIME stringToNewUTF8)
  target_link_options(prism_viewer PRIVATE -lidbfs.js)  # 설정·자동 저장을 IndexedDB에 남긴다
  # 에디터 화면의 한글 글꼴을 wasm 옆 데이터로 넣는다(/fonts/ui.ttf). 브라우저에서는 운영체제 글꼴을 못 읽는다.
  # 글꼴 없이 빌드하면 3D 뷰의 한글이 "??"로 보이므로, 깔린 나눔고딕이 없으면 고정한 판(OFL)을 받는다.
  set(PRISM_WEB_FONT "" CACHE FILEPATH "웹 에디터 화면 글꼴(한글이 있는 .ttf/.ttc). 비우면 나눔고딕을 찾거나 받는다")
  if(NOT PRISM_WEB_FONT)
    foreach(candidate
        /usr/share/fonts/truetype/nanum/NanumGothic.ttf               # apt install fonts-nanum (OFL)
        /opt/homebrew/share/fonts/NanumGothic.ttf
        "$ENV{HOME}/Library/Fonts/NanumGothic.ttf"
        /Library/Fonts/NanumGothic.ttf)
      if(EXISTS "${candidate}")
        set(PRISM_WEB_FONT "${candidate}")
        break()
      endif()
    endforeach()
  endif()
  if(NOT PRISM_WEB_FONT)
    set(font_file ${CMAKE_BINARY_DIR}/fonts/NanumGothic-Regular.ttf)
    set(font_sha 76f45ef4a6bcff344c837c95a7dcc26e017e38b5846d5ae0cdcb5b86be2e2d31)
    set(font_have "")
    if(EXISTS ${font_file})
      file(SHA256 ${font_file} font_have)
    endif()
    if(NOT font_have STREQUAL font_sha)
      file(DOWNLOAD
        https://raw.githubusercontent.com/google/fonts/16680f8688ffcd467d2eb2146a9ce0343404581d/ofl/nanumgothic/NanumGothic-Regular.ttf
        ${font_file} STATUS font_status TLS_VERIFY ON)
      file(SHA256 ${font_file} font_have)
    endif()
    if(NOT font_have STREQUAL font_sha)
      message(FATAL_ERROR "웹 에디터 한글 글꼴(나눔고딕)을 받지 못했습니다(${font_status}). -DPRISM_WEB_FONT=<한글이 있는 글꼴 경로>로 직접 고르세요")
    endif()
    set(PRISM_WEB_FONT ${font_file})
  endif()
  message(STATUS "웹 에디터 글꼴: ${PRISM_WEB_FONT}")
  target_link_options(prism_viewer PRIVATE "SHELL:--embed-file \"${PRISM_WEB_FONT}@/fonts/ui.ttf\"")
  return()
endif()

if(PRISM_BUILD_TESTS)
  add_executable(prism_viewer_command_tests ${PROJECT_SOURCE_DIR}/engine/tests/main.cpp viewer_commands_test.cpp)
  target_include_directories(prism_viewer_command_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/tests)
  target_link_libraries(prism_viewer_command_tests PRIVATE prism_viewer_core prism_city prism_warnings)
  prism_link_plugins(prism_viewer_command_tests)
  add_test(NAME prism_viewer_command_tests COMMAND prism_viewer_command_tests)
endif()

# 공개 API 정의 찍기 (docs/api/, TS 타입의 원본). tools/gen-api.mjs가 부른다.
add_executable(prism_api_dump api_dump.cpp)
target_link_libraries(prism_api_dump PRIVATE prism_viewer_core ${PRISM_ENGINE_PLUGINS} prism_warnings)
prism_link_plugins(prism_api_dump ${PRISM_ENGINE_PLUGINS})

# 창 없이 도시와 에디터 화면을 겹쳐 그리는 검사. SDL3 없이도 늘 빌드한다.
add_executable(prism_editor_check editor_check.cpp)
target_link_libraries(prism_editor_check PRIVATE prism_viewer_core ${PRISM_ENGINE_PLUGINS} prism_warnings)
prism_link_plugins(prism_editor_check ${PRISM_ENGINE_PLUGINS})
if(PRISM_BUILD_TESTS)
  add_test(NAME gpu.editor.vulkan COMMAND prism_editor_check ${CMAKE_CURRENT_BINARY_DIR}/editor.png)
  set_tests_properties(gpu.editor.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
  if(APPLE)
    add_test(NAME gpu.editor.metal COMMAND prism_editor_check ${CMAKE_CURRENT_BINARY_DIR}/editor_metal.png)
    set_tests_properties(gpu.editor.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
  endif()
endif()

# 재질 그림 검사(C2 기능 7·8·199–202): 그림 재질을 입힌 상자를 그려 두 색이 보이는지, BC 압축·밉을 올려도 검증 오류가 없는지.
add_executable(prism_material_check material_check.cpp)
target_link_libraries(prism_material_check PRIVATE prism_viewer_core prism_image prism_warnings)
prism_link_plugins(prism_material_check)
if(PRISM_BUILD_TESTS)
  add_test(NAME gpu.material.vulkan COMMAND prism_material_check ${CMAKE_CURRENT_BINARY_DIR}/material.png)
  set_tests_properties(gpu.material.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
  if(APPLE)
    add_test(NAME gpu.material.metal COMMAND prism_material_check ${CMAKE_CURRENT_BINARY_DIR}/material_metal.png)
    set_tests_properties(gpu.material.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
  endif()
endif()

# 반투명 검사: 겹친 차례·불투명도·그림자·안개·물·유리를 세 그리기 방식에서 잰다.
add_executable(prism_blend_check blend_check.cpp)
target_link_libraries(prism_blend_check PRIVATE prism_viewer_core prism_image prism_warnings)
prism_link_plugins(prism_blend_check)
if(PRISM_BUILD_TESTS)
  add_test(NAME gpu.blend.vulkan COMMAND prism_blend_check ${CMAKE_CURRENT_BINARY_DIR}/blend)
  set_tests_properties(gpu.blend.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
  if(APPLE)
    add_test(NAME gpu.blend.metal COMMAND prism_blend_check ${CMAKE_CURRENT_BINARY_DIR}/blend_metal)
    set_tests_properties(gpu.blend.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
  endif()
endif()

# 자동 묶기 검사: 묶어 그린 그림과 노드마다 그린 그림이 같은지, 고치기·되돌리기 뒤에도 같은지.
add_executable(prism_batch_check batch_check.cpp)
target_link_libraries(prism_batch_check PRIVATE prism_viewer_core prism_image prism_warnings)
prism_link_plugins(prism_batch_check)
if(PRISM_BUILD_TESTS)
  add_test(NAME gpu.batch.vulkan COMMAND prism_batch_check ${CMAKE_CURRENT_BINARY_DIR}/batch)
  set_tests_properties(gpu.batch.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
  if(APPLE)
    add_test(NAME gpu.batch.metal COMMAND prism_batch_check ${CMAKE_CURRENT_BINARY_DIR}/batch_metal)
    set_tests_properties(gpu.batch.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
  endif()
endif()

# 선택 테두리 검사: 고른 부품의 보이는 둘레에만 선이 있는지, 가림·그리기 방식·묶어 그리기에도 같은지.
add_executable(prism_outline_check outline_check.cpp)
target_link_libraries(prism_outline_check PRIVATE prism_viewer_core prism_image prism_warnings)
prism_link_plugins(prism_outline_check)
if(PRISM_BUILD_TESTS)
  add_test(NAME gpu.outline.vulkan COMMAND prism_outline_check ${CMAKE_CURRENT_BINARY_DIR}/outline)
  set_tests_properties(gpu.outline.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
  if(APPLE)
    add_test(NAME gpu.outline.metal COMMAND prism_outline_check ${CMAKE_CURRENT_BINARY_DIR}/outline_metal)
    set_tests_properties(gpu.outline.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
  endif()
endif()

# 패스 검사: 합친 장면 패스와 나눈 셰이더(래스터 판, fs_opaque)가 원래와 같은 그림을 내는지, 복사가 줄었는지.
add_executable(prism_pass_check pass_check.cpp)
target_link_libraries(prism_pass_check PRIVATE prism_viewer_core prism_image prism_warnings)
prism_link_plugins(prism_pass_check)
if(PRISM_BUILD_TESTS)
  add_test(NAME gpu.passes.vulkan COMMAND prism_pass_check ${CMAKE_CURRENT_BINARY_DIR}/passes)
  set_tests_properties(gpu.passes.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
  if(APPLE)
    add_test(NAME gpu.passes.metal COMMAND prism_pass_check ${CMAKE_CURRENT_BINARY_DIR}/passes_metal)
    set_tests_properties(gpu.passes.metal PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
      ENVIRONMENT "PRISM_GPU=metal;MTL_DEBUG_LAYER=1")
  endif()
endif()

# 창 없이 명령 대본(씬 열기·가져오기·설정·카메라·화면 저장)을 돌리는 도구 (실사 장면 사진, docs/guide/showcase.md).
add_executable(prism_render render_main.cpp)
target_link_libraries(prism_render PRIVATE prism_viewer_core ${PRISM_ENGINE_PLUGINS} prism_warnings)
prism_link_plugins(prism_render ${PRISM_ENGINE_PLUGINS})

if(PRISM_SHIP)
  set(PRISM_FETCH_SDL3 ON)  # 받은 컴퓨터에 SDL이 없으므로 정적으로 넣는다
endif()

if(NOT PRISM_SHIP)
# 창 없는 표시 검사(VK_EXT_headless_surface). SDL3 없이도 늘 빌드한다.
add_executable(prism_present_check present_check.cpp)
target_link_libraries(prism_present_check PRIVATE prism_scene_check Vulkan::Vulkan prism_warnings)
set_source_files_properties(present_check.cpp PROPERTIES COMPILE_OPTIONS
  $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wno-missing-field-initializers>)
if(PRISM_BUILD_TESTS)
  add_test(NAME gpu.present.vulkan COMMAND prism_present_check)
  set_tests_properties(gpu.present.vulkan PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "PRISM_GPU=vulkan;ASAN_OPTIONS=detect_leaks=0")
endif()

endif()

# SDL3: 설치된 것을 먼저 찾고(brew install sdl3, vcpkg 등), PRISM_FETCH_SDL3=ON이면 소스를 받아 함께 빌드한다.
option(PRISM_FETCH_SDL3 "SDL3가 없으면 소스를 받아 빌드한다 (CI용)" OFF)
if(NOT PRISM_SHIP)
  find_package(SDL3 CONFIG QUIET)
endif()
if(NOT SDL3_FOUND AND PRISM_FETCH_SDL3)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_AUDIO ON CACHE BOOL "" FORCE)  # 소리 (343·344)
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

if(PRISM_SHIP)
  return()
endif()

add_executable(prism_viewer main_native.cpp)
target_link_libraries(prism_viewer PRIVATE prism_viewer_core SDL3::SDL3 Vulkan::Vulkan ${PRISM_ENGINE_PLUGINS} prism_warnings)
prism_link_plugins(prism_viewer ${PRISM_ENGINE_PLUGINS})
set_source_files_properties(main_native.cpp PROPERTIES COMPILE_OPTIONS
  $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wno-missing-field-initializers>)
if(PRISM_BUILD_TESTS)
  # 창을 띄울 수 없는 곳(헤드리스 CI)은 SDL_VIDEO_DRIVER=offscreen으로 돌린다.
  add_test(NAME gpu.viewer.window COMMAND prism_viewer --frames 30 --png ${CMAKE_CURRENT_BINARY_DIR}/viewer.png)
  set_tests_properties(gpu.viewer.window PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "MTL_DEBUG_LAYER=1;ASAN_OPTIONS=detect_leaks=0")
endif()
