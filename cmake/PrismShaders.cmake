# prism_add_shaders(<target> SHADERS name=path.wgsl ... [RAY_QUERY name ...] [RASTER name ...])
#   정적 라이브러리 <target>에 셰이더를 넣는다. 이름마다 prism::shaders::<name> (ShaderBlob)이 생긴다.
#   RASTER에 적은 이름은 광선 코드를 뺀 판 prism::shaders::<name>_raster도 만든다 (cmake/RasterShader.cmake, 웹도).
#   RAY_QUERY에 적은 이름은 하드웨어 광선 질의 판(spirv_rq)도 만든다 (cmake/RayQueryShader.cmake, 네이티브만).
#   네이티브 빌드는 naga로 WGSL을 SPIR-V로 바꾸고 spirv-val로 검사한다. 웹 빌드는 WGSL만 넣는다.
find_program(PRISM_NAGA naga HINTS $ENV{HOME}/.cargo/bin $ENV{USERPROFILE}/.cargo/bin)
find_program(PRISM_SPIRV_VAL spirv-val)

function(prism_add_shaders target)
  cmake_parse_arguments(S "" "" "SHADERS;RAY_QUERY;RASTER" ${ARGN})
  set(sources "")
  set(header_decls "")
  foreach(name IN LISTS S_RASTER)
    foreach(pair IN LISTS S_SHADERS)
      if(pair MATCHES "^${name}=(.*)$")
        set(raster_src ${PROJECT_SOURCE_DIR}/${CMAKE_MATCH_1})
      endif()
    endforeach()
    set(raster_out ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}_raster.wgsl)
    add_custom_command(
      OUTPUT ${raster_out}
      COMMAND ${CMAKE_COMMAND} -DWGSL=${raster_src} -DOUT=${raster_out} -P ${PROJECT_SOURCE_DIR}/cmake/RasterShader.cmake
      DEPENDS ${raster_src} ${PROJECT_SOURCE_DIR}/cmake/RasterShader.cmake
      VERBATIM)
    list(APPEND S_SHADERS ${name}_raster=${raster_out})
  endforeach()
  foreach(pair IN LISTS S_SHADERS)
    string(REPLACE "=" ";" parts "${pair}")
    list(GET parts 0 name)
    list(GET parts 1 rel)
    get_filename_component(wgsl "${rel}" ABSOLUTE BASE_DIR ${PROJECT_SOURCE_DIR})
    set(out_cpp ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.cpp)
    set(spv "")
    set(msl "")
    set(deps "${wgsl}")
    set(cmds "")
    set(rq_spv "")
    set(rq_msl "")
    set(rq_inc ${PROJECT_SOURCE_DIR}/shaders/rt_query.inc.wgsl)
    if(NOT EMSCRIPTEN)
      if(NOT PRISM_NAGA)
        message(FATAL_ERROR "naga가 없다: cargo install naga-cli")
      endif()
      set(spv ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.spv)
      list(APPEND cmds COMMAND ${PRISM_NAGA} ${wgsl} ${spv})
      if(PRISM_SPIRV_VAL)
        list(APPEND cmds COMMAND ${PRISM_SPIRV_VAL} --target-env vulkan1.3 ${spv})
      endif()
      if(APPLE)
        set(msl ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.metal)
        list(APPEND cmds COMMAND ${PRISM_NAGA} --metal-version 2.4 ${wgsl} ${msl})
      endif()
      if(name IN_LIST S_RAY_QUERY)
        set(rq_wgsl ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.rq.wgsl)
        set(rq_spv ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.rq.spv)
        list(APPEND deps ${rq_inc} ${PROJECT_SOURCE_DIR}/cmake/RayQueryShader.cmake)
        list(APPEND cmds COMMAND ${CMAKE_COMMAND} -DWGSL=${wgsl} -DINC=${rq_inc} -DOUT=${rq_wgsl}
                                 -P ${PROJECT_SOURCE_DIR}/cmake/RayQueryShader.cmake
                         COMMAND ${PRISM_NAGA} ${rq_wgsl} ${rq_spv})
        if(PRISM_SPIRV_VAL)
          list(APPEND cmds COMMAND ${PRISM_SPIRV_VAL} --target-env vulkan1.3 ${rq_spv})
        endif()
        if(APPLE)
          set(rq_msl ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.rq.metal)
          list(APPEND cmds COMMAND ${PRISM_NAGA} --metal-version 2.4 ${rq_wgsl} ${rq_msl})
        endif()
      endif()
    endif()
    add_custom_command(
      OUTPUT ${out_cpp}
      ${cmds}
      COMMAND ${CMAKE_COMMAND} -DNAME=${name} -DWGSL=${wgsl} -DSPV=${spv} -DRQ_SPV=${rq_spv} -DRQ_INC=${rq_inc}
              -DMSL=${msl} -DRQ_MSL=${rq_msl} -DOUT=${out_cpp}
              -P ${PROJECT_SOURCE_DIR}/cmake/EmbedShader.cmake
      DEPENDS ${deps} ${PROJECT_SOURCE_DIR}/cmake/EmbedShader.cmake
      COMMENT "셰이더 ${name}"
      VERBATIM)
    list(APPEND sources ${out_cpp})
    string(APPEND header_decls "extern const gpu::ShaderBlob ${name};\n")
  endforeach()
  set(hdr_dir ${CMAKE_CURRENT_BINARY_DIR}/include)
  file(CONFIGURE OUTPUT ${hdr_dir}/prism/shaders/${target}.hpp CONTENT
"// 빌드가 만든 파일이다. 고치지 않는다 (cmake/PrismShaders.cmake).
#pragma once
#include \"prism/gpu/shader_blob.hpp\"
namespace prism::shaders {
${header_decls}}
")
  add_library(${target} STATIC ${sources})
  target_include_directories(${target} PUBLIC ${hdr_dir})
  target_link_libraries(${target} PUBLIC prism_gpu_api)
endfunction()
