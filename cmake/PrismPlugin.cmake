# prism_add_plugin(<target> ID <c 식별자> SOURCES ...)
#   정적 라이브러리 <target>을 만든다. 진입점은 prism_plugin_v1_entry_<ID>.
#   네이티브에서 SHARED를 주면 같은 소스로 <target>_shared 모듈 라이브러리도 만든다
#   (진입점 prism_plugin_v1_entry, dlopen으로 연다).
#
# prism_link_plugins(<exe target> [ID ...])
#   실행 파일에 정적 등록 표를 만들어 넣는다. 커널의 builtin_plugins()가 이 표를 돌려준다.
#   플러그인이 없어도 한 번은 불러야 링크된다.

function(prism_add_plugin target)
  cmake_parse_arguments(P "SHARED" "ID" "SOURCES;LINK" ${ARGN})
  if(NOT P_ID)
    message(FATAL_ERROR "prism_add_plugin(${target}): ID가 필요하다")
  endif()
  add_library(${target} STATIC ${P_SOURCES})
  target_link_libraries(${target} PUBLIC prism_abi PRIVATE prism_warnings ${P_LINK})
  set_target_properties(${target} PROPERTIES PRISM_PLUGIN_ID ${P_ID})
  if(P_SHARED AND NOT EMSCRIPTEN)
    add_library(${target}_shared MODULE ${P_SOURCES})
    target_compile_definitions(${target}_shared PRIVATE PRISM_PLUGIN_SHARED=1)
    target_link_libraries(${target}_shared PRIVATE prism_abi prism_warnings ${P_LINK})
    set_target_properties(${target}_shared PROPERTIES
      PREFIX "" OUTPUT_NAME ${target} C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
  endif()
endfunction()

function(prism_link_plugins exe)
  set(ids ${ARGN})
  set(decls "")
  set(entries "")
  foreach(id IN LISTS ids)
    string(APPEND decls "extern \"C\" const PrismPluginV1* prism_plugin_v1_entry_${id}(void);\n")
    string(APPEND entries "  prism_plugin_v1_entry_${id},\n")
  endforeach()
  list(LENGTH ids n)
  if(n EQUAL 0)
    set(array "static const PrismPluginEntryFn* kEntries = nullptr;\n")
  else()
    set(array "static const PrismPluginEntryFn kEntries[] = {\n${entries}};\n")
  endif()
  set(out ${CMAKE_CURRENT_BINARY_DIR}/${exe}_builtin_plugins.cpp)
  file(CONFIGURE OUTPUT ${out} CONTENT
"// 빌드가 만든 파일이다. 고치지 않는다 (cmake/PrismPlugin.cmake).
#include \"prism/kernel/plugins.hpp\"

${decls}
namespace prism {
${array}
BuiltinPlugins builtin_plugins() { return {kEntries, ${n}}; }
}  // namespace prism
")
  target_sources(${exe} PRIVATE ${out})
endfunction()
