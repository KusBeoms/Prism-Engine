# 6단계: 빌드한 앱 런타임 시험판 (prism_app). C++ 엔진이 3D를 그리고, 그 위에 투명한 운영체제 웹뷰가 2D 화면을 겹친다.
# UiBridge(페이지 ↔ 엔진 메시지 규칙)는 운영체제와 상관없어 늘 빌드하고 시험한다.
add_library(prism_app_bridge STATIC ui_bridge.cpp)
target_include_directories(prism_app_bridge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_app_bridge PRIVATE prism_city prism_warnings)

if(PRISM_BUILD_TESTS)
  add_executable(prism_app_bridge_tests ${PROJECT_SOURCE_DIR}/engine/tests/main.cpp ui_bridge_test.cpp)
  target_include_directories(prism_app_bridge_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/tests)
  target_link_libraries(prism_app_bridge_tests PRIVATE prism_app_bridge prism_city prism_warnings)
  add_test(NAME prism_app_bridge_tests COMMAND prism_app_bridge_tests)
endif()

if(EMSCRIPTEN)
  return()
endif()
if(NOT TARGET SDL3::SDL3)
  find_package(SDL3 CONFIG QUIET)  # viewer에서 찾은 것은 그 폴더 안에서만 보인다(받아 빌드한 것은 어디서나 보인다)
endif()
if(NOT TARGET SDL3::SDL3)
  message(STATUS "SDL3가 없어 prism_app(창)을 건너뜀")
  return()
endif()

add_executable(prism_app main_native.cpp)
if(APPLE)
  # 맥: WKWebView 겹치기 (Objective-C++, ARC). Cocoa 헤더가 -Wpedantic 등에 걸리지 않게 prism_warnings는 빼고 -Wall만
  enable_language(OBJCXX)
  add_library(prism_app_webview STATIC webview_overlay_mac.mm)
  target_link_libraries(prism_app_webview PUBLIC prism_app_bridge PRIVATE SDL3::SDL3 "-framework Cocoa" "-framework WebKit")
  target_compile_options(prism_app_webview PRIVATE -fobjc-arc -Wall $<$<BOOL:${PRISM_WARNINGS_AS_ERRORS}>:-Werror>)
else()
  add_library(prism_app_webview STATIC webview_overlay_none.cpp)
  target_link_libraries(prism_app_webview PUBLIC prism_app_bridge PRIVATE prism_warnings)
endif()
target_link_libraries(prism_app PRIVATE prism_app_webview prism_viewer_core SDL3::SDL3 Vulkan::Vulkan ${PRISM_ENGINE_PLUGINS} prism_warnings)
prism_link_plugins(prism_app ${PRISM_ENGINE_PLUGINS})
set_source_files_properties(main_native.cpp PROPERTIES COMPILE_OPTIONS
  $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wno-missing-field-initializers>)
# 2D 화면 파일을 실행 파일 옆 ui/에 둔다 (앱이 기본으로 읽는 자리)
add_custom_command(TARGET prism_app POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/ui $<TARGET_FILE_DIR:prism_app>/ui)
if(PRISM_BUILD_TESTS)
  # 맥에서는 웹뷰가 떠서 페이지가 엔진에 말을 거는지까지 본다. 다른 곳은 3D만 본다.
  add_test(NAME gpu.app.window COMMAND prism_app --frames 30 --expect-ui)
  set_tests_properties(gpu.app.window PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu
    ENVIRONMENT "MTL_DEBUG_LAYER=1;ASAN_OPTIONS=detect_leaks=0")
endif()
