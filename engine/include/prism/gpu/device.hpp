// RHI: 엔진이 GPU를 다루는 얇은 층. 백엔드는 Vulkan(네이티브)과 WebGPU(웹) 두 개다.
// C0에서는 오프스크린 타깃에 그리고 픽셀을 읽는 데까지만 담는다. 창, 버퍼, 바인드 그룹은 C1에서 더한다.
// 원칙: 이 헤더에는 Vulkan이나 WebGPU 타입이 나오지 않는다. 핸들은 정수다.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

#include "prism/gpu/shader_blob.hpp"

namespace prism::gpu {

enum class Backend { Vulkan, WebGPU };
enum class Format { RGBA8Unorm };

struct TextureHandle { uint32_t id = 0; };
struct PipelineHandle { uint32_t id = 0; };

struct DeviceDesc {
  bool validation = true;  // Vulkan 검증 레이어 (있으면 켠다)
  // 검증 오류를 여기에도 센다. 장치를 지울 때(안 지운 객체) 나는 오류까지 보려면 장치보다 오래 사는 변수를 준다.
  uint32_t* validation_error_sink = nullptr;
};

struct DeviceInfo {
  Backend backend;
  std::string adapter;  // 장치 이름 (llvmpipe, SwiftShader 같은)
  std::string driver;
  bool validation = false;  // 검증 레이어가 실제로 켜졌는가
};

struct TextureDesc {
  uint32_t width = 0;
  uint32_t height = 0;
  Format format = Format::RGBA8Unorm;
};

struct PipelineDesc {
  const ShaderBlob* shader = nullptr;
  const char* vertex_entry = "vs_main";
  const char* fragment_entry = "fs_main";
  Format color_format = Format::RGBA8Unorm;
};

struct Draw {
  PipelineHandle pipeline;
  uint32_t vertex_count = 0;
};

struct PassDesc {
  TextureHandle color;
  float clear[4] = {0, 0, 0, 1};
};

// 읽은 픽셀: 위에서 아래로, 줄마다 width*4 바이트 (패딩 없음).
using ReadCallback = std::function<void(bool ok, std::span<const uint8_t> rgba)>;

class Device {
public:
  virtual ~Device() = default;
  virtual DeviceInfo info() const = 0;

  virtual TextureHandle create_texture(const TextureDesc& desc) = 0;
  virtual PipelineHandle create_pipeline(const PipelineDesc& desc) = 0;

  // 패스 하나를 기록해 바로 제출한다. C0에서는 프레임 그래프 없이 이것만 쓴다.
  virtual void render(const PassDesc& pass, std::span<const Draw> draws) = 0;

  // 텍스처를 읽는다. Vulkan은 이 안에서 콜백을 부르고, WebGPU는 나중에(다음 이벤트 루프) 부른다.
  virtual void read_texture(TextureHandle texture, ReadCallback done) = 0;

  // 검증 레이어가 보고한 오류 수 (Vulkan). 테스트는 0이어야 통과한다.
  virtual uint32_t validation_errors() const { return 0; }
  // 마지막 오류 설명 (만들기 실패 등)
  virtual std::string last_error() const = 0;
};

#if defined(__EMSCRIPTEN__)
// 브라우저의 WebGPU는 비동기라서 장치가 준비되면 ready를 부른다. 실패하면 장치는 nullptr, 이유는 error.
using DeviceReadyFn = std::function<void(std::unique_ptr<Device> device, std::string error)>;
void create_webgpu_device(const DeviceDesc& desc, DeviceReadyFn ready);
#else
// 장치가 없으면 nullptr를 돌려주고 이유를 error에 적는다.
std::unique_ptr<Device> create_vulkan_device(const DeviceDesc& desc, std::string* error);
#endif

}  // namespace prism::gpu
