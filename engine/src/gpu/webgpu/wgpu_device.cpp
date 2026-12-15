// WebGPU 백엔드 (웹, emdawnwebgpu의 webgpu.h). 브라우저의 WebGPU는 비동기라서
// 장치 만들기와 픽셀 읽기는 콜백으로 끝난다. 콜백은 브라우저 이벤트 루프에서 불린다(AllowSpontaneous).
#include <webgpu/webgpu.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "prism/gpu/device.hpp"

namespace prism::gpu {
namespace {

WGPUStringView sv(const char* s) { return WGPUStringView{s, WGPU_STRLEN}; }
std::string str(WGPUStringView v) {
  if (!v.data) return {};
  return v.length == WGPU_STRLEN ? std::string(v.data) : std::string(v.data, v.length);
}

WGPUTextureFormat to_wgpu(Format f) {
  switch (f) {
    case Format::RGBA8Unorm: return WGPUTextureFormat_RGBA8Unorm;
  }
  return WGPUTextureFormat_Undefined;
}

struct Texture {
  WGPUTexture texture = nullptr;
  WGPUTextureView view = nullptr;
  TextureDesc desc;
};

class WebGpuDevice final : public Device {
public:
  WebGpuDevice(WGPUInstance instance, WGPUAdapter adapter, DeviceInfo info, uint32_t* sink)
      : instance_(instance), adapter_(adapter), info_(std::move(info)), error_sink_(sink) {}

  ~WebGpuDevice() override {
    for (WGPURenderPipeline p : pipelines_) wgpuRenderPipelineRelease(p);
    for (Texture& t : textures_) {
      wgpuTextureViewRelease(t.view);
      wgpuTextureRelease(t.texture);
    }
    if (queue_) wgpuQueueRelease(queue_);
    if (device_) wgpuDeviceRelease(device_);
    if (adapter_) wgpuAdapterRelease(adapter_);
    if (instance_) wgpuInstanceRelease(instance_);
  }

  void attach(WGPUDevice device) {
    device_ = device;
    queue_ = wgpuDeviceGetQueue(device_);
  }

  void on_error(WGPUErrorType type, WGPUStringView message) {
    ++errors_;
    if (error_sink_) ++*error_sink_;
    error_ = str(message);
    std::fprintf(stderr, "[webgpu] 오류 %d: %s\n", int(type), error_.c_str());
  }

  DeviceInfo info() const override { return info_; }
  uint32_t validation_errors() const override { return errors_; }
  std::string last_error() const override { return error_; }

  TextureHandle create_texture(const TextureDesc& desc) override {
    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
    td.dimension = WGPUTextureDimension_2D;
    td.size = {desc.width, desc.height, 1};
    td.format = to_wgpu(desc.format);
    Texture t;
    t.desc = desc;
    t.texture = wgpuDeviceCreateTexture(device_, &td);
    if (!t.texture) {
      error_ = "wgpuDeviceCreateTexture";
      return {};
    }
    t.view = wgpuTextureCreateView(t.texture, nullptr);
    textures_.push_back(t);
    return {static_cast<uint32_t>(textures_.size())};
  }

  PipelineHandle create_pipeline(const PipelineDesc& desc) override {
    if (!desc.shader || !desc.shader->wgsl) {
      error_ = "pipeline: shader has no WGSL";
      return {};
    }
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = WGPUStringView{desc.shader->wgsl, desc.shader->wgsl_size};
    WGPUShaderModuleDescriptor smd = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    smd.nextInChain = &wgsl.chain;
    smd.label = sv(desc.shader->name);
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device_, &smd);

    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = to_wgpu(desc.color_format);
    target.writeMask = WGPUColorWriteMask_All;
    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    fragment.entryPoint = sv(desc.fragment_entry);
    fragment.targetCount = 1;
    fragment.targets = &target;
    WGPURenderPipelineDescriptor rpd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    rpd.label = sv(desc.shader->name);
    rpd.vertex.module = module;
    rpd.vertex.entryPoint = sv(desc.vertex_entry);
    rpd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
    rpd.primitive.cullMode = WGPUCullMode_None;
    rpd.fragment = &fragment;
    WGPURenderPipeline pipeline = wgpuDeviceCreateRenderPipeline(device_, &rpd);
    wgpuShaderModuleRelease(module);
    if (!pipeline) {
      error_ = "wgpuDeviceCreateRenderPipeline";
      return {};
    }
    pipelines_.push_back(pipeline);
    return {static_cast<uint32_t>(pipelines_.size())};
  }

  void render(const PassDesc& pass, std::span<const Draw> draws) override {
    Texture* t = texture(pass.color);
    if (!t) {
      error_ = "render: bad color texture";
      return;
    }
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, nullptr);
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = t->view;
    color.loadOp = WGPULoadOp_Clear;
    color.storeOp = WGPUStoreOp_Store;
    color.clearValue = {pass.clear[0], pass.clear[1], pass.clear[2], pass.clear[3]};
    WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rp.colorAttachmentCount = 1;
    rp.colorAttachments = &color;
    WGPURenderPassEncoder pe = wgpuCommandEncoderBeginRenderPass(enc, &rp);
    for (const Draw& d : draws) {
      if (d.pipeline.id == 0 || d.pipeline.id > pipelines_.size()) continue;
      wgpuRenderPassEncoderSetPipeline(pe, pipelines_[d.pipeline.id - 1]);
      wgpuRenderPassEncoderDraw(pe, d.vertex_count, 1, 0, 0);
    }
    wgpuRenderPassEncoderEnd(pe);
    wgpuRenderPassEncoderRelease(pe);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(queue_, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
  }

  void read_texture(TextureHandle handle, ReadCallback done) override {
    Texture* t = texture(handle);
    if (!t) {
      done(false, {});
      return;
    }
    // 복사 줄 간격은 256바이트 배수여야 한다. 읽은 뒤 빈칸 없이 다시 붙인다.
    const uint32_t row = t->desc.width * 4;
    const uint32_t stride = (row + 255u) & ~255u;
    const uint64_t size = uint64_t(stride) * t->desc.height;
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
    bd.size = size;
    WGPUBuffer buffer = wgpuDeviceCreateBuffer(device_, &bd);
    if (!buffer) {
      done(false, {});
      return;
    }
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, nullptr);
    WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    src.texture = t->texture;
    WGPUTexelCopyBufferInfo dst = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
    dst.buffer = buffer;
    dst.layout.bytesPerRow = stride;
    dst.layout.rowsPerImage = t->desc.height;
    WGPUExtent3D extent{t->desc.width, t->desc.height, 1};
    wgpuCommandEncoderCopyTextureToBuffer(enc, &src, &dst, &extent);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(queue_, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);

    struct Pending {
      WGPUBuffer buffer;
      uint32_t row, stride, height;
      uint64_t size;
      ReadCallback done;
    };
    auto* p = new Pending{buffer, row, stride, t->desc.height, size, std::move(done)};
    WGPUBufferMapCallbackInfo info = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    info.mode = WGPUCallbackMode_AllowSpontaneous;
    info.userdata1 = p;
    info.callback = [](WGPUMapAsyncStatus status, WGPUStringView message, void* u1, void*) {
      auto* p = static_cast<Pending*>(u1);
      if (status != WGPUMapAsyncStatus_Success) {
        std::fprintf(stderr, "[webgpu] 읽기 실패: %s\n", str(message).c_str());
        p->done(false, {});
      } else {
        auto* bytes = static_cast<const uint8_t*>(wgpuBufferGetConstMappedRange(p->buffer, 0, size_t(p->size)));
        std::vector<uint8_t> packed(size_t(p->row) * p->height);
        for (uint32_t y = 0; y < p->height; ++y)
          std::memcpy(packed.data() + size_t(y) * p->row, bytes + size_t(y) * p->stride, p->row);
        wgpuBufferUnmap(p->buffer);
        p->done(true, packed);
      }
      wgpuBufferRelease(p->buffer);
      delete p;
    };
    wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, size_t(size), info);
  }

private:
  Texture* texture(TextureHandle h) { return h.id && h.id <= textures_.size() ? &textures_[h.id - 1] : nullptr; }

  WGPUInstance instance_ = nullptr;
  WGPUAdapter adapter_ = nullptr;
  WGPUDevice device_ = nullptr;
  WGPUQueue queue_ = nullptr;
  DeviceInfo info_;
  uint32_t* error_sink_ = nullptr;
  uint32_t errors_ = 0;
  std::string error_;
  std::vector<Texture> textures_;
  std::vector<WGPURenderPipeline> pipelines_;
};

struct Request {
  DeviceDesc desc;
  DeviceReadyFn ready;
  WGPUInstance instance = nullptr;
  WGPUAdapter adapter = nullptr;
  DeviceInfo info{Backend::WebGPU, "", "", false};
  WebGpuDevice* device = nullptr;  // 장치가 생기면 오류 콜백이 이 객체로 간다
};

void fail(Request* r, std::string why) {
  if (r->adapter) wgpuAdapterRelease(r->adapter);
  if (r->instance) wgpuInstanceRelease(r->instance);
  auto ready = std::move(r->ready);
  delete r;
  ready(nullptr, std::move(why));
}

void on_device(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void* u1, void*) {
  auto* r = static_cast<Request*>(u1);
  if (status != WGPURequestDeviceStatus_Success || !device) {
    fail(r, "장치 요청 실패: " + str(message));
    return;
  }
  auto ready = std::move(r->ready);
  // 오류 콜백이 r->device를 보므로 Request는 장치와 함께 남겨 둔다(장치보다 짧게 살지 않게 누수로 둔다: 하나뿐이다).
  r->device->attach(device);
  ready(std::unique_ptr<Device>(r->device), {});
}

void on_adapter(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void* u1, void*) {
  auto* r = static_cast<Request*>(u1);
  if (status != WGPURequestAdapterStatus_Success || !adapter) {
    fail(r, "어댑터 요청 실패: " + str(message));
    return;
  }
  r->adapter = adapter;
  WGPUAdapterInfo ai = WGPU_ADAPTER_INFO_INIT;
  if (wgpuAdapterGetInfo(adapter, &ai) == WGPUStatus_Success) {
    r->info.adapter = str(ai.description).empty() ? str(ai.device) : str(ai.description);
    r->info.driver = str(ai.vendor) + " " + str(ai.architecture);
    wgpuAdapterInfoFreeMembers(ai);
  }
  r->info.validation = true;  // WebGPU는 늘 검증한다
  r->device = new WebGpuDevice(r->instance, r->adapter, r->info, r->desc.validation_error_sink);

  WGPUDeviceDescriptor dd = WGPU_DEVICE_DESCRIPTOR_INIT;
  dd.label = sv("prism");
  dd.uncapturedErrorCallbackInfo.callback = [](WGPUDevice const*, WGPUErrorType type, WGPUStringView msg, void* u,
                                               void*) { static_cast<Request*>(u)->device->on_error(type, msg); };
  dd.uncapturedErrorCallbackInfo.userdata1 = r;
  dd.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
  dd.deviceLostCallbackInfo.callback = [](WGPUDevice const*, WGPUDeviceLostReason reason, WGPUStringView msg, void*,
                                          void*) {
    if (reason != WGPUDeviceLostReason_Destroyed && reason != WGPUDeviceLostReason_CallbackCancelled)
      std::fprintf(stderr, "[webgpu] 장치를 잃음 %d: %s\n", int(reason), str(msg).c_str());
  };
  WGPURequestDeviceCallbackInfo info = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
  info.mode = WGPUCallbackMode_AllowSpontaneous;
  info.callback = on_device;
  info.userdata1 = r;
  wgpuAdapterRequestDevice(adapter, &dd, info);
}

}  // namespace

void create_webgpu_device(const DeviceDesc& desc, DeviceReadyFn ready) {
  auto* r = new Request{desc, std::move(ready)};
  r->instance = wgpuCreateInstance(nullptr);
  if (!r->instance) {
    fail(r, "wgpuCreateInstance 실패 (브라우저에 WebGPU가 없음)");
    return;
  }
  WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
  WGPURequestAdapterCallbackInfo info = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
  info.mode = WGPUCallbackMode_AllowSpontaneous;
  info.callback = on_adapter;
  info.userdata1 = r;
  wgpuInstanceRequestAdapter(r->instance, &options, info);
}

}  // namespace prism::gpu
