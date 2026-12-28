// WebGPU 백엔드 (웹, emdawnwebgpu의 webgpu.h). 브라우저의 WebGPU는 비동기라서
// 장치 만들기와 픽셀 읽기는 콜백으로 끝난다. 콜백은 브라우저 이벤트 루프에서 불린다(AllowSpontaneous).
#include <webgpu/webgpu.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <utility>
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
    case Format::Undefined: return WGPUTextureFormat_Undefined;
    case Format::RGBA8Unorm: return WGPUTextureFormat_RGBA8Unorm;
    case Format::Depth32Float: return WGPUTextureFormat_Depth32Float;
    case Format::RGBA16Float: return WGPUTextureFormat_RGBA16Float;
    case Format::BC1: return WGPUTextureFormat_BC1RGBAUnorm;
    case Format::BC3: return WGPUTextureFormat_BC3RGBAUnorm;
    case Format::BC5: return WGPUTextureFormat_BC5RGUnorm;
    case Format::BC7: return WGPUTextureFormat_BC7RGBAUnorm;
    case Format::R16Float: return WGPUTextureFormat_R16Float;
    case Format::RG16Float: return WGPUTextureFormat_RG16Float;
    case Format::R32Float: return WGPUTextureFormat_R32Float;
    case Format::RGBA32Float: return WGPUTextureFormat_RGBA32Float;
  }
  return WGPUTextureFormat_Undefined;
}

WGPUVertexFormat to_wgpu(VertexFormat f) {
  switch (f) {
    case VertexFormat::Float32x2: return WGPUVertexFormat_Float32x2;
    case VertexFormat::Float32x3: return WGPUVertexFormat_Float32x3;
    case VertexFormat::Float32x4: return WGPUVertexFormat_Float32x4;
    case VertexFormat::Unorm8x4: return WGPUVertexFormat_Unorm8x4;
  }
  return WGPUVertexFormat_Float32x3;
}

WGPUCompareFunction to_wgpu(CompareOp op) {
  switch (op) {
    case CompareOp::Always: return WGPUCompareFunction_Always;
    case CompareOp::Greater: return WGPUCompareFunction_Greater;
    case CompareOp::GreaterEqual: return WGPUCompareFunction_GreaterEqual;
  }
  return WGPUCompareFunction_Always;
}

bool is_depth(Format f) { return f == Format::Depth32Float; }

struct Texture {
  WGPUTexture texture = nullptr;
  WGPUTextureView view = nullptr;
  TextureDesc desc;
};

struct Pipeline {
  WGPURenderPipeline pipeline = nullptr;
  WGPUBindGroupLayout uniform_layout = nullptr;  // 유니폼을 쓰면 있음
  uint32_t uniform_size = 0;
  bool has_vertices = false;
  bool has_instances = false;  // slot 1 (인스턴스마다)
  uint32_t textures = 0;  // 쓰는 텍스처 수 (0~6)
  uint32_t frame_size = 0;  // binding 8 프레임 유니폼 (0이면 없음)
  bool storage = false;     // binding 9~11 저장 버퍼
  bool repeat = false;
};

// 바인드 그룹 열쇠: (파이프라인, 유니폼 버퍼, 텍스처들)
struct GroupKey {
  uint32_t pipeline = 0;
  uint32_t buffer = 0;
  uint32_t textures[kMaxTextures] = {};
  uint32_t frame = 0;  // 프레임 유니폼 버퍼
  uint32_t storage[kStorageBuffers] = {0, 0, 0};  // 저장 버퍼
  auto tie() const {
    static_assert(kMaxTextures == 12, "열쇠에 텍스처를 모두 넣는다");
    return std::tie(pipeline, buffer, textures[0], textures[1], textures[2], textures[3], textures[4], textures[5],
                    textures[6], textures[7], textures[8], textures[9], textures[10], textures[11], frame, storage[0], storage[1], storage[2]);
  }
  bool uses_buffer(uint32_t b) const {
    return buffer == b || frame == b || storage[0] == b || storage[1] == b || storage[2] == b;
  }
  bool operator<(const GroupKey& o) const { return tie() < o.tie(); }
  bool uses(uint32_t t) const {
    for (uint32_t x : textures)
      if (x == t) return true;
    return false;
  }
};

struct Buffer {
  WGPUBuffer buffer = nullptr;
  BufferDesc desc;
};

// 계산 파이프라인 (바인드 그룹은 디스패치마다 만들어 제출 뒤 놓는다)
struct ComputePipeline {
  WGPUComputePipeline pipeline = nullptr;
  WGPUBindGroupLayout layout = nullptr;
  ComputePipelineDesc desc;
};
// 계산 파이프라인 핸들은 위 비트를 켜서 그리기 파이프라인과 나눈다
constexpr uint32_t kComputeBit = 0x80000000u;

class WebGpuDevice final : public Device {
public:
  WebGpuDevice(WGPUInstance instance, WGPUAdapter adapter, DeviceInfo info, uint32_t* sink)
      : instance_(instance), adapter_(adapter), info_(std::move(info)), error_sink_(sink) {}

  ~WebGpuDevice() override {
    for (auto& [key, group] : bind_groups_) wgpuBindGroupRelease(group);
    for (Pipeline& p : pipelines_) {
      wgpuRenderPipelineRelease(p.pipeline);
      if (p.uniform_layout) wgpuBindGroupLayoutRelease(p.uniform_layout);
    }
    for (ComputePipeline& cp : compute_pipelines_) {
      wgpuComputePipelineRelease(cp.pipeline);
      wgpuBindGroupLayoutRelease(cp.layout);
    }
    if (compute_sampler_) wgpuSamplerRelease(compute_sampler_);
    if (compute_repeat_sampler_) wgpuSamplerRelease(compute_repeat_sampler_);
    for (Buffer& b : buffers_) {
      if (!b.buffer) continue;
      wgpuBufferDestroy(b.buffer);
      wgpuBufferRelease(b.buffer);
    }
    for (Texture& t : textures_) {
      if (!t.texture) continue;
      wgpuTextureViewRelease(t.view);
      wgpuTextureRelease(t.texture);
    }
    if (sampler_) wgpuSamplerRelease(sampler_);
    if (repeat_sampler_) wgpuSamplerRelease(repeat_sampler_);
    if (query_set_) wgpuQuerySetRelease(query_set_);
    if (resolve_) wgpuBufferRelease(resolve_);
    if (readback_) wgpuBufferRelease(readback_);
    if (surface_) wgpuSurfaceRelease(surface_);
    if (queue_) wgpuQueueRelease(queue_);
    if (device_) wgpuDeviceRelease(device_);
    if (adapter_) wgpuAdapterRelease(adapter_);
    if (instance_) wgpuInstanceRelease(instance_);
  }

  void attach(WGPUDevice device) {
    device_ = device;
    queue_ = wgpuDeviceGetQueue(device_);
    bc_ = wgpuDeviceHasFeature(device_, WGPUFeatureName_TextureCompressionBC);
    if (wgpuDeviceHasFeature(device_, WGPUFeatureName_TimestampQuery)) {
      WGPUQuerySetDescriptor qd = WGPU_QUERY_SET_DESCRIPTOR_INIT;
      qd.type = WGPUQueryType_Timestamp;
      qd.count = kMaxTimed * 2;
      query_set_ = wgpuDeviceCreateQuerySet(device_, &qd);
      WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
      bd.size = kMaxTimed * 2 * 8;
      bd.usage = WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc;
      resolve_ = wgpuDeviceCreateBuffer(device_, &bd);
      bd.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
      readback_ = wgpuDeviceCreateBuffer(device_, &bd);
      if (!query_set_ || !resolve_ || !readback_) query_set_ = nullptr;
    }
  }

  bool gpu_timers() const override { return query_set_ != nullptr; }

  // 이번 프레임에 잰 패스들의 타임스탬프를 버퍼로 풀어 읽기 시작한다. 읽기가 끝난 앞 프레임 결과를 돌려준다.
  std::vector<PassTiming> take_timings() override {
    if (query_set_ && !reading_ && !labels_.empty()) {
      const uint32_t n = uint32_t(labels_.size());
      WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, nullptr);
      wgpuCommandEncoderResolveQuerySet(enc, query_set_, 0, n * 2, resolve_, 0);
      wgpuCommandEncoderCopyBufferToBuffer(enc, resolve_, 0, readback_, 0, uint64_t(n) * 16);
      WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
      wgpuQueueSubmit(queue_, 1, &cb);
      wgpuCommandBufferRelease(cb);
      wgpuCommandEncoderRelease(enc);
      reading_ = true;
      reading_labels_ = std::exchange(labels_, {});
      WGPUBufferMapCallbackInfo info = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
      info.mode = WGPUCallbackMode_AllowSpontaneous;
      info.userdata1 = this;
      info.callback = [](WGPUMapAsyncStatus status, WGPUStringView, void* u1, void*) {
        auto* self = static_cast<WebGpuDevice*>(u1);
        self->reading_ = false;
        if (status != WGPUMapAsyncStatus_Success) return;
        const size_t n = self->reading_labels_.size();
        auto* t = static_cast<const uint64_t*>(wgpuBufferGetConstMappedRange(self->readback_, 0, n * 16));
        for (size_t i = 0; t && i < n; ++i)
          if (t[2 * i + 1] >= t[2 * i])
            self->ready_.push_back({self->reading_labels_[i], double(t[2 * i + 1] - t[2 * i]) * 1e-6});
        wgpuBufferUnmap(self->readback_);
        if (self->ready_.size() > 4096) self->ready_.clear();
      };
      wgpuBufferMapAsync(readback_, WGPUMapMode_Read, 0, size_t(n) * 16, info);
    }
    labels_.clear();
    return std::exchange(ready_, {});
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

  static uint64_t texture_bytes(const TextureDesc& d) {
    uint64_t n = 0;
    for (uint32_t i = 0; i < std::max(1u, d.mips); ++i) n += mip_bytes(d.format, d.width, d.height, i);
    return n * std::max(1u, d.depth);
  }

  TextureHandle create_texture(const TextureDesc& desc) override {
    if (!supports(desc.format)) {
      error_ = "create_texture: format not supported by this device";
      return {};
    }
    if (is_block_compressed(desc.format) && (desc.width % 4 || desc.height % 4)) {
      error_ = "create_texture: block-compressed size must be a multiple of 4";
      return {};
    }
    const bool volume = desc.depth > 1;
    if (volume && (is_depth(desc.format) || is_block_compressed(desc.format) || desc.mips > 1)) {
      error_ = "create_texture: 3D textures take a color format and one mip";
      return {};
    }
    if (desc.storage && !is_storage_format(desc.format)) {
      error_ = "create_texture: storage textures take RGBA8, RGBA16F, R32F or RGBA32F";
      return {};
    }
    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.usage = is_depth(desc.format)                 ? WGPUTextureUsage_RenderAttachment
               : is_block_compressed(desc.format) ? WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding
                                                  : WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc |
                                                        WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding;
    if (volume) td.usage = WGPUTextureUsage_CopySrc | WGPUTextureUsage_CopyDst | WGPUTextureUsage_TextureBinding;
    if (desc.storage) td.usage |= WGPUTextureUsage_StorageBinding;
    td.mipLevelCount = desc.mips > 1 ? desc.mips : 1;
    td.dimension = volume ? WGPUTextureDimension_3D : WGPUTextureDimension_2D;
    td.size = {desc.width, desc.height, volume ? desc.depth : 1};
    td.format = to_wgpu(desc.format);
    Texture t;
    t.desc = desc;
    t.texture = wgpuDeviceCreateTexture(device_, &td);
    if (!t.texture) {
      error_ = "wgpuDeviceCreateTexture";
      return {};
    }
    t.view = wgpuTextureCreateView(t.texture, nullptr);
    track_texture(texture_bytes(desc), true);
    textures_.push_back(t);
    return {static_cast<uint32_t>(textures_.size())};
  }

  void destroy_texture(TextureHandle handle) override {
    if (!handle.id || handle.id > textures_.size()) return;
    Texture& t = textures_[handle.id - 1];
    if (!t.texture) return;
    for (auto it = bind_groups_.begin(); it != bind_groups_.end();) {
      if (it->first.uses(handle.id)) {
        wgpuBindGroupRelease(it->second);
        it = bind_groups_.erase(it);
      } else {
        ++it;
      }
    }
    wgpuTextureViewRelease(t.view);
    wgpuTextureDestroy(t.texture);
    wgpuTextureRelease(t.texture);
    track_texture(texture_bytes(t.desc), false);
    t = Texture{};
  }

  // 캔버스를 rgba8unorm으로 설정하고 색 텍스처를 그대로 복사한다(형식이 같아 셰이더가 필요 없다).
  // 브라우저는 requestAnimationFrame이 돌아가면 알아서 보여 준다(wgpuSurfacePresent는 웹에서 쓰지 않는다).
  bool present(TextureHandle handle, uint32_t width, uint32_t height) override {
    if (canvas_selector_.empty()) {
      error_ = "present: device has no canvas";
      return false;
    }
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format)) {
      error_ = "present: bad color texture";
      return false;
    }
    if (width == 0 || height == 0) return true;
    if (!surface_) {
      WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvas = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
      canvas.selector = sv(canvas_selector_.c_str());
      WGPUSurfaceDescriptor sd = WGPU_SURFACE_DESCRIPTOR_INIT;
      sd.nextInChain = &canvas.chain;
      surface_ = wgpuInstanceCreateSurface(instance_, &sd);
      if (!surface_) {
        error_ = "wgpuInstanceCreateSurface (" + canvas_selector_ + ")";
        return false;
      }
    }
    if (width != surface_size_[0] || height != surface_size_[1]) {
      WGPUSurfaceConfiguration cfg = WGPU_SURFACE_CONFIGURATION_INIT;
      cfg.device = device_;
      cfg.format = WGPUTextureFormat_RGBA8Unorm;
      cfg.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopyDst;
      cfg.width = width;
      cfg.height = height;
      cfg.alphaMode = WGPUCompositeAlphaMode_Opaque;
      cfg.presentMode = WGPUPresentMode_Fifo;
      wgpuSurfaceConfigure(surface_, &cfg);
      surface_size_[0] = width;
      surface_size_[1] = height;
    }
    WGPUSurfaceTexture st = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(surface_, &st);
    if (!st.texture || (st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
                        st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal)) {
      if (st.texture) wgpuTextureRelease(st.texture);
      error_ = "wgpuSurfaceGetCurrentTexture";
      return false;
    }
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, nullptr);
    WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    src.texture = t->texture;
    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = st.texture;
    // 크기가 다르면 겹치는 부분만 복사한다(뷰어는 캔버스 크기에 맞춰 그린다).
    WGPUExtent3D extent{std::min(width, t->desc.width), std::min(height, t->desc.height), 1};
    wgpuCommandEncoderCopyTextureToTexture(enc, &src, &dst, &extent);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(queue_, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
    wgpuTextureRelease(st.texture);
    return true;
  }

  void when_done(void (*done)(void*), void* user) override {
    WGPUQueueWorkDoneCallbackInfo info = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
    info.mode = WGPUCallbackMode_AllowSpontaneous;
    info.userdata1 = reinterpret_cast<void*>(done);
    info.userdata2 = user;
    info.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void* u1, void* u2) { reinterpret_cast<void (*)(void*)>(u1)(u2); };
    wgpuQueueOnSubmittedWorkDone(queue_, info);
  }

  void set_canvas(std::string selector) { canvas_selector_ = std::move(selector); }

  BufferHandle create_buffer(const BufferDesc& desc, std::span<const uint8_t> initial) override {
    if (desc.size == 0 || initial.size() > desc.size) {
      error_ = "create_buffer: bad size";
      return {};
    }
    Buffer b;
    b.desc = desc;
    b.desc.size = (desc.size + 3) & ~uint64_t(3);
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.size = b.desc.size;
    bd.usage = WGPUBufferUsage_CopyDst;
    if (desc.usage & BufferUsage::Vertex) bd.usage |= WGPUBufferUsage_Vertex;
    if (desc.usage & BufferUsage::Index) bd.usage |= WGPUBufferUsage_Index;
    if (desc.usage & BufferUsage::Uniform) bd.usage |= WGPUBufferUsage_Uniform;
    if (desc.usage & BufferUsage::Storage) bd.usage |= WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc;
    if (desc.usage & BufferUsage::Indirect) bd.usage |= WGPUBufferUsage_Indirect;
    b.buffer = wgpuDeviceCreateBuffer(device_, &bd);
    if (!b.buffer) {
      error_ = "wgpuDeviceCreateBuffer";
      return {};
    }
    if (!initial.empty()) {
      // writeBuffer 크기는 4의 배수여야 해서 끝을 0으로 채워 보낸다.
      std::vector<uint8_t> padded(initial.begin(), initial.end());
      padded.resize((padded.size() + 3) & ~size_t(3), 0);
      wgpuQueueWriteBuffer(queue_, b.buffer, 0, padded.data(), padded.size());
    }
    track_buffer(b.desc.size, true);
    buffers_.push_back(b);
    return {static_cast<uint32_t>(buffers_.size())};
  }

  void destroy_buffer(BufferHandle handle) override {
    Buffer* b = buffer(handle);
    if (!b) return;
    for (auto it = bind_groups_.begin(); it != bind_groups_.end();) {
      if (it->first.uses_buffer(handle.id)) {
        wgpuBindGroupRelease(it->second);
        it = bind_groups_.erase(it);
      } else {
        ++it;
      }
    }
    wgpuBufferDestroy(b->buffer);
    wgpuBufferRelease(b->buffer);
    track_buffer(b->desc.size, false);
    *b = Buffer{};
  }

  void write_buffer(BufferHandle handle, uint64_t offset, std::span<const uint8_t> bytes) override {
    Buffer* b = buffer(handle);
    if (!b || offset % 4 || bytes.size() % 4 || offset + bytes.size() > b->desc.size) {
      error_ = "write_buffer: bad buffer or range";
      return;
    }
    wgpuQueueWriteBuffer(queue_, b->buffer, offset, bytes.data(), bytes.size());
  }

  bool write_texture(TextureHandle handle, std::span<const uint8_t> rgba) override {
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format) || is_block_compressed(t->desc.format)) {
      error_ = "write_texture: bad texture";
      return false;
    }
    const uint32_t bpp = bytes_per_pixel(t->desc.format);
    const uint32_t layers = t->desc.depth > 1 ? t->desc.depth : 1;
    if (rgba.size() != size_t(t->desc.width) * t->desc.height * layers * bpp) {
      error_ = "write_texture: size must be width*height*depth*bytes_per_pixel";
      return false;
    }
    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = t->texture;
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = t->desc.width * bpp;  // writeTexture는 256 정렬이 필요 없다
    layout.rowsPerImage = t->desc.height;
    WGPUExtent3D extent{t->desc.width, t->desc.height, layers};
    wgpuQueueWriteTexture(queue_, &dst, rgba.data(), rgba.size(), &layout, &extent);
    return true;
  }

  bool supports(Format f) const override { return !is_block_compressed(f) || bc_; }

  bool upload_texture(TextureHandle handle, std::span<const std::span<const uint8_t>> levels) override {
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) {
      error_ = "upload_texture: bad texture";
      return false;
    }
    const uint32_t mips = t->desc.mips > 1 ? t->desc.mips : 1;
    if (levels.empty() || levels.size() > mips) {
      error_ = "upload_texture: level count";
      return false;
    }
    const bool bc = is_block_compressed(t->desc.format);
    for (uint32_t i = 0; i < levels.size(); ++i) {
      if (levels[i].size() != mip_bytes(t->desc.format, t->desc.width, t->desc.height, i)) {
        error_ = "upload_texture: level " + std::to_string(i) + " size";
        return false;
      }
      const uint32_t w = mip_size(t->desc.width, i), h = mip_size(t->desc.height, i);
      WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
      dst.texture = t->texture;
      dst.mipLevel = i;
      WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
      // 압축 꼴: 줄은 블록 한 줄, 복사 크기는 블록 단위로 올린 물리 크기
      const uint32_t bw = bc ? (w + 3) / 4 : w, bh = bc ? (h + 3) / 4 : h;
      layout.bytesPerRow = bw * (bc ? block_bytes(t->desc.format) : bytes_per_pixel(t->desc.format));
      layout.rowsPerImage = bh;
      WGPUExtent3D extent{bc ? bw * 4 : w, bc ? bh * 4 : h, 1};
      wgpuQueueWriteTexture(queue_, &dst, levels[i].data(), levels[i].size(), &layout, &extent);
    }
    return true;
  }

  void check_shader(const ShaderBlob& shader, ShaderCheckCallback done) override {
    if (!shader.wgsl) {
      done(false, "WGSL이 없음", 0);
      return;
    }
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = WGPUStringView{shader.wgsl, shader.wgsl_size};
    WGPUShaderModuleDescriptor smd = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    smd.nextInChain = &wgsl.chain;
    smd.label = sv(shader.name);
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device_, &smd);
    auto* cb = new ShaderCheckCallback(std::move(done));
    WGPUCompilationInfoCallbackInfo info = WGPU_COMPILATION_INFO_CALLBACK_INFO_INIT;
    info.mode = WGPUCallbackMode_AllowSpontaneous;
    info.callback = [](WGPUCompilationInfoRequestStatus status, WGPUCompilationInfo const* ci, void* u1, void* u2) {
      std::unique_ptr<ShaderCheckCallback> f(static_cast<ShaderCheckCallback*>(u1));
      wgpuShaderModuleRelease(static_cast<WGPUShaderModule>(u2));
      if (status != WGPUCompilationInfoRequestStatus_Success || !ci) {
        (*f)(false, "셰이더 컴파일 정보를 받지 못함", 0);
        return;
      }
      for (size_t i = 0; i < ci->messageCount; ++i) {
        const WGPUCompilationMessage& m = ci->messages[i];
        if (m.type != WGPUCompilationMessageType_Error) continue;
        std::string msg = m.message.data ? std::string(m.message.data, m.message.length == WGPU_STRLEN
                                                                            ? std::strlen(m.message.data)
                                                                            : m.message.length)
                                         : std::string("오류");
        (*f)(false, std::move(msg), uint32_t(m.lineNum));
        return;
      }
      (*f)(true, {}, 0);
    };
    info.userdata1 = cb;
    info.userdata2 = module;
    wgpuShaderModuleGetCompilationInfo(module, info);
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
    target.writeMask = WGPUColorWriteMask(desc.write_mask);  // 칸 순서가 같다 (r 1, g 2, b 4, a 8)
    WGPUBlendState blend = WGPU_BLEND_STATE_INIT;
    const Blend mode = desc.effective_blend();
    if (mode != Blend::Off) {
      blend.color.operation = WGPUBlendOperation_Add;
      blend.alpha.operation = WGPUBlendOperation_Add;
      if (mode == Blend::Add) {
        blend.color.srcFactor = blend.color.dstFactor = WGPUBlendFactor_One;
        blend.alpha.srcFactor = blend.alpha.dstFactor = WGPUBlendFactor_One;
      } else if (mode == Blend::Multiply) {
        blend.color.srcFactor = WGPUBlendFactor_Dst;
        blend.color.dstFactor = WGPUBlendFactor_Zero;
        blend.alpha.srcFactor = WGPUBlendFactor_Zero;
        blend.alpha.dstFactor = WGPUBlendFactor_One;
      } else {
        blend.color.srcFactor = WGPUBlendFactor_SrcAlpha;
        blend.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
        blend.alpha.srcFactor = mode == Blend::Over ? WGPUBlendFactor_Zero : WGPUBlendFactor_One;
        blend.alpha.dstFactor = mode == Blend::Over ? WGPUBlendFactor_One : WGPUBlendFactor_OneMinusSrcAlpha;
      }
      target.blend = &blend;
    }
    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    fragment.entryPoint = sv(desc.fragment_entry);
    fragment.targetCount = 1;
    fragment.targets = &target;
    WGPURenderPipelineDescriptor rpd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    rpd.label = sv(desc.shader->name);
    rpd.vertex.module = module;
    rpd.vertex.entryPoint = sv(desc.vertex_entry);
    rpd.fragment = &fragment;
    WGPUVertexAttribute attrs[2][4];
    WGPUVertexBufferLayout vbl[2] = {WGPU_VERTEX_BUFFER_LAYOUT_INIT, WGPU_VERTEX_BUFFER_LAYOUT_INIT};
    if (desc.vertex.stride > 0) {
      const size_t slots = desc.instance.stride > 0 ? 2 : 1;
      for (size_t slot = 0; slot < slots; ++slot) {
        const VertexLayout& l = slot ? desc.instance : desc.vertex;
        const size_t n = l.attribute_count < 4 ? l.attribute_count : 4;
        for (size_t i = 0; i < n; ++i) {
          attrs[slot][i] = WGPU_VERTEX_ATTRIBUTE_INIT;
          attrs[slot][i].format = to_wgpu(l.attributes[i].format);
          attrs[slot][i].offset = l.attributes[i].offset;
          attrs[slot][i].shaderLocation = l.attributes[i].location;
        }
        vbl[slot].stepMode = slot ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
        vbl[slot].arrayStride = l.stride;
        vbl[slot].attributeCount = n;
        vbl[slot].attributes = attrs[slot];
      }
      rpd.vertex.bufferCount = slots;
      rpd.vertex.buffers = vbl;
    }
    rpd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
    rpd.primitive.frontFace = WGPUFrontFace_CCW;
    rpd.primitive.cullMode = desc.cull == CullMode::Back ? WGPUCullMode_Back : WGPUCullMode_None;
    WGPUDepthStencilState ds = WGPU_DEPTH_STENCIL_STATE_INIT;
    if (desc.depth_format != Format::Undefined) {
      ds.format = to_wgpu(desc.depth_format);
      ds.depthWriteEnabled = desc.depth_write ? WGPUOptionalBool_True : WGPUOptionalBool_False;
      ds.depthCompare = to_wgpu(desc.depth_compare);
      rpd.depthStencil = &ds;
    }
    Pipeline p;
    p.uniform_size = desc.uniform_size;
    p.has_vertices = desc.vertex.stride > 0;
    p.has_instances = p.has_vertices && desc.instance.stride > 0;
    p.textures = desc.texture_count();
    p.frame_size = desc.frame_uniform_size;
    p.repeat = desc.repeat;
    p.storage = desc.storage;
    if ((p.textures && !desc.uniform_size) || p.textures > kMaxTextures || (p.frame_size && !p.textures) ||
        p.frame_size > kMaxFrameUniform || (p.storage && !p.frame_size)) {
      wgpuShaderModuleRelease(module);
      error_ = "pipeline: texture needs a uniform block (at most 10 textures; frame block needs textures, <= 16 KiB; "
               "storage needs a frame block)";
      return {};
    }
    WGPUPipelineLayout layout = nullptr;
    if (desc.uniform_size) {
      // 두 백엔드가 같은 규칙을 쓰도록 배치를 직접 정한다: group 0 binding 0, 동적 오프셋.
      // 텍스처를 쓰면 binding 1 텍스처, binding 2 샘플러, 더 쓰면 binding 3~7 텍스처, 프레임 유니폼은 binding 8.
      WGPUBindGroupLayoutEntry entries[kMaxTextures + 3 + kStorageBuffers];
      for (auto& e : entries) e = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
      entries[0].binding = 0;
      entries[0].visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
      entries[0].buffer.type = WGPUBufferBindingType_Uniform;
      entries[0].buffer.hasDynamicOffset = WGPU_TRUE;
      entries[0].buffer.minBindingSize = desc.uniform_size;
      entries[1].binding = 2;
      entries[1].visibility = WGPUShaderStage_Fragment;
      entries[1].sampler.type = WGPUSamplerBindingType_Filtering;
      for (uint32_t i = 0; i < p.textures; ++i) {
        WGPUBindGroupLayoutEntry& e = entries[2 + i];
        e.binding = texture_binding(i);
        e.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
        e.texture.sampleType = WGPUTextureSampleType_Float;
        e.texture.viewDimension = WGPUTextureViewDimension_2D;
      }
      uint32_t count = p.textures ? 2 + p.textures : 1;
      if (p.frame_size) {
        WGPUBindGroupLayoutEntry& e = entries[count++];
        e.binding = 8;
        e.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
        e.buffer.type = WGPUBufferBindingType_Uniform;
        e.buffer.minBindingSize = p.frame_size;
      }
      if (p.storage)
        for (uint32_t i = 0; i < kStorageBuffers; ++i) {
          WGPUBindGroupLayoutEntry& e = entries[count++];
          e.binding = 9 + i;
          e.visibility = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
          e.buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        }
      WGPUBindGroupLayoutDescriptor bgld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
      bgld.entryCount = count;
      bgld.entries = entries;
      p.uniform_layout = wgpuDeviceCreateBindGroupLayout(device_, &bgld);
      WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
      pld.bindGroupLayoutCount = 1;
      pld.bindGroupLayouts = &p.uniform_layout;
      layout = wgpuDeviceCreatePipelineLayout(device_, &pld);
      rpd.layout = layout;
    }
    p.pipeline = wgpuDeviceCreateRenderPipeline(device_, &rpd);
    wgpuShaderModuleRelease(module);
    if (layout) wgpuPipelineLayoutRelease(layout);
    if (!p.pipeline) {
      if (p.uniform_layout) wgpuBindGroupLayoutRelease(p.uniform_layout);
      error_ = "wgpuDeviceCreateRenderPipeline";
      return {};
    }
    pipelines_.push_back(p);
    return {static_cast<uint32_t>(pipelines_.size())};
  }

  void render(const PassDesc& pass, std::span<const Draw> draws) override {
    Texture* t = texture(pass.color);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) {
      error_ = "render: bad color texture";
      return;
    }
    count(draws);
    Texture* depth = pass.depth.id ? texture(pass.depth) : nullptr;
    if (pass.depth.id && (!depth || !is_depth(depth->desc.format) || depth->desc.width != t->desc.width ||
                          depth->desc.height != t->desc.height)) {
      error_ = "render: bad depth texture";
      return;
    }
    // 바인드 그룹은 패스 전에 준비한다(실패하면 아무것도 제출하지 않는다).
    std::vector<WGPUBindGroup> groups(draws.size(), nullptr);
    for (size_t i = 0; i < draws.size(); ++i) {
      Pipeline* p = pipeline(draws[i].pipeline);
      if (!p || !p->uniform_size) continue;
      for (uint32_t k = 0; k < p->textures; ++k) {
        Texture* st = texture(k == 0 ? draws[i].texture : draws[i].more[k - 1]);
        if (!st || is_depth(st->desc.format) || st == t || st->desc.depth > 1) {
          error_ = "render: draw needs 2D color textures that are not the pass target";
          return;
        }
      }
      groups[i] = bind_group(draws[i], *p);
      if (!groups[i]) return;
    }
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, nullptr);
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = t->view;
    color.loadOp = pass.load ? WGPULoadOp_Load : WGPULoadOp_Clear;
    color.storeOp = WGPUStoreOp_Store;
    color.clearValue = {pass.clear[0], pass.clear[1], pass.clear[2], pass.clear[3]};
    WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rp.colorAttachmentCount = 1;
    rp.colorAttachments = &color;
    WGPURenderPassDepthStencilAttachment depth_info = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
    if (depth) {
      depth_info.view = depth->view;
      depth_info.depthLoadOp = pass.load_depth ? WGPULoadOp_Load : WGPULoadOp_Clear;
      depth_info.depthStoreOp = pass.keep_depth ? WGPUStoreOp_Store : WGPUStoreOp_Discard;
      depth_info.depthClearValue = pass.clear_depth;
      rp.depthStencilAttachment = &depth_info;
    }
    WGPUPassTimestampWrites stamps = WGPU_PASS_TIMESTAMP_WRITES_INIT;
    if (query_set_ && !reading_ && labels_.size() < kMaxTimed) {
      stamps.querySet = query_set_;
      stamps.beginningOfPassWriteIndex = uint32_t(labels_.size() * 2);
      stamps.endOfPassWriteIndex = uint32_t(labels_.size() * 2 + 1);
      rp.timestampWrites = &stamps;
      labels_.push_back(pass.label ? pass.label : "pass");
    }
    WGPURenderPassEncoder pe = wgpuCommandEncoderBeginRenderPass(enc, &rp);
    bool clipped = false;
    for (size_t i = 0; i < draws.size(); ++i) {
      const Draw& d = draws[i];
      Pipeline* p = pipeline(d.pipeline);
      if (!p) continue;
      Buffer* vb = p->has_vertices ? buffer(d.vertices) : nullptr;
      if (p->has_vertices && !vb) continue;
      Buffer* inst = p->has_instances ? buffer(d.instance_data) : nullptr;
      if (p->has_instances && !inst) continue;
      if (d.clip) {
        int64_t x0 = std::max<int64_t>(d.clip_rect.x, 0), y0 = std::max<int64_t>(d.clip_rect.y, 0);
        int64_t x1 = std::min<int64_t>(int64_t(d.clip_rect.x) + d.clip_rect.width, t->desc.width);
        int64_t y1 = std::min<int64_t>(int64_t(d.clip_rect.y) + d.clip_rect.height, t->desc.height);
        if (x1 <= x0 || y1 <= y0) continue;  // 보이는 곳이 없다
        wgpuRenderPassEncoderSetScissorRect(pe, uint32_t(x0), uint32_t(y0), uint32_t(x1 - x0), uint32_t(y1 - y0));
        clipped = true;
      } else if (clipped) {
        wgpuRenderPassEncoderSetScissorRect(pe, 0, 0, t->desc.width, t->desc.height);
        clipped = false;
      }
      wgpuRenderPassEncoderSetPipeline(pe, p->pipeline);
      if (groups[i]) wgpuRenderPassEncoderSetBindGroup(pe, 0, groups[i], 1, &d.uniform_offset);
      if (vb) wgpuRenderPassEncoderSetVertexBuffer(pe, 0, vb->buffer, 0, WGPU_WHOLE_SIZE);
      if (inst) wgpuRenderPassEncoderSetVertexBuffer(pe, 1, inst->buffer, d.instance_offset, WGPU_WHOLE_SIZE);
      Buffer* args = d.indirect.id ? buffer(d.indirect) : nullptr;
      if (d.indirect.id && (!args || !(args->desc.usage & BufferUsage::Indirect) || d.indirect_offset % 4)) continue;
      if (Buffer* ib = d.indices.id ? buffer(d.indices) : nullptr) {
        wgpuRenderPassEncoderSetIndexBuffer(pe, ib->buffer, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE);
        if (args)
          wgpuRenderPassEncoderDrawIndexedIndirect(pe, args->buffer, d.indirect_offset);
        else
          wgpuRenderPassEncoderDrawIndexed(pe, d.count, d.instances, d.first_index, d.base_vertex, 0);
      } else if (args) {
        wgpuRenderPassEncoderDrawIndirect(pe, args->buffer, d.indirect_offset);
      } else {
        wgpuRenderPassEncoderDraw(pe, d.count, d.instances, 0, 0);
      }
    }
    wgpuRenderPassEncoderEnd(pe);
    wgpuRenderPassEncoderRelease(pe);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(queue_, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
  }

  PipelineHandle create_compute_pipeline(const ComputePipelineDesc& desc) override {
    if (!desc.shader || !desc.shader->wgsl) {
      error_ = "compute pipeline: shader has no WGSL";
      return {};
    }
    if (desc.textures > kComputeTextures || desc.buffers > kComputeBuffers || desc.images > kComputeImages) {
      error_ = "compute pipeline: too many textures, buffers or images";
      return {};
    }
    for (uint32_t i = 0; i < desc.images; ++i)
      if (!is_storage_format(desc.image_format[i])) {
        error_ = "compute pipeline: image format must be RGBA8, RGBA16F, R32F or RGBA32F";
        return {};
      }
    // 바인딩 배치는 device.hpp의 ComputePipelineDesc 설명과 같다 (Vulkan과 같은 규칙)
    WGPUBindGroupLayoutEntry e[2 + kComputeTextures + kComputeBuffers + kComputeImages];
    for (auto& x : e) x = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
    uint32_t n = 0;
    if (desc.uniform_size) {
      e[n].binding = 0;
      e[n].visibility = WGPUShaderStage_Compute;
      e[n].buffer.type = WGPUBufferBindingType_Uniform;
      e[n].buffer.hasDynamicOffset = WGPU_TRUE;
      e[n].buffer.minBindingSize = desc.uniform_size;
      ++n;
    }
    if (desc.textures) {
      e[n].binding = 1;
      e[n].visibility = WGPUShaderStage_Compute;
      e[n].sampler.type = WGPUSamplerBindingType_Filtering;
      ++n;
    }
    for (uint32_t i = 0; i < desc.textures; ++i, ++n) {
      e[n].binding = 2 + i;
      e[n].visibility = WGPUShaderStage_Compute;
      e[n].texture.sampleType = WGPUTextureSampleType_Float;
      e[n].texture.viewDimension = desc.texture_3d[i] ? WGPUTextureViewDimension_3D : WGPUTextureViewDimension_2D;
    }
    for (uint32_t i = 0; i < desc.buffers; ++i, ++n) {
      e[n].binding = 6 + i;
      e[n].visibility = WGPUShaderStage_Compute;
      e[n].buffer.type = WGPUBufferBindingType_Storage;
    }
    for (uint32_t i = 0; i < desc.images; ++i, ++n) {
      e[n].binding = 10 + i;
      e[n].visibility = WGPUShaderStage_Compute;
      e[n].storageTexture.access = WGPUStorageTextureAccess_WriteOnly;
      e[n].storageTexture.format = to_wgpu(desc.image_format[i]);
      e[n].storageTexture.viewDimension =
          desc.image_3d[i] ? WGPUTextureViewDimension_3D : WGPUTextureViewDimension_2D;
    }
    ComputePipeline cp;
    cp.desc = desc;
    WGPUBindGroupLayoutDescriptor bgld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    bgld.entryCount = n;
    bgld.entries = e;
    cp.layout = wgpuDeviceCreateBindGroupLayout(device_, &bgld);
    WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    pld.bindGroupLayoutCount = 1;
    pld.bindGroupLayouts = &cp.layout;
    WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(device_, &pld);
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = WGPUStringView{desc.shader->wgsl, desc.shader->wgsl_size};
    WGPUShaderModuleDescriptor smd = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    smd.nextInChain = &wgsl.chain;
    smd.label = sv(desc.shader->name);
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(device_, &smd);
    WGPUComputePipelineDescriptor cpd = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
    cpd.label = sv(desc.shader->name);
    cpd.layout = layout;
    cpd.compute.module = module;
    cpd.compute.entryPoint = sv(desc.entry);
    cp.pipeline = wgpuDeviceCreateComputePipeline(device_, &cpd);
    wgpuShaderModuleRelease(module);
    wgpuPipelineLayoutRelease(layout);
    if (!cp.pipeline) {
      wgpuBindGroupLayoutRelease(cp.layout);
      error_ = "wgpuDeviceCreateComputePipeline";
      return {};
    }
    compute_pipelines_.push_back(cp);
    return {kComputeBit | static_cast<uint32_t>(compute_pipelines_.size())};
  }

  void compute(std::span<const Dispatch> dispatches, const char* label) override {
    count(dispatches);
    std::vector<WGPUBindGroup> groups(dispatches.size(), nullptr);
    auto release = [&] {
      for (WGPUBindGroup g : groups)
        if (g) wgpuBindGroupRelease(g);
    };
    for (size_t i = 0; i < dispatches.size(); ++i) {
      ComputePipeline* cp = compute_pipeline(dispatches[i].pipeline);
      if (!cp) {
        release();
        error_ = "compute: bad pipeline";
        return;
      }
      groups[i] = compute_group(dispatches[i], *cp);
      if (!groups[i]) {
        release();
        return;
      }
    }
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, nullptr);
    WGPUComputePassDescriptor cpd = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
    WGPUPassTimestampWrites stamps = WGPU_PASS_TIMESTAMP_WRITES_INIT;
    if (query_set_ && !reading_ && labels_.size() < kMaxTimed) {
      stamps.querySet = query_set_;
      stamps.beginningOfPassWriteIndex = uint32_t(labels_.size() * 2);
      stamps.endOfPassWriteIndex = uint32_t(labels_.size() * 2 + 1);
      cpd.timestampWrites = &stamps;
      labels_.push_back(label ? label : "compute");
    }
    // 한 계산 패스 안에서도 디스패치마다 쓰임 범위가 따로라서 앞 디스패치가 쓴 것을 뒤가 읽을 수 있다
    WGPUComputePassEncoder pe = wgpuCommandEncoderBeginComputePass(enc, &cpd);
    for (size_t i = 0; i < dispatches.size(); ++i) {
      const Dispatch& d = dispatches[i];
      ComputePipeline& cp = *compute_pipeline(d.pipeline);
      wgpuComputePassEncoderSetPipeline(pe, cp.pipeline);
      wgpuComputePassEncoderSetBindGroup(pe, 0, groups[i], cp.desc.uniform_size ? 1 : 0, &d.uniform_offset);
      if (Buffer* args = d.indirect.id ? buffer(d.indirect) : nullptr)
        wgpuComputePassEncoderDispatchWorkgroupsIndirect(pe, args->buffer, d.indirect_offset);
      else
        wgpuComputePassEncoderDispatchWorkgroups(pe, d.x, d.y, d.z);
    }
    wgpuComputePassEncoderEnd(pe);
    wgpuComputePassEncoderRelease(pe);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(queue_, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
    release();
  }

  void read_buffer(BufferHandle handle, uint64_t offset, uint64_t size, ReadCallback done) override {
    Buffer* b = buffer(handle);
    if (!b || !(b->desc.usage & BufferUsage::Storage) || offset % 4 || size % 4 || offset + size > b->desc.size) {
      error_ = "read_buffer: needs a storage buffer and a 4-byte aligned range";
      done(false, {});
      return;
    }
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
    bd.size = size;
    WGPUBuffer staging = wgpuDeviceCreateBuffer(device_, &bd);
    if (!staging) {
      done(false, {});
      return;
    }
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device_, nullptr);
    wgpuCommandEncoderCopyBufferToBuffer(enc, b->buffer, offset, staging, 0, size);
    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(queue_, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuCommandEncoderRelease(enc);
    struct Pending {
      WGPUBuffer buffer;
      uint64_t size;
      ReadCallback done;
    };
    auto* p = new Pending{staging, size, std::move(done)};
    WGPUBufferMapCallbackInfo info = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    info.mode = WGPUCallbackMode_AllowSpontaneous;
    info.userdata1 = p;
    info.callback = [](WGPUMapAsyncStatus status, WGPUStringView message, void* u1, void*) {
      auto* p = static_cast<Pending*>(u1);
      if (status != WGPUMapAsyncStatus_Success) {
        std::fprintf(stderr, "[webgpu] 버퍼 읽기 실패: %s\n", str(message).c_str());
        p->done(false, {});
      } else {
        auto* bytes = static_cast<const uint8_t*>(wgpuBufferGetConstMappedRange(p->buffer, 0, size_t(p->size)));
        std::vector<uint8_t> copy(bytes, bytes + p->size);
        wgpuBufferUnmap(p->buffer);
        p->done(true, copy);
      }
      wgpuBufferRelease(p->buffer);
      delete p;
    };
    wgpuBufferMapAsync(staging, WGPUMapMode_Read, 0, size_t(size), info);
  }

  void read_texture(TextureHandle handle, ReadCallback done) override {
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) {
      done(false, {});
      return;
    }
    // 복사 줄 간격은 256바이트 배수여야 한다. 읽은 뒤 빈칸 없이 다시 붙인다.
    const uint32_t row = t->desc.width * bytes_per_pixel(t->desc.format);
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
  Texture* texture(TextureHandle h) {
    return h.id && h.id <= textures_.size() && textures_[h.id - 1].texture ? &textures_[h.id - 1] : nullptr;
  }
  Buffer* buffer(BufferHandle h) {
    return h.id && h.id <= buffers_.size() && buffers_[h.id - 1].buffer ? &buffers_[h.id - 1] : nullptr;
  }
  Pipeline* pipeline(PipelineHandle h) {
    return h.id && h.id <= pipelines_.size() ? &pipelines_[h.id - 1] : nullptr;
  }

  ComputePipeline* compute_pipeline(PipelineHandle h) {
    if (!(h.id & kComputeBit)) return nullptr;
    const uint32_t i = h.id & ~kComputeBit;
    return i && i <= compute_pipelines_.size() ? &compute_pipelines_[i - 1] : nullptr;
  }

  // 디스패치 하나의 바인드 그룹 (부르는 쪽이 제출 뒤 놓는다)
  WGPUBindGroup compute_group(const Dispatch& d, const ComputePipeline& cp) {
    const ComputePipelineDesc& pd = cp.desc;
    WGPUBindGroupEntry e[2 + kComputeTextures + kComputeBuffers + kComputeImages];
    for (auto& x : e) x = WGPU_BIND_GROUP_ENTRY_INIT;
    uint32_t n = 0;
    if (pd.uniform_size) {
      Buffer* ub = buffer(d.uniforms);
      if (!ub || !(ub->desc.usage & BufferUsage::Uniform) || pd.uniform_size > ub->desc.size) {
        error_ = "compute: dispatch needs a uniform buffer";
        return nullptr;
      }
      e[n].binding = 0;
      e[n].buffer = ub->buffer;
      e[n].size = pd.uniform_size;
      ++n;
    }
    if (pd.textures) {
      WGPUSampler& sampler = pd.repeat ? compute_repeat_sampler_ : compute_sampler_;
      if (!sampler) {
        WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
        sd.magFilter = WGPUFilterMode_Linear;
        sd.minFilter = WGPUFilterMode_Linear;
        sd.mipmapFilter = WGPUMipmapFilterMode_Linear;
        if (pd.repeat) sd.addressModeU = sd.addressModeV = sd.addressModeW = WGPUAddressMode_Repeat;
        sampler = wgpuDeviceCreateSampler(device_, &sd);
      }
      e[n].binding = 1;
      e[n].sampler = sampler;
      ++n;
    }
    for (uint32_t i = 0; i < pd.textures; ++i, ++n) {
      Texture* t = texture(d.textures[i]);
      if (!t || is_depth(t->desc.format) || !is_filterable(t->desc.format) || (t->desc.depth > 1) != pd.texture_3d[i]) {
        error_ = "compute: texture " + std::to_string(i) + " missing, unfilterable or wrong dimension";
        return nullptr;
      }
      e[n].binding = 2 + i;
      e[n].textureView = t->view;
    }
    for (uint32_t i = 0; i < pd.buffers; ++i, ++n) {
      Buffer* sb = buffer(d.buffers[i]);
      if (!sb || !(sb->desc.usage & BufferUsage::Storage)) {
        error_ = "compute: buffer " + std::to_string(i) + " is not a storage buffer";
        return nullptr;
      }
      e[n].binding = 6 + i;
      e[n].buffer = sb->buffer;
      e[n].size = sb->desc.size;
    }
    for (uint32_t i = 0; i < pd.images; ++i, ++n) {
      Texture* t = texture(d.images[i]);
      if (!t || !t->desc.storage || t->desc.format != pd.image_format[i] || (t->desc.depth > 1) != pd.image_3d[i]) {
        error_ = "compute: image " + std::to_string(i) + " is not a storage texture of the declared format";
        return nullptr;
      }
      for (uint32_t k = 0; k < pd.textures; ++k)
        if (d.textures[k].id == d.images[i].id) {
          error_ = "compute: a texture cannot be read and written in the same dispatch";
          return nullptr;
        }
      e[n].binding = 10 + i;
      e[n].textureView = t->view;
    }
    if (d.indirect.id) {
      Buffer* ab = buffer(d.indirect);
      if (!ab || !(ab->desc.usage & BufferUsage::Indirect) || d.indirect_offset % 4) {
        error_ = "compute: bad indirect buffer";
        return nullptr;
      }
    }
    WGPUBindGroupDescriptor bgd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgd.layout = cp.layout;
    bgd.entryCount = n;
    bgd.entries = e;
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(device_, &bgd);
    if (!group) error_ = "wgpuDeviceCreateBindGroup (compute)";
    return group;
  }

  // (파이프라인, 버퍼, 텍스처들)마다 바인드 그룹 하나. 동적 오프셋으로 블록을 고른다.
  WGPUBindGroup bind_group(const Draw& d, const Pipeline& p) {
    Buffer* b = buffer(d.uniforms);
    if (!b || !(b->desc.usage & BufferUsage::Uniform) || p.uniform_size > b->desc.size) {
      error_ = "render: draw needs a uniform buffer";
      return nullptr;
    }
    Buffer* fb = p.frame_size ? buffer(d.frame_uniforms) : nullptr;
    if (p.frame_size && (!fb || !(fb->desc.usage & BufferUsage::Uniform) || p.frame_size > fb->desc.size)) {
      error_ = "render: draw needs a frame uniform buffer";
      return nullptr;
    }
    Buffer* sbuf[kStorageBuffers] = {};
    if (p.storage)
      for (uint32_t i = 0; i < kStorageBuffers; ++i) {
        sbuf[i] = buffer(d.storage[i]);
        if (!sbuf[i] || !(sbuf[i]->desc.usage & BufferUsage::Storage)) {
          error_ = "render: draw needs storage buffers";
          return nullptr;
        }
      }
    GroupKey key;
    if (p.storage)
      for (uint32_t i = 0; i < kStorageBuffers; ++i) key.storage[i] = d.storage[i].id;
    key.pipeline = d.pipeline.id;
    key.buffer = d.uniforms.id;
    key.frame = fb ? d.frame_uniforms.id : 0;
    for (uint32_t i = 0; i < p.textures; ++i) key.textures[i] = (i == 0 ? d.texture : d.more[i - 1]).id;
    if (auto it = bind_groups_.find(key); it != bind_groups_.end()) return it->second;
    WGPUBindGroupEntry entries[kMaxTextures + 3 + kStorageBuffers];
    for (auto& e : entries) e = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[0].binding = 0;
    entries[0].buffer = b->buffer;
    entries[0].offset = 0;
    entries[0].size = p.uniform_size;
    if (p.textures) {
      WGPUSampler& sampler = p.repeat ? repeat_sampler_ : sampler_;
      if (!sampler) {
        WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
        sd.magFilter = WGPUFilterMode_Linear;
        sd.minFilter = WGPUFilterMode_Linear;
        sd.mipmapFilter = WGPUMipmapFilterMode_Linear;  // 밉이 하나뿐이면 늘 0단계
        if (p.repeat) {
          sd.addressModeU = sd.addressModeV = sd.addressModeW = WGPUAddressMode_Repeat;
          sd.maxAnisotropy = 8;  // 재질 그림: 비스듬한 바닥이 흐려지지 않게
        }
        sampler = wgpuDeviceCreateSampler(device_, &sd);  // 기본 주소 모드는 가장자리 고정
      }
      entries[1].binding = 2;
      entries[1].sampler = sampler;
      for (uint32_t i = 0; i < p.textures; ++i) {
        entries[2 + i].binding = texture_binding(i);
        entries[2 + i].textureView = texture({key.textures[i]})->view;
      }
    }
    WGPUBindGroupDescriptor bgd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgd.layout = p.uniform_layout;
    uint32_t count = p.textures ? 2 + p.textures : 1;
    if (fb) {
      entries[count].binding = 8;
      entries[count].buffer = fb->buffer;
      entries[count].offset = 0;
      entries[count].size = p.frame_size;
      ++count;
    }
    if (p.storage)
      for (uint32_t i = 0; i < kStorageBuffers; ++i) {
        entries[count].binding = 9 + i;
        entries[count].buffer = sbuf[i]->buffer;
        entries[count].offset = 0;
        entries[count].size = sbuf[i]->desc.size;
        ++count;
      }
    bgd.entryCount = count;
    bgd.entries = entries;
    WGPUBindGroup group = wgpuDeviceCreateBindGroup(device_, &bgd);
    if (!group) {
      error_ = "wgpuDeviceCreateBindGroup";
      return nullptr;
    }
    bind_groups_[key] = group;
    return group;
  }

  WGPUInstance instance_ = nullptr;
  WGPUSurface surface_ = nullptr;
  std::string canvas_selector_;
  uint32_t surface_size_[2] = {0, 0};
  WGPUAdapter adapter_ = nullptr;
  WGPUDevice device_ = nullptr;
  WGPUQueue queue_ = nullptr;
  DeviceInfo info_;
  uint32_t* error_sink_ = nullptr;
  uint32_t errors_ = 0;
  std::string error_;
  std::vector<Texture> textures_;
  std::vector<Pipeline> pipelines_;
  std::vector<ComputePipeline> compute_pipelines_;
  std::vector<Buffer> buffers_;
  std::map<GroupKey, WGPUBindGroup> bind_groups_;
  WGPUSampler sampler_ = nullptr;
  WGPUSampler repeat_sampler_ = nullptr;
  WGPUSampler compute_sampler_ = nullptr, compute_repeat_sampler_ = nullptr;
  bool bc_ = false;  // 블록 압축 그림(texture-compression-bc)을 켰는가
  // GPU 타이머 (timestamp-query가 있을 때): 프레임마다 패스 kMaxTimed개까지 잰다
  static constexpr uint32_t kMaxTimed = 64;
  WGPUQuerySet query_set_ = nullptr;
  WGPUBuffer resolve_ = nullptr, readback_ = nullptr;
  bool reading_ = false;
  std::vector<std::string> labels_, reading_labels_;
  std::vector<PassTiming> ready_;
};

struct Request {
  DeviceDesc desc;
  std::string canvas;  // desc.surface는 호출자가 들고 있으므로 선택자만 복사해 둔다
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
  r->device->set_canvas(r->canvas);

  WGPUDeviceDescriptor dd = WGPU_DEVICE_DESCRIPTOR_INIT;
  dd.label = sv("prism");
  // GPU 타이머: 있으면 켠다 (패스마다 시간)
  // 블록 압축 그림(BC): 데스크톱 GPU면 켠다 (안 되면 RGBA8로 올린다)
  static WGPUFeatureName features[2];
  size_t nf = 0;
  if (wgpuAdapterHasFeature(adapter, WGPUFeatureName_TimestampQuery)) features[nf++] = WGPUFeatureName_TimestampQuery;
  if (wgpuAdapterHasFeature(adapter, WGPUFeatureName_TextureCompressionBC))
    features[nf++] = WGPUFeatureName_TextureCompressionBC;
  dd.requiredFeatureCount = nf;
  dd.requiredFeatures = features;
  // 큰 버퍼: 기본 한도(버퍼 256 MB, 한 번에 묶기 128 MB)로는 4 km 도시의 광선용 정점·BVH가 안 들어간다. 어댑터가 받는 만큼 달라고 한다
  WGPULimits have = WGPU_LIMITS_INIT, want = WGPU_LIMITS_INIT;
  if (wgpuAdapterGetLimits(adapter, &have) == WGPUStatus_Success) {
    want.maxBufferSize = have.maxBufferSize;
    want.maxStorageBufferBindingSize = have.maxStorageBufferBindingSize;
    dd.requiredLimits = &want;
  }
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
  auto* r = new Request{desc, desc.surface ? desc.surface->canvas_selector : std::string(), std::move(ready)};
  r->desc.surface = nullptr;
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
