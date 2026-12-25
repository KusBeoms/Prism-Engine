# Prism Engine C++ 판. 네이티브(Vulkan)와 웹(Emscripten, WebGPU)이 같은 코드를 빌드한다.
# TypeScript 판(npm)은 이 파일과 상관없이 그대로 돈다.
cmake_minimum_required(VERSION 3.25)
project(PrismEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(PRISM_BUILD_TESTS "엔진 테스트를 빌드한다" ON)
option(PRISM_WARNINGS_AS_ERRORS "경고를 오류로 본다 (CI)" OFF)

# 배포하는 프로그램 하나만 빌드한다: 테스트·개발 도구 없이, 받은 컴퓨터에 아무것도 깔지 않고 켜지게.
#   PRISM_PLAYER는 내보낸 게임에 넣을 플레이어(prism_app), PRISM_HOST는 에디터 앱에 넣을 엔진 호스트(prism_editor_host).
#   맥은 Metal만(Vulkan 로더 없이), 윈도우는 C 런타임을 붙여서, SDL3는 정적으로, 빌드한 컴퓨터의 경로는 바이너리에 남기지 않는다.
option(PRISM_PLAYER "내보낸 게임에 넣을 플레이어만 빌드한다 (tools/build-player.mjs)" OFF)
option(PRISM_HOST "에디터 앱에 넣을 엔진 호스트만 빌드한다 (tools/build-host.mjs)" OFF)
if(PRISM_PLAYER OR PRISM_HOST)
  set(PRISM_SHIP ON)
  set(PRISM_BUILD_TESTS OFF)
else()
  set(PRISM_SHIP OFF)
endif()
if(APPLE AND PRISM_SHIP)
  set(PRISM_VULKAN OFF)
else()
  set(PRISM_VULKAN ON)
endif()
if(PRISM_SHIP AND NOT MSVC)
  add_compile_options(-ffile-prefix-map=${CMAKE_SOURCE_DIR}=prism -ffile-prefix-map=${CMAKE_BINARY_DIR}=build)
endif()
if(PRISM_SHIP AND MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/experimental:deterministic /d1trimfile:${CMAKE_SOURCE_DIR})
endif()

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)
include(PrismPlugin)
include(PrismShaders)

if(EMSCRIPTEN)
  set(PRISM_PLATFORM_WEB ON)
  # 레포 루트 package.json의 "type": "module" 때문에 node가 Emscripten이 만든
  # .js(CommonJS)를 ES 모듈로 읽는다. 빌드 폴더에 더 가까운 package.json을 둬 막는다.
  file(WRITE ${CMAKE_BINARY_DIR}/package.json "{ \"type\": \"commonjs\" }\n")
else()
  set(PRISM_PLATFORM_WEB OFF)
endif()

if(MSVC)
  # 소스는 UTF-8(한국어 문자열·주석). 표준을 따르는 모드로, min/max 매크로와 CRT 경고는 끈다.
  add_compile_options(/utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

add_library(prism_warnings INTERFACE)
if(MSVC)
  target_compile_options(prism_warnings INTERFACE /W4)
  if(PRISM_WARNINGS_AS_ERRORS)
    target_compile_options(prism_warnings INTERFACE /WX)
  endif()
else()
  target_compile_options(prism_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
  if(PRISM_WARNINGS_AS_ERRORS)
    target_compile_options(prism_warnings INTERFACE -Werror)
  endif()
endif()

if(PRISM_BUILD_TESTS)
  enable_testing()
endif()

add_subdirectory(engine)

if(PRISM_BUILD_TESTS)
  add_subdirectory(engine/tests)
endif()
