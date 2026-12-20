# 2D 화면(ui) 플러그인. 대상 이름은 prism_plugin_ui(prism_ui는 ImGui 화면 라이브러리). 엔진 앱(뷰어·MCP·API 덤프·빌드 앱)에 기본으로 붙는다(engine/CMakeLists의 PRISM_ENGINE_PLUGINS).
# SHARED(다시 불러오기용 모듈)는 두지 않는다: 정적 prism_city(JSON)가 PIC가 아니라 공유 모듈에 못 넣는다
prism_add_plugin(prism_plugin_ui ID prism_plugin_ui SOURCES ui.cpp LINK prism_city)
if(PRISM_BUILD_TESTS)
  add_executable(prism_ui_tests ${PROJECT_SOURCE_DIR}/engine/tests/main.cpp ui_test.cpp)
  target_include_directories(prism_ui_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/tests)
  target_link_libraries(prism_ui_tests PRIVATE prism_editor prism_plugin_ui prism_warnings)
  prism_link_plugins(prism_ui_tests prism_plugin_ui)
  if(EMSCRIPTEN)
    add_test(NAME prism_ui_tests COMMAND node $<TARGET_FILE:prism_ui_tests>)
  else()
    add_test(NAME prism_ui_tests COMMAND prism_ui_tests)
  endif()
endif()
