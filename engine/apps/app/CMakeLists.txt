# 게임 플레이어 (prism_app): 에디터에서 내보낸 게임을 켠다. C++ 엔진이 3D를 그리고, 그 위에 투명한 운영체제 웹뷰가 2D 화면을 겹친다.
# UiBridge(페이지 ↔ 엔진 메시지 규칙)와 게임 폴더 찾기는 운영체제와 상관없어 늘 빌드하고 시험한다.
add_library(prism_app_bridge STATIC ui_bridge.cpp game_files.cpp)
target_include_directories(prism_app_bridge PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_app_bridge PRIVATE prism_city prism_warnings)

if(PRISM_BUILD_TESTS)
  add_executable(prism_app_bridge_tests ${PROJECT_SOURCE_DIR}/engine/tests/main.cpp ui_bridge_test.cpp game_files_test.cpp)
  target_include_directories(prism_app_bridge_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/tests)
  target_link_libraries(prism_app_bridge_tests PRIVATE prism_app_bridge prism_city prism_warnings)
  add_test(NAME prism_app_bridge_tests COMMAND prism_app_bridge_tests)
endif()

if(EMSCRIPTEN OR PRISM_HOST)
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
set_target_properties(prism_app PROPERTIES WIN32_EXECUTABLE ON)  # 윈도우: 콘솔 창 없이
if(APPLE)
  # 맥: WKWebView 겹치기 (Objective-C++, ARC). Cocoa 헤더가 -Wpedantic 등에 걸리지 않게 prism_warnings는 빼고 -Wall만
  enable_language(OBJCXX)
  add_library(prism_app_webview STATIC webview_overlay_mac.mm)
  target_link_libraries(prism_app_webview PUBLIC prism_app_bridge PRIVATE SDL3::SDL3 "-framework Cocoa" "-framework WebKit")
  target_compile_options(prism_app_webview PRIVATE -fobjc-arc -Wall $<$<BOOL:${PRISM_WARNINGS_AS_ERRORS}>:-Werror>)
elseif(WIN32)
  # 윈도우: WebView2 (SDK는 BSD 3조항). 로더는 정적으로 넣어 DLL을 따로 싣지 않는다. 런타임은 윈도우에 있는 것을 쓴다
  include(FetchContent)
  FetchContent_Declare(prism_webview2
    URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4402.50/microsoft.web.webview2.1.0.4402.50.nupkg
    URL_HASH SHA256=ce932a5fc2e49a050839434eec3d31f8ff0b7cb8e2ffcc79cb541b256f4b1f2b
    DOWNLOAD_NAME webview2.zip)
  FetchContent_MakeAvailable(prism_webview2)
  add_library(prism_app_webview STATIC webview_overlay_win.cpp)
  target_include_directories(prism_app_webview SYSTEM PRIVATE ${prism_webview2_SOURCE_DIR}/build/native/include)
  target_link_libraries(prism_app_webview PUBLIC prism_app_bridge PRIVATE SDL3::SDL3 prism_warnings
    ${prism_webview2_SOURCE_DIR}/build/native/x64/WebView2LoaderStatic.lib dcomp comctl32 ole32 user32 version advapi32 shlwapi)
  target_sources(prism_app PRIVATE app.rc app.manifest)
else()
  add_library(prism_app_webview STATIC webview_overlay_load.cpp)
  target_link_libraries(prism_app_webview PUBLIC prism_app_bridge PRIVATE SDL3::SDL3 prism_warnings ${CMAKE_DL_LIBS})
  # 리눅스: 2D 화면은 따로 연다 (WebKitGTK가 없는 컴퓨터에서도 플레이어는 켜진다)
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(PRISM_WEBKIT IMPORTED_TARGET webkit2gtk-4.1 gtk+-3.0 x11)
  endif()
  if(PRISM_WEBKIT_FOUND)
    add_library(prism_webview MODULE webview_overlay_linux.cpp ui_bridge.cpp ${PROJECT_SOURCE_DIR}/engine/src/city/json.cpp)
    # SDL은 플레이어 안의 것을 쓴다 (창 손잡이를 주고받으므로 둘이면 안 된다)
    target_include_directories(prism_webview PRIVATE ${PROJECT_SOURCE_DIR}/engine/include $<TARGET_PROPERTY:SDL3::SDL3,INTERFACE_INCLUDE_DIRECTORIES>)
    target_link_libraries(prism_webview PRIVATE PkgConfig::PRISM_WEBKIT)
    set_target_properties(prism_webview PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden LIBRARY_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
    set_target_properties(prism_app PROPERTIES ENABLE_EXPORTS ON)
    add_dependencies(prism_app prism_webview)
  elseif(PRISM_PLAYER)
    message(FATAL_ERROR "게임 플레이어에는 2D 화면이 필요합니다: sudo apt install libwebkit2gtk-4.1-dev")
  else()
    message(STATUS "WebKitGTK가 없어 prism_app의 2D 화면을 건너뜀. 설치: apt install libwebkit2gtk-4.1-dev")
  endif()
endif()
target_link_libraries(prism_app PRIVATE prism_app_webview prism_viewer_core prism_image SDL3::SDL3 ${PRISM_ENGINE_PLUGINS} prism_warnings)
if(PRISM_VULKAN)
  target_link_libraries(prism_app PRIVATE Vulkan::Vulkan)
endif()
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
