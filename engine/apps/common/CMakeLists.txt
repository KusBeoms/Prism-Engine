# 검사 앱들이 같이 쓰는 그림 도구
add_library(prism_app_common STATIC image.cpp)
target_include_directories(prism_app_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_app_common PRIVATE prism_warnings)

set(PRISM_WEB_CHECK_PAGE ${CMAKE_CURRENT_SOURCE_DIR}/web/index.html.in CACHE INTERNAL "")

# prism_web_check_app(<target> <factory>)
#   웹 검사 앱의 링크 옵션과 index.html을 만든다. 앱은 prism_check_result()로 JSON 결과를 내고
#   그림을 MEMFS의 /out.png에 쓴다. engine/tests/web/run_web_check.mjs가 헤드리스 Chrome으로 연다.
function(prism_web_check_app target factory)
  target_link_options(${target} PRIVATE
    -sMODULARIZE=1 -sEXPORT_NAME=${factory} -sENVIRONMENT=web -sALLOW_MEMORY_GROWTH=1
    -sEXPORTED_FUNCTIONS=_main,_prism_check_result -sEXPORTED_RUNTIME_METHODS=UTF8ToString,FS)
  set(PRISM_APP_SCRIPT ${target}.js)
  set(PRISM_APP_FACTORY ${factory})
  configure_file(${PRISM_WEB_CHECK_PAGE} ${CMAKE_CURRENT_BINARY_DIR}/index.html @ONLY)
endfunction()
