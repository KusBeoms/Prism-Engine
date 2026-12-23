# 네이티브 에디터 호스트 (에디터 재구성 계획서 4단계). Electron 에디터가 띄워 Vulkan으로 3D 뷰를 그린다.
# 말(host_protocol)은 GPU와 상관없어 모든 판에서 빌드하고 테스트한다. 실행 파일은 네이티브만.
add_library(prism_host_protocol STATIC host_protocol.cpp)
target_include_directories(prism_host_protocol PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_host_protocol PUBLIC prism_city PRIVATE prism_warnings)

if(PRISM_BUILD_TESTS)
  add_executable(prism_host_tests ${PROJECT_SOURCE_DIR}/engine/tests/main.cpp host_protocol_test.cpp)
  target_include_directories(prism_host_tests PRIVATE ${PROJECT_SOURCE_DIR}/engine/tests)
  target_link_libraries(prism_host_tests PRIVATE prism_host_protocol prism_warnings)
  if(EMSCRIPTEN)
    target_link_options(prism_host_tests PRIVATE -sNODERAWFS=1)
    add_test(NAME prism_host_tests COMMAND node $<TARGET_FILE:prism_host_tests>)
  else()
    add_test(NAME prism_host_tests COMMAND prism_host_tests)
  endif()
endif()

if(NOT EMSCRIPTEN)
  add_executable(prism_editor_host main.cpp)
  target_link_libraries(prism_editor_host PRIVATE prism_viewer_core prism_host_protocol ${PRISM_ENGINE_PLUGINS} prism_warnings)
  prism_link_plugins(prism_editor_host ${PRISM_ENGINE_PLUGINS})
  if(PRISM_BUILD_TESTS)
    find_program(PRISM_NODE node)
    if(PRISM_NODE)
      # 명령만(장치 없이): 웹 판과 같은 명령 목록·되돌리기·변경 묶음
      add_test(NAME prism_editor_host.commands COMMAND ${PRISM_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/host_check.mjs
               $<TARGET_FILE:prism_editor_host> --no-gpu)
      if(NOT WIN32)
        # 에디터가 쓰는 관(FIFO)으로도: 짧은 요청에 바로 답하는지
        add_test(NAME prism_editor_host.fifo COMMAND ${PRISM_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/host_check.mjs
                 $<TARGET_FILE:prism_editor_host> --fifo)
      endif()
      # 그림: Vulkan 장치가 없으면 건너뛴다
      add_test(NAME gpu.editor_host.frame COMMAND ${PRISM_NODE} ${CMAKE_CURRENT_SOURCE_DIR}/host_check.mjs
               $<TARGET_FILE:prism_editor_host> --frame ${CMAKE_CURRENT_BINARY_DIR}/host_frame.bin)
      set_tests_properties(gpu.editor_host.frame PROPERTIES SKIP_RETURN_CODE 2 LABELS gpu TIMEOUT 300
        ENVIRONMENT "MTL_DEBUG_LAYER=1;ASAN_OPTIONS=detect_leaks=0")
    endif()
  endif()
endif()
