# 검사 앱들이 같이 쓰는 그림 도구
add_library(prism_app_common STATIC image.cpp)
target_include_directories(prism_app_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(prism_app_common PRIVATE prism_warnings)

set(PRISM_WEB_CHECK_PAGE ${CMAKE_CURRENT_SOURCE_DIR}/web/index.html.in CACHE INTERNAL "")

# prism_web_check_app(<target> <factory> [PAGE <html.in>] [EXPORTS <c 함수>...] [RUNTIME <런타임 함수>...])
#   웹 검사 앱의 링크 옵션과 index.html을 만든다. 앱은 prism_check_result()로 JSON 결과를 내고
#   그림을 MEMFS의 /out.png에 쓴다. engine/tests/web/run_web_check.mjs가 헤드리스 Chrome으로 연다.
#   EXPORTS·RUNTIME은 JS에 더 내보낼 것(예: 명령 C API), PAGE는 기본 페이지 대신 쓸 페이지.
function(prism_web_check_app target factory)
  cmake_parse_arguments(ARG "" "PAGE" "EXPORTS;RUNTIME" ${ARGN})
  set(exports _main _prism_check_result ${ARG_EXPORTS})
  set(runtime UTF8ToString FS ${ARG_RUNTIME})
  list(JOIN exports "," exports)
  list(JOIN runtime "," runtime)
  set(page ${PRISM_WEB_CHECK_PAGE})
  if(ARG_PAGE)
    set(page ${ARG_PAGE})
  endif()
  target_link_options(${target} PRIVATE
    -sMODULARIZE=1 -sEXPORT_NAME=${factory} -sENVIRONMENT=web -sALLOW_MEMORY_GROWTH=1
    -sSTACK_SIZE=1MB  # 기본 64KB는 에디터 명령에서 넘쳐 다른 값을 덮어쓴다 (네이티브는 8MB)
    -sEXPORTED_FUNCTIONS=${exports} -sEXPORTED_RUNTIME_METHODS=${runtime})
  set(PRISM_APP_SCRIPT ${target}.js)
  set(PRISM_APP_FACTORY ${factory})
  configure_file(${page} ${CMAKE_CURRENT_BINARY_DIR}/index.html @ONLY)
endfunction()
