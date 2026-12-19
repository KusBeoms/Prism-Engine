# cmake -DNAME=<c 식별자> -DWGSL=<파일> -DSPV=<파일 또는 빈 값> -DOUT=<.cpp> -P EmbedShader.cmake
# WGSL 원문과 (있으면) SPIR-V 바이트를 C++ 배열로 넣는다. 결과는 prism::gpu::ShaderBlob.
file(READ "${WGSL}" wgsl_text)
string(LENGTH "${wgsl_text}" wgsl_len)
# 원시 문자열 구분자가 원문에 나오지 않는다고 가정한다 (WGSL에는 쓰이지 않는 표기).
set(spv_array "")
set(spv_words 0)
if(SPV)
  file(READ "${SPV}" spv_hex HEX)
  string(LENGTH "${spv_hex}" hex_len)
  math(EXPR spv_words "${hex_len} / 8")
  # 리틀 엔디언 바이트 4개를 32비트 단어 하나로
  string(REGEX REPLACE "(..)(..)(..)(..)" "0x\\4\\3\\2\\1u," spv_array "${spv_hex}")
endif()
if(spv_words EQUAL 0)
  set(spv_decl "static const uint32_t* const kSpirv = nullptr;")
else()
  set(spv_decl "static const uint32_t kSpirv[] = {${spv_array}};")
endif()
file(WRITE "${OUT}.tmp"
"// 빌드가 만든 파일이다. 고치지 않는다 (cmake/EmbedShader.cmake).
#include \"prism/gpu/shader_blob.hpp\"

namespace prism::shaders {
namespace {
${spv_decl}
static const char kWgsl[] = R\"prism_wgsl(${wgsl_text})prism_wgsl\";
}  // namespace
extern const gpu::ShaderBlob ${NAME};
const gpu::ShaderBlob ${NAME} = {\"${NAME}\", kWgsl, sizeof(kWgsl) - 1, kSpirv, ${spv_words}};
}  // namespace prism::shaders
")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUT}.tmp")
