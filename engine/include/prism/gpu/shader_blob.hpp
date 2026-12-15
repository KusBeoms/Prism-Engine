// 빌드가 넣은 셰이더 한 벌: WGSL 원문(웹)과 SPIR-V(네이티브, 빌드가 WGSL에서 만든다).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace prism::gpu {

struct ShaderBlob {
  const char* name;
  const char* wgsl;
  size_t wgsl_size;
  const uint32_t* spirv;  // 웹 빌드에서는 nullptr
  size_t spirv_words;

  std::string_view wgsl_text() const { return {wgsl, wgsl_size}; }
};

}  // namespace prism::gpu
