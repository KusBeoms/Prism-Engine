# QuickJS-ng (MIT, https://github.com/quickjs-ng/quickjs): 게임 스크립트(engine/plugins/script)의 JS 엔진.
# 엔진 부분만 빌드한다. 파일·프로세스·네트워크를 여는 quickjs-libc는 넣지 않는다.
# 라이선스 글: engine/third_party_notices/quickjs-ng.txt
#
#   -DPRISM_QUICKJS_DIR=<소스 폴더>   받아 둔 소스를 쓴다. 비우면 아래 고정 버전을 받는다(해시 확인).
set(PRISM_QUICKJS_VERSION "v0.18.0" CACHE STRING "받아 쓸 QuickJS-ng 태그")
set(PRISM_QUICKJS_SHA256 "28bcd89aa3683fd2a946537e5ce3f11cc46b5cbf3383c7561aaef3df5ff9f1dd" CACHE STRING "그 태그의 tar.gz SHA256")
set(PRISM_QUICKJS_DIR "" CACHE PATH "QuickJS-ng 소스 폴더 (비우면 받는다)")

if(TARGET prism_quickjs)
  return()
endif()

if(NOT PRISM_QUICKJS_DIR)
  include(FetchContent)
  # SOURCE_SUBDIR: 그쪽 CMakeLists는 부르지 않고 소스만 받는다
  FetchContent_Declare(prism_quickjs_src
    URL https://github.com/quickjs-ng/quickjs/archive/refs/tags/${PRISM_QUICKJS_VERSION}.tar.gz
    URL_HASH SHA256=${PRISM_QUICKJS_SHA256}
    SOURCE_SUBDIR prism-none
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  FetchContent_MakeAvailable(prism_quickjs_src)
  set(PRISM_QUICKJS_DIR ${prism_quickjs_src_SOURCE_DIR})
endif()

# 스크립트 디버거의 걸쇠 (engine/plugins/script/debugger.cpp): 디버그로 읽은 코드만 문장마다 줄 번호를 알린다.
# 고친 사본을 빌드 폴더에 두고, 받은 소스는 그대로 둔다. 자리를 못 찾으면 멈춘다 (버전을 올리면 여기를 본다)
set(prism_quickjs_patched ${CMAKE_BINARY_DIR}/prism_quickjs)
include(${CMAKE_CURRENT_LIST_DIR}/PrismQuickJSDebug.cmake)

enable_language(C)
add_library(prism_quickjs STATIC
  ${prism_quickjs_patched}/quickjs.c
  ${PRISM_QUICKJS_DIR}/dtoa.c
  ${PRISM_QUICKJS_DIR}/libregexp.c
  ${PRISM_QUICKJS_DIR}/libunicode.c)
target_include_directories(prism_quickjs SYSTEM PUBLIC ${prism_quickjs_patched} ${PRISM_QUICKJS_DIR})
target_compile_definitions(prism_quickjs PRIVATE _GNU_SOURCE QUICKJS_NG_BUILD)
set_target_properties(prism_quickjs PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON POSITION_INDEPENDENT_CODE ON)
if(MSVC)
  target_compile_definitions(prism_quickjs PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601 _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
  target_compile_options(prism_quickjs PRIVATE /w)
  if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
    target_compile_options(prism_quickjs PRIVATE /experimental:c11atomics)
  endif()
else()
  target_compile_options(prism_quickjs PRIVATE -w -funsigned-char)
  if(NOT EMSCRIPTEN AND NOT WIN32)
    target_link_libraries(prism_quickjs PRIVATE m)
  endif()
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Debug" OR NOT CMAKE_BUILD_TYPE)
  if(NOT MSVC)
    target_compile_options(prism_quickjs PRIVATE -O1)  # 디버그 엔진 빌드에서도 스크립트가 견딜 만하게
  endif()
endif()
