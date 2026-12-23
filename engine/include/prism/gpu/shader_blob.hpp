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
  // 하드웨어 광선 질의 판 (cmake/RayQueryShader.cmake). 없으면 nullptr: 그때는 늘 소프트웨어 판을 쓴다
  const uint32_t* spirv_rq = nullptr;
  size_t spirv_rq_words = 0;
  const char* rq_inc = nullptr;  // 그 판을 만드는 조각 (셰이더 고쳐 보기가 같은 일을 할 때 쓴다)
  // macOS 빌드에서만: naga가 만든 MSL과 그 하드웨어 광선 판 (바인딩 자리는 Metal 백엔드가 채운다)
  const char* msl = nullptr;
  const char* msl_rq = nullptr;

  std::string_view wgsl_text() const { return {wgsl, wgsl_size}; }
};

}  // namespace prism::gpu
