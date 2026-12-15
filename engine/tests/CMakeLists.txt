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
if(TARGET prism_test_hello_shared)
  add_dependencies(prism_kernel_tests prism_test_hello_shared)
  target_compile_definitions(prism_kernel_tests PRIVATE
    PRISM_TEST_HELLO_LIB="$<TARGET_FILE:prism_test_hello_shared>")
endif()

if(EMSCRIPTEN)
  add_test(NAME prism_kernel_tests COMMAND node $<TARGET_FILE:prism_kernel_tests>)
else()
  add_test(NAME prism_kernel_tests COMMAND prism_kernel_tests)
endif()
