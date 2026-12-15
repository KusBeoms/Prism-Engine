prism_add_plugin(prism_test_hello ID prism_test_hello SHARED SOURCES plugins/hello/hello.cpp)
prism_add_plugin(prism_test_dep ID prism_test_dep SOURCES plugins/dep/dep.cpp)

add_executable(prism_kernel_tests
  main.cpp
  kernel_test.cpp
  plugins_test.cpp
  math_test.cpp)
target_link_libraries(prism_kernel_tests PRIVATE prism_kernel prism_test_hello prism_test_dep prism_warnings)
target_include_directories(prism_kernel_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
prism_link_plugins(prism_kernel_tests prism_test_hello prism_test_dep)
# 공유 라이브러리 플러그인 읽기는 dlopen이 있는 곳(리눅스·맥)에서만 시험한다.
if(TARGET prism_test_hello_shared AND NOT WIN32)
  add_dependencies(prism_kernel_tests prism_test_hello_shared)
  target_compile_definitions(prism_kernel_tests PRIVATE
    PRISM_TEST_HELLO_LIB="$<TARGET_FILE:prism_test_hello_shared>")
endif()

if(EMSCRIPTEN)
  add_test(NAME prism_kernel_tests COMMAND node $<TARGET_FILE:prism_kernel_tests>)
else()
  add_test(NAME prism_kernel_tests COMMAND prism_kernel_tests)
endif()

# kit 비교 테스트: fixtures/kit.txt는 gen_kit.ts(TS kit)가 만든 기준이다.
set(PRISM_KIT_FIXTURE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/kit.txt)
add_executable(prism_kit_tests main.cpp kit_test.cpp)
target_link_libraries(prism_kit_tests PRIVATE prism_kit prism_warnings)
target_include_directories(prism_kit_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
  target_compile_definitions(prism_kit_tests PRIVATE PRISM_KIT_FIXTURE="/fixtures/kit.txt")
  target_link_options(prism_kit_tests PRIVATE "--embed-file=${PRISM_KIT_FIXTURE_SRC}@/fixtures/kit.txt")
  set_property(TARGET prism_kit_tests APPEND PROPERTY LINK_DEPENDS ${PRISM_KIT_FIXTURE_SRC})
  add_test(NAME prism_kit_tests COMMAND node $<TARGET_FILE:prism_kit_tests>)
else()
  target_compile_definitions(prism_kit_tests PRIVATE PRISM_KIT_FIXTURE="${PRISM_KIT_FIXTURE_SRC}")
  add_test(NAME prism_kit_tests COMMAND prism_kit_tests)
endif()

# citygen 비교 테스트: fixtures/city.txt는 gen_city.ts(TS citygen)가 만든 기준이다.
set(PRISM_CITY_FIXTURE_SRC ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/city.txt)
add_executable(prism_city_tests main.cpp city_test.cpp)
target_link_libraries(prism_city_tests PRIVATE prism_city prism_warnings)
target_include_directories(prism_city_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if(EMSCRIPTEN)
  target_compile_definitions(prism_city_tests PRIVATE PRISM_CITY_FIXTURE="/fixtures/city.txt")
  target_link_options(prism_city_tests PRIVATE "--embed-file=${PRISM_CITY_FIXTURE_SRC}@/fixtures/city.txt")
  set_property(TARGET prism_city_tests APPEND PROPERTY LINK_DEPENDS ${PRISM_CITY_FIXTURE_SRC})
  add_test(NAME prism_city_tests COMMAND node $<TARGET_FILE:prism_city_tests>)
else()
  target_compile_definitions(prism_city_tests PRIVATE PRISM_CITY_FIXTURE="${PRISM_CITY_FIXTURE_SRC}")
  add_test(NAME prism_city_tests COMMAND prism_city_tests)
endif()
