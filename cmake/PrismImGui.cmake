# Dear ImGui (MIT): 에디터 UI. 네이티브와 웹이 같은 코드로 그린다(그리기는 engine/src/ui/imgui_renderer.cpp, RHI 위).
# ImGui의 플랫폼·렌더러 백엔드는 쓰지 않는다(입력은 뷰어가 직접 넣고, 그리기는 우리 RHI가 한다).
#
# 가져오는 방법(위에서부터):
#   -DPRISM_IMGUI_DIR=<imgui 소스 폴더>   받아 둔 소스를 쓴다.
#   -DPRISM_SYSTEM_IMGUI=ON               시스템 패키지(pkg-config imgui, 예: apt libimgui-dev)를 쓴다. 도킹 없음.
#   그 밖                                  docking 가지의 고정 버전을 받아 함께 빌드한다(기본).
set(PRISM_IMGUI_VERSION "v1.93.1-docking" CACHE STRING "받아 쓸 Dear ImGui 태그")
set(PRISM_IMGUI_DIR "" CACHE PATH "Dear ImGui 소스 폴더 (비우면 받는다)")
option(PRISM_SYSTEM_IMGUI "시스템의 Dear ImGui(pkg-config imgui)를 쓴다" OFF)

if(TARGET prism_imgui)
  return()
endif()

if(PRISM_SYSTEM_IMGUI)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(PRISM_IMGUI_PC REQUIRED IMPORTED_TARGET imgui)
  add_library(prism_imgui INTERFACE)
  target_link_libraries(prism_imgui INTERFACE PkgConfig::PRISM_IMGUI_PC)
  return()
endif()

if(NOT PRISM_IMGUI_DIR)
  include(FetchContent)
  FetchContent_Declare(prism_imgui_src
    URL https://github.com/ocornut/imgui/archive/refs/tags/${PRISM_IMGUI_VERSION}.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP ON)
  FetchContent_MakeAvailable(prism_imgui_src)
  set(PRISM_IMGUI_DIR ${prism_imgui_src_SOURCE_DIR})
endif()

add_library(prism_imgui STATIC
  ${PRISM_IMGUI_DIR}/imgui.cpp
  ${PRISM_IMGUI_DIR}/imgui_draw.cpp
  ${PRISM_IMGUI_DIR}/imgui_tables.cpp
  ${PRISM_IMGUI_DIR}/imgui_widgets.cpp)
# SYSTEM: ImGui 헤더의 경고가 우리 -Werror를 깨지 않게 한다.
target_include_directories(prism_imgui SYSTEM PUBLIC ${PRISM_IMGUI_DIR})
# 오래된 이름(곧 지울 API)은 처음부터 쓰지 않는다.
target_compile_definitions(prism_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)
set_target_properties(prism_imgui PROPERTIES POSITION_INDEPENDENT_CODE ON)
