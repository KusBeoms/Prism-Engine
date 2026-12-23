# cmake -DNAME=<c 식별자> -DWGSL=<파일> -DSPV=<파일 또는 빈 값> [-DRQ_SPV=<파일> -DRQ_INC=<파일>] [-DMSL=<파일> -DRQ_MSL=<파일>] -DOUT=<.cpp> -P EmbedShader.cmake
# WGSL 원문과 (있으면) SPIR-V 바이트를 C++ 배열로 넣는다. 결과는 prism::gpu::ShaderBlob.
# MSVC의 문자열 리터럴 길이 제한을 피하고 UTF-8 원문을 그대로 보존한다.
file(READ "${WGSL}" wgsl_hex HEX)
string(REGEX REPLACE "(..)" "'\\\\x\\1'," wgsl_array "${wgsl_hex}")
# SPIR-V 파일 하나를 uint32_t 배열 선언으로 (파일이 없으면 nullptr)
function(embed_spirv file symbol out_decl out_words)
  set(array "")
  set(words 0)
  if(file)
    file(READ "${file}" spv_hex HEX)
    string(LENGTH "${spv_hex}" hex_len)
    math(EXPR words "${hex_len} / 8")
    # 리틀 엔디언 바이트 4개를 32비트 단어 하나로
    string(REGEX REPLACE "(..)(..)(..)(..)" "0x\\4\\3\\2\\1u," array "${spv_hex}")
  endif()
  if(words EQUAL 0)
    set(${out_decl} "static const uint32_t* const ${symbol} = nullptr;" PARENT_SCOPE)
  else()
    set(${out_decl} "static const uint32_t ${symbol}[] = {${array}};" PARENT_SCOPE)
  endif()
  set(${out_words} ${words} PARENT_SCOPE)
endfunction()
embed_spirv("${SPV}" kSpirv spv_decl spv_words)
embed_spirv("${RQ_SPV}" kSpirvRq rq_decl rq_words)
set(inc_decl "static const char* const kRqInc = nullptr;")
if(RQ_SPV)
  file(READ "${RQ_INC}" inc_hex HEX)
  string(REGEX REPLACE "(..)" "'\\\\x\\1'," inc_array "${inc_hex}")
  set(inc_decl "static const char kRqInc[] = {${inc_array} '\\0'};")
endif()
# MSL 파일 하나를 글 배열 선언으로 (파일이 없으면 nullptr)
function(embed_msl file symbol out_decl out_ref)
  set(${out_decl} "" PARENT_SCOPE)
  set(${out_ref} "nullptr" PARENT_SCOPE)
  if(file)
    file(READ "${file}" msl_hex HEX)
    string(REGEX REPLACE "(..)" "'\\\\x\\1'," msl_array "${msl_hex}")
    set(${out_decl} "static const char ${symbol}[] = {${msl_array} '\\0'};" PARENT_SCOPE)
    set(${out_ref} "${symbol}" PARENT_SCOPE)
  endif()
endfunction()
embed_msl("${MSL}" kMsl msl_decl msl_ref)
embed_msl("${RQ_MSL}" kMslRq msl_rq_decl msl_rq_ref)
file(WRITE "${OUT}.tmp"
"// 빌드가 만든 파일이다. 고치지 않는다 (cmake/EmbedShader.cmake).
#include \"prism/gpu/shader_blob.hpp\"

namespace prism::shaders {
namespace {
${spv_decl}
${rq_decl}
${inc_decl}
static const char kWgsl[] = {${wgsl_array} '\\0'};
${msl_decl}
${msl_rq_decl}
}  // namespace
extern const gpu::ShaderBlob ${NAME};
const gpu::ShaderBlob ${NAME} = {\"${NAME}\", kWgsl, sizeof(kWgsl) - 1, kSpirv, ${spv_words}, kSpirvRq, ${rq_words}, kRqInc, ${msl_ref}, ${msl_rq_ref}};
}  // namespace prism::shaders
")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")
