# 화면 없는 MCP 서버. 웹(WASM)에서는 TS MCP 다리가 같은 명령을 부르므로 만들지 않는다.
if(NOT EMSCRIPTEN)
  add_executable(prism_mcp main.cpp)
  target_link_libraries(prism_mcp PRIVATE prism_editor prism_template ${PRISM_ENGINE_PLUGINS} prism_warnings)
  target_compile_definitions(prism_mcp PRIVATE PRISM_TEMPLATE_DIR="${PROJECT_SOURCE_DIR}/engine/plugins/_template")
  prism_link_plugins(prism_mcp prism_template ${PRISM_ENGINE_PLUGINS})
endif()
