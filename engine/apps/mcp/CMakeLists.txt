# MCP 서버 (화면 없이, --render면 창 없이 Vulkan으로 3D 뷰를 그린다). 웹(WASM)에서는 TS MCP 다리가 같은 명령을 부르므로 만들지 않는다.
if(NOT EMSCRIPTEN)
  add_executable(prism_mcp main.cpp)
  target_link_libraries(prism_mcp PRIVATE prism_viewer_core prism_editor prism_template ${PRISM_ENGINE_PLUGINS} prism_warnings)
  target_compile_definitions(prism_mcp PRIVATE PRISM_TEMPLATE_DIR="${PROJECT_SOURCE_DIR}/engine/plugins/_template")
  prism_link_plugins(prism_mcp prism_template ${PRISM_ENGINE_PLUGINS})
endif()

# prism_mcp --render를 AI처럼 stdio로 몰아 화면 그림이 MCP image로 오는지 본다 (Vulkan 장치가 없으면 건너뜀)
if(NOT EMSCRIPTEN AND PRISM_BUILD_TESTS)
  find_program(PRISM_NODE node)
  if(PRISM_NODE)
    add_test(NAME gpu.mcp.render COMMAND ${PRISM_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/render_check.mjs
             $<TARGET_FILE:prism_mcp> ${CMAKE_CURRENT_BINARY_DIR}/mcp_render.png)
    set_tests_properties(gpu.mcp.render PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu TIMEOUT 300)
  endif()
endif()
