// Metal 백엔드 (macOS): Vulkan 백엔드(vk_device.cpp)와 같은 규칙으로 Device를 채운다.
// MoltenVK를 거치지 않아 Metal의 기능을 바로 쓴다.
// 셰이더: 빌드가 naga로 WGSL을 MSL로 바꿔 넣는다. naga는 바인딩 번호 자리에 [[user(fake0)]]을 적어 두므로,
// 파이프라인을 만들 때 WGSL 원문의 @binding 번호를 이름으로 찾아 채운다 (bind_msl).
// 자리: 버퍼 = binding 번호, 텍스처 = binding 번호, 샘플러 = 0, 정점 버퍼 = kVertexSlot, 인스턴스 버퍼 = kInstanceSlot.
// 버퍼는 CPU와 함께 보는 메모리(Apple Silicon은 통합 메모리)이고, 패스 순서와 장벽은 Metal의 위험 추적에 맡긴다.
// 제출은 Vulkan처럼 묶음으로 한다: 읽기, 창에 보이기, 시간 읽기 때 끝날 때까지 기다린다.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "prism/gpu/device.hpp"

namespace prism::gpu {
namespace {

constexpr uint32_t kAccelSlot = 18;  // WGSL의 @binding(18) rt_accel
constexpr uint32_t kInstanceSlot = 28, kVertexSlot = 29, kSizesSlot = 30;
constexpr uint32_t kMaxTimed = 256;  // 묶음 하나에 담는 패스 수

MTLPixelFormat to_mtl(Format f) {
  switch (f) {
    case Format::Undefined: return MTLPixelFormatInvalid;
    case Format::RGBA8Unorm: return MTLPixelFormatRGBA8Unorm;
    case Format::Depth32Float: return MTLPixelFormatDepth32Float;
    case Format::RGBA16Float: return MTLPixelFormatRGBA16Float;
    case Format::BC1: return MTLPixelFormatBC1_RGBA;
    case Format::BC3: return MTLPixelFormatBC3_RGBA;
    case Format::BC5: return MTLPixelFormatBC5_RGUnorm;
    case Format::BC7: return MTLPixelFormatBC7_RGBAUnorm;
    case Format::R16Float: return MTLPixelFormatR16Float;
    case Format::RG16Float: return MTLPixelFormatRG16Float;
    case Format::R32Float: return MTLPixelFormatR32Float;
    case Format::RGBA32Float: return MTLPixelFormatRGBA32Float;
  }
  return MTLPixelFormatInvalid;
}

MTLVertexFormat to_mtl(VertexFormat f) {
  switch (f) {
    case VertexFormat::Float32x2: return MTLVertexFormatFloat2;
    case VertexFormat::Float32x3: return MTLVertexFormatFloat3;
    case VertexFormat::Float32x4: return MTLVertexFormatFloat4;
    case VertexFormat::Unorm8x4: return MTLVertexFormatUChar4Normalized;
  }
  return MTLVertexFormatInvalid;
}

MTLCompareFunction to_mtl(CompareOp op) {
  switch (op) {
    case CompareOp::Always: return MTLCompareFunctionAlways;
    case CompareOp::Greater: return MTLCompareFunctionGreater;
    case CompareOp::GreaterEqual: return MTLCompareFunctionGreaterEqual;
  }
  return MTLCompareFunctionAlways;
}

bool is_depth(Format f) { return f == Format::Depth32Float; }
bool is_word(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

// WGSL 원문에서 바인딩 변수 이름 → 번호
std::map<std::string, uint32_t, std::less<>> wgsl_bindings(std::string_view src) {
  std::map<std::string, uint32_t, std::less<>> out;
  for (size_t at = 0; (at = src.find("@binding(", at)) != std::string_view::npos;) {
    at += 9;
    uint32_t n = 0;
    while (at < src.size() && std::isdigit(static_cast<unsigned char>(src[at]))) n = n * 10 + uint32_t(src[at++] - '0');
    size_t v = src.find("var", at);
    if (v == std::string_view::npos || src.substr(at, v - at).find_first_not_of(") \t\r\n") != std::string_view::npos) continue;
    v += 3;
    if (v < src.size() && src[v] == '<') v = src.find('>', v) + 1;
    while (v < src.size() && std::isspace(static_cast<unsigned char>(src[v]))) ++v;
    const size_t b = v;
    while (v < src.size() && is_word(src[v])) ++v;
    out.emplace(std::string(src.substr(b, v - b)), n);
    at = v;
  }
  return out;
}

// naga가 비워 둔 자리를 채운다. naga는 이름이 겹치거나 숫자로 끝나면 뒤에 _ 또는 _번호를 붙인다. 모르는 이름이면 거짓
bool bind_msl(std::string& msl, std::string_view wgsl, std::string* why) {
  const auto names = wgsl_bindings(wgsl);
  static constexpr std::string_view kFake = "[[user(fake0)]]";
  std::string out;
  out.reserve(msl.size() + 1024);
  size_t from = 0;
  for (size_t at; (at = msl.find(kFake, from)) != std::string::npos; from = at + kFake.size()) {
    size_t e = at;
    while (e > 0 && msl[e - 1] == ' ') --e;
    size_t b = e;
    while (b > 0 && is_word(msl[b - 1])) --b;
    const std::string_view name = std::string_view(msl).substr(b, e - b);
    const size_t line = msl.rfind('\n', b);
    const std::string_view type = std::string_view(msl).substr(line + 1, b - line - 1);
    out.append(msl, from, at - from);
    if (name == "_buffer_sizes") {
      out += "[[buffer(" + std::to_string(kSizesSlot) + ")]]";
      continue;
    }
    if (type.find("metal::sampler") != std::string_view::npos) {
      out += "[[sampler(0)]]";
      continue;
    }
    if (type.find("instance_acceleration_structure") != std::string_view::npos) {
      out += "[[buffer(" + std::to_string(kAccelSlot) + ")]]";
      continue;
    }
    auto it = names.find(name);
    if (it == names.end()) {
      const size_t u = name.find_last_not_of("0123456789");
      if (u != std::string_view::npos && name[u] == '_') it = names.find(name.substr(0, u));
    }
    if (it == names.end()) {
      if (why) *why = "바인딩을 모르는 이름: " + std::string(name);
      return false;
    }
    out += (type.find("metal::texture") != std::string_view::npos ? "[[texture(" : "[[buffer(") + std::to_string(it->second) + ")]]";
  }
  out.append(msl, from);
  msl = std::move(out);
  return true;
}

// 계산 진입점의 일 묶음 크기 (@workgroup_size의 숫자)
MTLSize workgroup_size(std::string_view wgsl, std::string_view entry) {
  uint32_t n[3] = {1, 1, 1};
  const size_t fn = wgsl.find("fn " + std::string(entry) + "(");
  size_t at = fn == std::string_view::npos ? fn : wgsl.rfind("@workgroup_size(", fn);
  if (at != std::string_view::npos) {
    at += 16;
    for (uint32_t& v : n) {
      while (at < wgsl.size() && wgsl[at] == ' ') ++at;
      uint32_t x = 0;
      while (at < wgsl.size() && std::isdigit(static_cast<unsigned char>(wgsl[at]))) x = x * 10 + uint32_t(wgsl[at++] - '0');
      v = std::max(1u, x);
      if (at >= wgsl.size() || wgsl[at] != ',') break;
      ++at;
    }
  }
  return MTLSizeMake(n[0], n[1], n[2]);
}

struct Texture {
  id<MTLTexture> tex = nil;
  TextureDesc desc;
  uint64_t bytes = 0;
};
struct Buffer {
  id<MTLBuffer> buf = nil;
  BufferDesc desc;
  uint64_t bytes = 0;
  uint64_t batch = 0;  // 마지막으로 이 버퍼를 쓴 묶음
};
struct Pipeline {
  id<MTLRenderPipelineState> state = nil;
  id<MTLDepthStencilState> depth = nil;
  // 하드웨어 광선 질의 판: Draw::accel이 처음 올 때 만든다 (쓰지 않는 장면이 두 배로 컴파일하지 않게)
  id<MTLRenderPipelineState> rq = nil;
  MTLRenderPipelineDescriptor* make = nil;  // rq를 만들 설명 (만들었거나 못 만들면 nil)
  const ShaderBlob* rq_shader = nullptr;
  PipelineDesc desc;
};
struct ComputePipeline {
  id<MTLComputePipelineState> state = nil;
  ComputePipelineDesc desc;
  MTLSize group{};
};
// 가속 구조: 아래층(메시 하나) 또는 위층(장면)
struct Accel {
  id<MTLAccelerationStructure> as = nil;
  uint64_t bytes = 0;
  uint32_t triangles = 0;                              // 아래층
  bool scene = false;
  std::vector<id<MTLResource>> meshes;                 // 위층이 가리키는 아래층 (그릴 때 GPU에 올려 둔다)
};
// 계산 파이프라인 핸들은 위 비트를 켜서 그리기 파이프라인과 나눈다
constexpr uint32_t kComputeBit = 0x80000000u;

class MetalDevice final : public Device {
public:
  ~MetalDevice() override {
    @autoreleasepool {
      flush();
    }
  }

  bool init(const DeviceDesc& desc) {
    @autoreleasepool {
      device_ = MTLCreateSystemDefaultDevice();
      if (!device_) return fail("metal: 장치가 없다");
      if (desc.surface && !init_surface(*desc.surface)) return false;
      queue_ = [device_ newCommandQueue];
      if (!queue_) return fail("metal: command queue");
      info_.adapter = device_.name.UTF8String;
      info_.driver = "Metal";
      info_.validation = NSClassFromString(@"MTLDebugDevice") && [device_ isKindOfClass:NSClassFromString(@"MTLDebugDevice")];
      MTLSamplerDescriptor* s = [MTLSamplerDescriptor new];
      s.minFilter = s.magFilter = MTLSamplerMinMagFilterLinear;
      s.mipFilter = MTLSamplerMipFilterLinear;
      s.sAddressMode = s.tAddressMode = s.rAddressMode = MTLSamplerAddressModeClampToEdge;
      sampler_ = [device_ newSamplerStateWithDescriptor:s];
      s.sAddressMode = s.tAddressMode = s.rAddressMode = MTLSamplerAddressModeRepeat;
      s.maxAnisotropy = 8;  // 비스듬한 바닥이 흐려지지 않게 (Vulkan과 같다)
      repeat_sampler_ = [device_ newSamplerStateWithDescriptor:s];
      // 계산 셰이더의 되풀이 샘플러도 같은 것을 쓴다
      init_timers();
    }
    return true;
  }

  DeviceInfo info() const override { return info_; }
  std::string last_error() const override { return error_; }
  bool supports(Format f) const override { return !is_block_compressed(f) || device_.supportsBCTextureCompression; }

  TextureHandle create_texture(const TextureDesc& desc) override {
    @autoreleasepool {
      const bool volume = desc.depth > 1;
      if (!desc.width || !desc.height) return fail("create_texture: empty"), TextureHandle{};
      if (volume && (is_depth(desc.format) || is_block_compressed(desc.format) || desc.mips > 1))
        return fail("create_texture: 3D textures take a color format and one mip"), TextureHandle{};
      if (desc.storage && !is_storage_format(desc.format))
        return fail("create_texture: storage textures take RGBA8, RGBA16F, R32F or RGBA32F"), TextureHandle{};
      if (!supports(desc.format)) return fail("create_texture: format not supported by this device"), TextureHandle{};
      MTLTextureDescriptor* d = [MTLTextureDescriptor new];
      d.textureType = volume ? MTLTextureType3D : MTLTextureType2D;
      d.pixelFormat = to_mtl(desc.format);
      d.width = desc.width;
      d.height = desc.height;
      d.depth = volume ? desc.depth : 1;
      d.mipmapLevelCount = std::max(1u, desc.mips);
      d.storageMode = MTLStorageModePrivate;
      d.usage = is_depth(desc.format) ? MTLTextureUsageRenderTarget : MTLTextureUsageShaderRead;
      if (!volume && !is_block_compressed(desc.format)) d.usage |= MTLTextureUsageRenderTarget;
      if (desc.storage) d.usage |= MTLTextureUsageShaderWrite;
      Texture t;
      t.desc = desc;
      t.tex = [device_ newTextureWithDescriptor:d];
      if (!t.tex) return fail("create_texture: out of memory"), TextureHandle{};
      t.bytes = t.tex.allocatedSize;
      track_texture(t.bytes, true);
      textures_.push_back(t);
      return {uint32_t(textures_.size())};
    }
  }

  // 묶음이 아직 쓰는 자원은 명령 버퍼가 잡고 있어서 기다리지 않고 놓아도 된다
  void destroy_texture(TextureHandle h) override {
    if (Texture* t = texture(h)) {
      track_texture(t->bytes, false);
      *t = Texture{};
    }
  }

  BufferHandle create_buffer(const BufferDesc& desc, std::span<const uint8_t> initial) override {
    if (!desc.size || initial.size() > desc.size) return fail("create_buffer: bad size"), BufferHandle{};
    @autoreleasepool {
      Buffer b;
      b.desc = desc;
      b.desc.size = (desc.size + 3) & ~uint64_t(3);
      b.buf = [device_ newBufferWithLength:b.desc.size options:MTLResourceStorageModeShared];  // 0으로 채워져 온다
      if (!b.buf) return fail("create_buffer: out of memory"), BufferHandle{};
      if (!initial.empty()) std::memcpy(b.buf.contents, initial.data(), initial.size());
      b.bytes = b.buf.allocatedSize;
      track_buffer(b.bytes, true);
      buffers_.push_back(b);
      return {uint32_t(buffers_.size())};
    }
  }

  void destroy_buffer(BufferHandle h) override {
    if (Buffer* b = buffer(h)) {
      track_buffer(b->bytes, false);
      *b = Buffer{};
    }
  }

  void write_buffer(BufferHandle h, uint64_t offset, std::span<const uint8_t> bytes) override {
    Buffer* b = buffer(h);
    if (!b || offset % 4 || bytes.size() % 4 || offset + bytes.size() > b->desc.size) {
      fail("write_buffer: bad buffer or range");
      return;
    }
    if (bytes.empty()) return;
    if (cmd_ && b->batch == batch_id_) {
      // 앞에 기록한 패스가 이 버퍼를 읽는다: 바로 쓰면 그 패스까지 새 값을 본다. 작은 것은 명령으로 순서를 지켜 쓴다
      if (bytes.size() <= 65536 && !sent_) {
        @autoreleasepool {
          id<MTLBuffer> up = [device_ newBufferWithBytes:bytes.data() length:bytes.size() options:MTLResourceStorageModeShared];
          id<MTLBlitCommandEncoder> e = [cmd_ blitCommandEncoder];
          [e copyFromBuffer:up sourceOffset:0 toBuffer:b->buf destinationOffset:offset size:bytes.size()];
          [e endEncoding];
        }
        return;
      }
      flush();
    }
    std::memcpy(static_cast<uint8_t*>(b->buf.contents) + offset, bytes.data(), bytes.size());
  }

  bool write_texture(TextureHandle h, std::span<const uint8_t> rgba) override {
    Texture* t = texture(h);
    if (!t || is_depth(t->desc.format) || is_block_compressed(t->desc.format)) return fail("write_texture: bad texture");
    const uint32_t depth = std::max(1u, t->desc.depth);
    if (rgba.size() != uint64_t(t->desc.width) * t->desc.height * depth * bytes_per_pixel(t->desc.format))
      return fail("write_texture: size must be width*height*depth*bytes_per_pixel");
    const std::span<const uint8_t> one[1] = {rgba};
    return copy_in(*t, one);
  }

  bool upload_texture(TextureHandle h, std::span<const std::span<const uint8_t>> levels) override {
    Texture* t = texture(h);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) return fail("upload_texture: bad texture");
    if (levels.empty() || levels.size() > std::max(1u, t->desc.mips)) return fail("upload_texture: level count");
    for (uint32_t i = 0; i < levels.size(); ++i)
      if (levels[i].size() != mip_bytes(t->desc.format, t->desc.width, t->desc.height, i))
        return fail("upload_texture: level " + std::to_string(i) + " size");
    return copy_in(*t, levels);
  }

  PipelineHandle create_pipeline(const PipelineDesc& desc) override {
    @autoreleasepool {
      const uint32_t ntex = desc.texture_count();
      if ((ntex && !desc.uniform_size) || ntex > kMaxTextures || (desc.frame_uniform_size && !ntex) ||
          desc.frame_uniform_size > kMaxFrameUniform || (desc.storage && !desc.frame_uniform_size))
        return fail("pipeline: texture needs a uniform block; frame block needs textures, <= 16 KiB; storage needs a frame block"),
               PipelineHandle{};
      id<MTLLibrary> lib = library(desc.shader);
      if (!lib) return {};
      MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
      d.label = @(desc.shader->name);
      d.vertexFunction = [lib newFunctionWithName:@(desc.vertex_entry)];
      d.fragmentFunction = [lib newFunctionWithName:@(desc.fragment_entry)];
      if (!d.vertexFunction || !d.fragmentFunction)
        return fail(std::string("pipeline: ") + desc.shader->name + "에 진입점이 없다"), PipelineHandle{};
      if (desc.vertex.stride > 0) {
        MTLVertexDescriptor* v = [MTLVertexDescriptor vertexDescriptor];
        for (uint32_t i = 0; i < desc.vertex.attribute_count && i < 4; ++i) {
          const VertexAttribute& a = desc.vertex.attributes[i];
          v.attributes[a.location].format = to_mtl(a.format);
          v.attributes[a.location].offset = a.offset;
          v.attributes[a.location].bufferIndex = kVertexSlot;
        }
        v.layouts[kVertexSlot].stride = desc.vertex.stride;
        if (desc.instance.stride > 0) {
          for (uint32_t i = 0; i < desc.instance.attribute_count && i < 4; ++i) {
            const VertexAttribute& a = desc.instance.attributes[i];
            v.attributes[a.location].format = to_mtl(a.format);
            v.attributes[a.location].offset = a.offset;
            v.attributes[a.location].bufferIndex = kInstanceSlot;
          }
          v.layouts[kInstanceSlot].stride = desc.instance.stride;
          v.layouts[kInstanceSlot].stepFunction = MTLVertexStepFunctionPerInstance;
        }
        d.vertexDescriptor = v;
      }
      MTLRenderPipelineColorAttachmentDescriptor* c = d.colorAttachments[0];
      c.pixelFormat = to_mtl(desc.color_format);
      set_blend(c, desc.effective_blend());
      c.writeMask = (desc.write_mask & 1 ? MTLColorWriteMaskRed : 0) | (desc.write_mask & 2 ? MTLColorWriteMaskGreen : 0) |
                    (desc.write_mask & 4 ? MTLColorWriteMaskBlue : 0) | (desc.write_mask & 8 ? MTLColorWriteMaskAlpha : 0);
      if (desc.depth_format != Format::Undefined) d.depthAttachmentPixelFormat = to_mtl(desc.depth_format);
      Pipeline p;
      p.desc = desc;
      p.desc.shader = nullptr;
      if (ray_query() && desc.storage && desc.shader->msl_rq) {
        p.make = d;
        p.rq_shader = desc.shader;
      }
      NSError* err = nil;
      p.state = [device_ newRenderPipelineStateWithDescriptor:d error:&err];
      if (!p.state) return fail(std::string("pipeline ") + d.label.UTF8String + ": " + text(err)), PipelineHandle{};
      MTLDepthStencilDescriptor* ds = [MTLDepthStencilDescriptor new];
      if (desc.depth_format != Format::Undefined) {
        ds.depthCompareFunction = to_mtl(desc.depth_compare);
        ds.depthWriteEnabled = desc.depth_write;
      }
      p.depth = [device_ newDepthStencilStateWithDescriptor:ds];
      pipelines_.push_back(p);
      return {uint32_t(pipelines_.size())};
    }
  }

  PipelineHandle create_compute_pipeline(const ComputePipelineDesc& desc) override {
    @autoreleasepool {
      if (desc.textures > kComputeTextures || desc.buffers > kComputeBuffers || desc.images > kComputeImages)
        return fail("compute pipeline: too many textures, buffers or images"), PipelineHandle{};
      for (uint32_t i = 0; i < desc.images; ++i)
        if (!is_storage_format(desc.image_format[i]))
          return fail("compute pipeline: image format must be RGBA8, RGBA16F, R32F or RGBA32F"), PipelineHandle{};
      id<MTLLibrary> lib = library(desc.shader);
      if (!lib) return {};
      id<MTLFunction> fn = [lib newFunctionWithName:@(desc.entry)];
      if (!fn) return fail(std::string("compute pipeline: 진입점이 없다: ") + desc.entry), PipelineHandle{};
      ComputePipeline p;
      p.desc = desc;
      p.group = workgroup_size(desc.shader->wgsl_text(), desc.entry);
      p.desc.shader = nullptr;
      NSError* err = nil;
      p.state = [device_ newComputePipelineStateWithFunction:fn error:&err];
      if (!p.state) return fail("compute pipeline: " + text(err)), PipelineHandle{};
      compute_pipelines_.push_back(p);
      return {kComputeBit | uint32_t(compute_pipelines_.size())};
    }
  }

  bool ray_query() const override { return device_.supportsRaytracing && device_.supportsRaytracingFromRender; }

  bool build_mesh_accels(std::span<const MeshAccelDesc> meshes, std::span<AccelHandle> out) override {
    if (!ray_query() || meshes.size() != out.size()) return fail("build_mesh_accels: not supported or bad size");
    constexpr uint64_t kChunk = 256ull << 20;  // 한 번에 올리는 꼭짓점과 작업 메모리 (넘으면 끊어 보낸다)
    @autoreleasepool {
      bool ok = true;
      for (size_t first = 0; first < meshes.size();) {
        std::vector<MTLPrimitiveAccelerationStructureDescriptor*> descs;
        std::vector<MTLAccelerationStructureTriangleGeometryDescriptor*> geos;
        std::vector<uint64_t> vertex_at, scratch_at;
        std::vector<size_t> which;
        uint64_t vertex_bytes = 0, scratch_bytes = 0;
        size_t next = first;
        for (; next < meshes.size() && (next == first || vertex_bytes + scratch_bytes < kChunk); ++next) {
          const MeshAccelDesc& m = meshes[next];
          const uint32_t tris = uint32_t(m.positions.size() / 9);
          Accel* old = accel(out[next]);
          if (!tris || m.positions.size() % 9 || (out[next].id && (!old || old->scene || old->triangles != tris))) {
            ok = fail("build_mesh_accels: empty mesh, or a rebuild that does not match");
            if (!old) out[next] = {};
            continue;
          }
          MTLAccelerationStructureTriangleGeometryDescriptor* g = [MTLAccelerationStructureTriangleGeometryDescriptor descriptor];
          g.vertexStride = 12;
          g.triangleCount = tris;
          g.opaque = m.opaque;
          MTLPrimitiveAccelerationStructureDescriptor* d = [MTLPrimitiveAccelerationStructureDescriptor descriptor];
          d.geometryDescriptors = @[ g ];
          d.usage = m.fast_build ? MTLAccelerationStructureUsagePreferFastBuild : MTLAccelerationStructureUsageNone;
          const MTLAccelerationStructureSizes sizes = [device_ accelerationStructureSizesWithDescriptor:d];
          if (!old) {
            Accel a;
            a.triangles = tris;
            a.as = [device_ newAccelerationStructureWithSize:sizes.accelerationStructureSize];
            if (!a.as) {
              ok = fail("build_mesh_accels: out of memory");
              continue;
            }
            a.bytes = a.as.allocatedSize;
            track_buffer(a.bytes, true);
            accels_.push_back(std::move(a));
            out[next] = {uint32_t(accels_.size())};
          }
          descs.push_back(d);
          geos.push_back(g);
          which.push_back(next);
          vertex_at.push_back(vertex_bytes);
          scratch_at.push_back(scratch_bytes);
          vertex_bytes += (m.positions.size_bytes() + 255) & ~uint64_t(255);
          scratch_bytes += (std::max<uint64_t>(sizes.buildScratchBufferSize, 4) + 255) & ~uint64_t(255);
        }
        first = next;
        if (which.empty()) continue;
        id<MTLBuffer> vertices = [device_ newBufferWithLength:vertex_bytes options:MTLResourceStorageModeShared];
        id<MTLBuffer> scratch = [device_ newBufferWithLength:scratch_bytes options:MTLResourceStorageModePrivate];
        id<MTLAccelerationStructureCommandEncoder> e = vertices && scratch ? accel_encoder() : nil;
        if (!e) {
          for (size_t i : which) drop(out[i]);
          ok = fail("build_mesh_accels: out of memory");
          continue;
        }
        for (size_t k = 0; k < which.size(); ++k) {
          const auto& pos = meshes[which[k]].positions;
          std::memcpy(static_cast<uint8_t*>(vertices.contents) + vertex_at[k], pos.data(), pos.size_bytes());
          geos[k].vertexBuffer = vertices;
          geos[k].vertexBufferOffset = vertex_at[k];
          [e buildAccelerationStructure:accel(out[which[k]])->as descriptor:descs[k] scratchBuffer:scratch
                    scratchBufferOffset:scratch_at[k]];
        }
        [e endEncoding];
        end_pass("prism.render/accel");
        pending_upload_ += vertex_bytes + scratch_bytes;
        if (pending_upload_ > kChunk) ok = flush() && ok;
      }
      return ok;
    }
  }

  bool build_scene_accel(AccelHandle& handle, std::span<const AccelInstance> instances) override {
    if (!ray_query()) return fail("build_scene_accel: not supported");
    @autoreleasepool {
      const size_t n = instances.size();
      id<MTLBuffer> rows = [device_ newBufferWithLength:std::max<size_t>(1, n) * sizeof(MTLAccelerationStructureUserIDInstanceDescriptor)
                                                options:MTLResourceStorageModeShared];
      if (!rows) return fail("build_scene_accel: out of memory");
      auto* row = static_cast<MTLAccelerationStructureUserIDInstanceDescriptor*>(rows.contents);
      NSMutableArray<id<MTLAccelerationStructure>>* list = [NSMutableArray array];
      std::vector<id<MTLResource>> meshes;
      std::vector<uint32_t> index(accels_.size() + 1, UINT32_MAX);
      for (size_t i = 0; i < n; ++i) {
        const AccelInstance& in = instances[i];
        const Accel* mesh = accel(in.mesh);
        MTLAccelerationStructureUserIDInstanceDescriptor r{};
        for (int c = 0; c < 4; ++c)  // 3×4 행 우선 → 열 넷
          r.transformationMatrix.columns[c] = MTLPackedFloat3Make(in.transform[c], in.transform[4 + c], in.transform[8 + c]);
        r.userID = in.custom_index;
        if (mesh && !mesh->scene) {  // 아니면 mask가 0이라 광선이 닿지 않는다
          uint32_t& at = index[in.mesh.id];
          if (at == UINT32_MAX) {
            at = uint32_t(list.count);
            [list addObject:mesh->as];
            meshes.push_back(mesh->as);
          }
          r.mask = 0xff;
          r.accelerationStructureIndex = at;
        }
        row[i] = r;
      }
      if (meshes.empty()) return fail("build_scene_accel: no mesh");
      MTLInstanceAccelerationStructureDescriptor* d = [MTLInstanceAccelerationStructureDescriptor descriptor];
      d.instanceDescriptorType = MTLAccelerationStructureInstanceDescriptorTypeUserID;
      d.instanceDescriptorBuffer = rows;
      d.instanceDescriptorStride = sizeof(MTLAccelerationStructureUserIDInstanceDescriptor);
      d.instanceCount = n;
      d.instancedAccelerationStructures = list;
      const MTLAccelerationStructureSizes sizes = [device_ accelerationStructureSizesWithDescriptor:d];
      Accel* a = accel(handle);
      if (!a || !a->scene || a->as.size < sizes.accelerationStructureSize) {
        Accel next;
        next.scene = true;
        next.as = [device_ newAccelerationStructureWithSize:sizes.accelerationStructureSize + sizes.accelerationStructureSize / 2];
        if (!next.as) return fail("build_scene_accel: out of memory");
        next.bytes = next.as.allocatedSize;
        track_buffer(next.bytes, true);
        drop(handle);
        accels_.push_back(std::move(next));
        handle = {uint32_t(accels_.size())};
        a = &accels_.back();
      }
      id<MTLBuffer> scratch = [device_ newBufferWithLength:std::max<uint64_t>(sizes.buildScratchBufferSize, 4)
                                                   options:MTLResourceStorageModePrivate];
      id<MTLAccelerationStructureCommandEncoder> e = scratch ? accel_encoder() : nil;
      if (!e) return fail("build_scene_accel: encoder");
      [e useResources:meshes.data() count:meshes.size() usage:MTLResourceUsageRead];
      [e buildAccelerationStructure:a->as descriptor:d scratchBuffer:scratch scratchBufferOffset:0];
      [e endEncoding];
      end_pass("prism.render/accel");
      a->meshes = std::move(meshes);
      return true;
    }
  }

  // 묶음이 아직 쓰는 것은 명령 버퍼가 잡고 있다
  void destroy_accels(std::span<const AccelHandle> handles) override {
    for (AccelHandle h : handles) drop(h);
  }

  void render(const PassDesc& pass, std::span<const Draw> draws) override {
    Texture* t = texture(pass.color);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) {
      fail("render: bad color texture");
      return;
    }
    count(draws);
    Texture* depth = pass.depth.id ? texture(pass.depth) : nullptr;
    if (pass.depth.id && (!depth || !is_depth(depth->desc.format) || depth->desc.width != t->desc.width ||
                          depth->desc.height != t->desc.height)) {
      fail("render: bad depth texture");
      return;
    }
    // 기록하기 전에 다 본다 (잘못되면 아무것도 제출하지 않는다)
    for (const Draw& d : draws)
      if (Pipeline* p = pipeline(d.pipeline); p && !check(d, *p, t)) return;
    @autoreleasepool {
      // 광선 판은 기록하기 전에 만든다
      std::vector<bool>& traced = traced_;
      traced.assign(draws.size(), false);
      for (size_t i = 0; i < draws.size(); ++i)
        if (Pipeline* p = draws[i].accel.id ? pipeline(draws[i].pipeline) : nullptr) traced[i] = use_ray_query(draws[i], *p);
      if (!begin_pass()) return;
      MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
      rp.colorAttachments[0].texture = t->tex;
      rp.colorAttachments[0].loadAction = pass.load ? MTLLoadActionLoad : MTLLoadActionClear;
      rp.colorAttachments[0].storeAction = MTLStoreActionStore;
      rp.colorAttachments[0].clearColor = MTLClearColorMake(pass.clear[0], pass.clear[1], pass.clear[2], pass.clear[3]);
      if (depth) {
        rp.depthAttachment.texture = depth->tex;
        rp.depthAttachment.loadAction = pass.load_depth ? MTLLoadActionLoad : MTLLoadActionClear;
        rp.depthAttachment.storeAction = pass.keep_depth ? MTLStoreActionStore : MTLStoreActionDontCare;
        rp.depthAttachment.clearDepth = pass.clear_depth;
      }
      const NSUInteger slot = labels_.size() * 2;
      if (samples_) {
        rp.sampleBufferAttachments[0].sampleBuffer = samples_;
        rp.sampleBufferAttachments[0].startOfVertexSampleIndex = slot;
        rp.sampleBufferAttachments[0].endOfVertexSampleIndex = MTLCounterDontSample;
        rp.sampleBufferAttachments[0].startOfFragmentSampleIndex = MTLCounterDontSample;
        rp.sampleBufferAttachments[0].endOfFragmentSampleIndex = slot + 1;
      }
      id<MTLRenderCommandEncoder> e = [cmd_ renderCommandEncoderWithDescriptor:rp];
      if (!e) {
        fail("render: encoder");
        return;
      }
      e.label = @(pass.label ? pass.label : "pass");
      [e setFrontFacingWinding:MTLWindingCounterClockwise];
      const MTLScissorRect full{0, 0, t->desc.width, t->desc.height};
      bool clipped = false;
      uint32_t bound_accel = 0;
      for (const Draw& d : draws) {
        Pipeline* p = pipeline(d.pipeline);
        if (!p) continue;
        Buffer* vb = p->desc.vertex.stride ? buffer(d.vertices) : nullptr;
        if (p->desc.vertex.stride && !vb) continue;
        Buffer* inst = vb && p->desc.instance.stride ? buffer(d.instance_data) : nullptr;
        if (vb && p->desc.instance.stride && !inst) continue;
        Buffer* args = d.indirect.id ? buffer(d.indirect) : nullptr;
        if (d.indirect.id && (!args || !(args->desc.usage & BufferUsage::Indirect) || d.indirect_offset % 4)) continue;
        Buffer* ib = d.indices.id ? buffer(d.indices) : nullptr;
        if (!args && (!d.count || !d.instances)) continue;
        if (d.clip) {
          MTLScissorRect r;
          if (!clip_to(d.clip_rect, t->desc.width, t->desc.height, r)) continue;  // 보이는 곳이 없다
          [e setScissorRect:r];
          clipped = true;
        } else if (clipped) {
          [e setScissorRect:full];
          clipped = false;
        }
        const bool rq = traced[size_t(&d - draws.data())];
        [e setRenderPipelineState:rq ? p->rq : p->state];
        if (rq && bound_accel != d.accel.id) {
          const Accel* a = accel(d.accel);
          [e setFragmentAccelerationStructure:a->as atBufferIndex:kAccelSlot];
          [e useResources:a->meshes.data() count:a->meshes.size() usage:MTLResourceUsageRead stages:MTLRenderStageFragment];
          bound_accel = d.accel.id;
        }
        [e setDepthStencilState:p->depth];
        [e setCullMode:p->desc.cull == CullMode::Back ? MTLCullModeBack : MTLCullModeNone];
        bind(e, d, *p);
        if (vb) {
          [e setVertexBuffer:vb->buf offset:0 atIndex:kVertexSlot];
          vb->batch = batch_id_;
        }
        if (inst) {
          [e setVertexBuffer:inst->buf offset:d.instance_offset atIndex:kInstanceSlot];
          inst->batch = batch_id_;
        }
        if (args) args->batch = batch_id_;
        if (ib) {
          ib->batch = batch_id_;
          if (args)
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexType:MTLIndexTypeUInt32 indexBuffer:ib->buf
                   indexBufferOffset:0 indirectBuffer:args->buf indirectBufferOffset:d.indirect_offset];
          else
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:d.count indexType:MTLIndexTypeUInt32
                         indexBuffer:ib->buf indexBufferOffset:NSUInteger(d.first_index) * 4 instanceCount:d.instances
                          baseVertex:d.base_vertex baseInstance:0];
        } else if (args) {
          [e drawPrimitives:MTLPrimitiveTypeTriangle indirectBuffer:args->buf indirectBufferOffset:d.indirect_offset];
        } else {
          [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:d.count instanceCount:d.instances];
        }
      }
      [e endEncoding];
      end_pass(pass.label ? pass.label : "pass");
    }
  }

  void compute(std::span<const Dispatch> dispatches, const char* label) override {
    count(dispatches);
    for (const Dispatch& d : dispatches)
      if (!check(d)) return;
    @autoreleasepool {
      if (!begin_pass()) return;
      MTLComputePassDescriptor* cp = [MTLComputePassDescriptor computePassDescriptor];  // 차례로 (앞이 쓴 것을 뒤가 읽는다)
      const NSUInteger slot = labels_.size() * 2;
      if (samples_) {
        cp.sampleBufferAttachments[0].sampleBuffer = samples_;
        cp.sampleBufferAttachments[0].startOfEncoderSampleIndex = slot;
        cp.sampleBufferAttachments[0].endOfEncoderSampleIndex = slot + 1;
      }
      id<MTLComputeCommandEncoder> e = [cmd_ computeCommandEncoderWithDescriptor:cp];
      if (!e) {
        fail("compute: encoder");
        return;
      }
      e.label = @(label ? label : "compute");
      for (const Dispatch& d : dispatches) {
        const ComputePipeline& p = *compute_pipeline(d.pipeline);
        [e setComputePipelineState:p.state];
        if (p.desc.uniform_size) [e setBuffer:use(d.uniforms) offset:d.uniform_offset atIndex:0];
        if (p.desc.textures) [e setSamplerState:p.desc.repeat ? repeat_sampler_ : sampler_ atIndex:0];
        for (uint32_t i = 0; i < p.desc.textures; ++i) [e setTexture:texture(d.textures[i])->tex atIndex:2 + i];
        for (uint32_t i = 0; i < p.desc.buffers; ++i) [e setBuffer:use(d.buffers[i]) offset:0 atIndex:6 + i];
        for (uint32_t i = 0; i < p.desc.images; ++i) [e setTexture:texture(d.images[i])->tex atIndex:10 + i];
        set_sizes(e);
        if (d.indirect.id)
          [e dispatchThreadgroupsWithIndirectBuffer:use(d.indirect) indirectBufferOffset:d.indirect_offset
                              threadsPerThreadgroup:p.group];
        else if (d.x && d.y && d.z)
          [e dispatchThreadgroups:MTLSizeMake(d.x, d.y, d.z) threadsPerThreadgroup:p.group];
      }
      [e endEncoding];
      end_pass(label ? label : "compute");
    }
  }

  void read_buffer(BufferHandle h, uint64_t offset, uint64_t size, ReadCallback done) override {
    const bool ok = flush();
    Buffer* b = buffer(h);
    if (!ok || !b || offset + size > b->desc.size) {
      if (ok) fail("read_buffer: bad buffer or range");
      done(false, {});
      return;
    }
    done(true, {static_cast<const uint8_t*>(b->buf.contents) + offset, size_t(size)});
  }

  void read_texture(TextureHandle h, ReadCallback done) override {
    Texture* t = texture(h);
    if (!t || is_depth(t->desc.format) || is_block_compressed(t->desc.format) || t->desc.depth > 1) {
      done(false, {});
      return;
    }
    @autoreleasepool {
      const NSUInteger row = NSUInteger(t->desc.width) * bytes_per_pixel(t->desc.format), size = row * t->desc.height;
      id<MTLBuffer> out = [device_ newBufferWithLength:size options:MTLResourceStorageModeShared];
      bool ok = out && begin();
      if (ok) {
        id<MTLBlitCommandEncoder> e = [cmd_ blitCommandEncoder];
        [e copyFromTexture:t->tex sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                       sourceSize:MTLSizeMake(t->desc.width, t->desc.height, 1) toBuffer:out destinationOffset:0
           destinationBytesPerRow:row destinationBytesPerImage:size];
        [e endEncoding];
        ok = flush();
      }
      if (ok) done(true, {static_cast<const uint8_t*>(out.contents), size_t(size)});
      else done(false, {});
    }
  }

  bool start_read(TextureHandle h) override {
    Texture* t = texture(h);
    if (!t || is_depth(t->desc.format) || is_block_compressed(t->desc.format) || t->desc.depth > 1) return fail("start_read: bad texture");
    @autoreleasepool {
      const NSUInteger row = NSUInteger(t->desc.width) * bytes_per_pixel(t->desc.format);
      read_size_ = row * t->desc.height;
      if (!read_ || read_.length < read_size_) read_ = [device_ newBufferWithLength:read_size_ options:MTLResourceStorageModeShared];
      if (!read_ || !begin()) return fail("start_read: out of memory");
      id<MTLBlitCommandEncoder> e = [cmd_ blitCommandEncoder];
      [e copyFromTexture:t->tex sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                     sourceSize:MTLSizeMake(t->desc.width, t->desc.height, 1) toBuffer:read_ destinationOffset:0
         destinationBytesPerRow:row destinationBytesPerImage:read_size_];
      [e endEncoding];
      [cmd_ commit];
      sent_ = true;
      read_ok_ = true;
    }
    return true;
  }
  bool read_ready() override { return !sent_ || cmd_.status >= MTLCommandBufferStatusCompleted; }
  void finish_read(ReadCallback done) override {
    if (sent_) flush();
    if (std::exchange(read_ok_, false)) done(true, {static_cast<const uint8_t*>(read_.contents), size_t(read_size_)});
    else done(false, {});
  }

  bool present(TextureHandle handle, uint32_t width, uint32_t height) override {
    if (!layer_) return fail("present: device has no surface");
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) return fail("present: bad color texture");
    if (!width || !height) return true;  // 창이 접혀 있다
    @autoreleasepool {
      const CGSize size = CGSizeMake(width, height);
      if (!CGSizeEqualToSize(layer_.drawableSize, size)) layer_.drawableSize = size;
      id<CAMetalDrawable> to = [layer_ nextDrawable];
      if (!to) return flush();  // 창이 가려졌다: 이 프레임은 보이지 않고 넘어간다
      if (!begin()) return false;
      MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
      rp.colorAttachments[0].texture = to.texture;
      rp.colorAttachments[0].loadAction = MTLLoadActionDontCare;
      rp.colorAttachments[0].storeAction = MTLStoreActionStore;
      id<MTLRenderCommandEncoder> e = [cmd_ renderCommandEncoderWithDescriptor:rp];
      e.label = @"present";
      [e setRenderPipelineState:present_];
      [e setFragmentTexture:t->tex atIndex:0];
      [e setFragmentSamplerState:sampler_ atIndex:0];
      [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
      [e endEncoding];
      [cmd_ presentDrawable:to];
      return flush();
    }
  }

  bool gpu_timers() const override { return samples_ != nil; }
  std::vector<PassTiming> take_timings() override {
    flush();
    return std::exchange(timings_, {});
  }

private:
  bool fail(std::string what) {
    error_ = std::move(what);
    return false;
  }
  static std::string text(NSError* e) { return e ? e.localizedDescription.UTF8String : "알 수 없는 오류"; }

  template <class T>
  static T* at(std::vector<T>& v, uint32_t id) { return id && id <= v.size() ? &v[id - 1] : nullptr; }
  Texture* texture(TextureHandle h) { Texture* t = at(textures_, h.id); return t && t->tex ? t : nullptr; }
  Buffer* buffer(BufferHandle h) { Buffer* b = at(buffers_, h.id); return b && b->buf ? b : nullptr; }
  Pipeline* pipeline(PipelineHandle h) { return at(pipelines_, h.id); }
  ComputePipeline* compute_pipeline(PipelineHandle h) {
    return h.id & kComputeBit ? at(compute_pipelines_, h.id & ~kComputeBit) : nullptr;
  }
  id<MTLBuffer> use(BufferHandle h) {
    Buffer* b = buffer(h);
    if (!b) return nil;
    b->batch = batch_id_;
    return b->buf;
  }

  Accel* accel(AccelHandle h) { Accel* a = at(accels_, h.id); return a && a->as ? a : nullptr; }
  void drop(AccelHandle h) {
    if (Accel* a = accel(h)) {
      track_buffer(a->bytes, false);
      *a = Accel{};
    }
  }
  id<MTLAccelerationStructureCommandEncoder> accel_encoder() {
    if (!begin_pass()) return nil;
    MTLAccelerationStructurePassDescriptor* d = [MTLAccelerationStructurePassDescriptor accelerationStructurePassDescriptor];
    if (samples_) {
      d.sampleBufferAttachments[0].sampleBuffer = samples_;
      d.sampleBufferAttachments[0].startOfEncoderSampleIndex = labels_.size() * 2;
      d.sampleBufferAttachments[0].endOfEncoderSampleIndex = labels_.size() * 2 + 1;
    }
    return [cmd_ accelerationStructureCommandEncoderWithDescriptor:d];
  }
  // 이 그리기를 하드웨어 광선 판으로 할 수 있는가. 처음이면 그 판을 만든다. 못 만들면 소프트웨어 판으로 그린다
  bool use_ray_query(const Draw& d, Pipeline& p) {
    const Accel* a = accel(d.accel);
    if (!a || !a->scene) return false;
    if (p.make) {
      MTLRenderPipelineDescriptor* make = std::exchange(p.make, nil);
      if (id<MTLLibrary> lib = library(p.rq_shader, true)) {
        make.vertexFunction = [lib newFunctionWithName:make.vertexFunction.name];
        make.fragmentFunction = [lib newFunctionWithName:make.fragmentFunction.name];
        NSError* err = nil;
        p.rq = [device_ newRenderPipelineStateWithDescriptor:make error:&err];
        if (!p.rq) fail(std::string("pipeline (ray query) ") + make.label.UTF8String + ": " + text(err));
      }
    }
    return p.rq != nil;
  }

  static void set_blend(MTLRenderPipelineColorAttachmentDescriptor* c, Blend mode) {
    if (mode == Blend::Off) return;
    c.blendingEnabled = YES;
    if (mode == Blend::Add) {
      c.sourceRGBBlendFactor = c.destinationRGBBlendFactor = MTLBlendFactorOne;
      c.sourceAlphaBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOne;
      return;
    }
    if (mode == Blend::Multiply) {
      c.sourceRGBBlendFactor = c.sourceAlphaBlendFactor = MTLBlendFactorZero;
      c.destinationRGBBlendFactor = MTLBlendFactorSourceColor;
      c.destinationAlphaBlendFactor = MTLBlendFactorOne;
      return;
    }
    c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    c.sourceAlphaBlendFactor = mode == Blend::Over ? MTLBlendFactorZero : MTLBlendFactorOne;
    c.destinationAlphaBlendFactor = mode == Blend::Over ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
  }

  // 셰이더 하나는 한 번만 컴파일한다 (파이프라인 여럿이 나눠 쓴다)
  id<MTLLibrary> library(const ShaderBlob* s, bool ray_query = false) {
    const char* msl = !s ? nullptr : ray_query ? s->msl_rq : s->msl;
    if (!msl) return fail("pipeline: shader has no MSL"), nil;
    if (auto it = libraries_.find(msl); it != libraries_.end()) return it->second;
    std::string src = msl, why;
    if (!bind_msl(src, s->wgsl_text(), &why)) return fail(std::string(s->name) + ": " + why), nil;
    NSError* err = nil;
    MTLCompileOptions* o = [MTLCompileOptions new];
    o.languageVersion = MTLLanguageVersion2_4;
    o.preserveInvariance = YES;  // 깊이만 그린 패스와 색 패스의 자리가 같아야 한다
    NSString* ns = [[NSString alloc] initWithBytes:src.data() length:src.size() encoding:NSUTF8StringEncoding];
    id<MTLLibrary> lib = [device_ newLibraryWithSource:ns options:o error:&err];
    if (!lib) return fail(std::string(s->name) + ": " + text(err)), nil;
    libraries_[msl] = lib;
    return lib;
  }

  bool check(const Draw& d, const Pipeline& p, const Texture* target) {
    const PipelineDesc& pd = p.desc;
    if (!pd.uniform_size) return true;
    Buffer* u = buffer(d.uniforms);
    if (!u || !(u->desc.usage & BufferUsage::Uniform) || d.uniform_offset % kUniformAlign ||
        uint64_t(d.uniform_offset) + pd.uniform_size > u->desc.size)
      return fail("render: bad uniform buffer or offset");
    for (uint32_t k = 0; k < pd.texture_count(); ++k) {
      const Texture* st = texture(k == 0 ? d.texture : d.more[k - 1]);
      if (!st || is_depth(st->desc.format) || st == target || st->desc.depth > 1)
        return fail("render: draw needs 2D color textures that are not the pass target");
    }
    if (pd.frame_uniform_size) {
      const Buffer* f = buffer(d.frame_uniforms);
      if (!f || !(f->desc.usage & BufferUsage::Uniform) || f->desc.size < pd.frame_uniform_size)
        return fail("render: bad frame uniform buffer");
    }
    if (pd.storage)
      for (BufferHandle h : d.storage)
        if (const Buffer* s = buffer(h); !s || !(s->desc.usage & BufferUsage::Storage)) return fail("render: bad storage buffer");
    return true;
  }

  bool check(const Dispatch& d) {
    const ComputePipeline* p = compute_pipeline(d.pipeline);
    if (!p) return fail("compute: bad pipeline");
    if (p->desc.uniform_size) {
      const Buffer* u = buffer(d.uniforms);
      if (!u || !(u->desc.usage & BufferUsage::Uniform) || d.uniform_offset % kUniformAlign ||
          uint64_t(d.uniform_offset) + p->desc.uniform_size > u->desc.size)
        return fail("compute: bad uniform buffer or offset");
    }
    for (uint32_t i = 0; i < p->desc.textures; ++i) {
      const Texture* t = texture(d.textures[i]);
      if (!t || is_depth(t->desc.format) || (t->desc.depth > 1) != p->desc.texture_3d[i]) return fail("compute: bad texture");
    }
    for (uint32_t i = 0; i < p->desc.buffers; ++i)
      if (const Buffer* b = buffer(d.buffers[i]); !b || !(b->desc.usage & BufferUsage::Storage)) return fail("compute: bad storage buffer");
    for (uint32_t i = 0; i < p->desc.images; ++i) {
      const Texture* t = texture(d.images[i]);
      if (!t || !t->desc.storage || t->desc.format != p->desc.image_format[i] || (t->desc.depth > 1) != p->desc.image_3d[i])
        return fail("compute: bad storage texture");
    }
    if (d.indirect.id)
      if (const Buffer* b = buffer(d.indirect); !b || !(b->desc.usage & BufferUsage::Indirect) || d.indirect_offset % 4)
        return fail("compute: bad indirect buffer");
    return true;
  }

  // naga가 넣는 버퍼 크기 표. arrayLength를 쓰는 셰이더가 없어 값은 읽히지 않는다 (자리만 채운다)
  static constexpr uint32_t kNoSizes[8] = {};
  static void set_sizes(id<MTLComputeCommandEncoder> e) { [e setBytes:kNoSizes length:sizeof kNoSizes atIndex:kSizesSlot]; }

  void bind(id<MTLRenderCommandEncoder> e, const Draw& d, const Pipeline& p) {
    if (!p.desc.uniform_size) return;
    auto both = [&](id<MTLBuffer> b, NSUInteger offset, NSUInteger slot) {
      [e setVertexBuffer:b offset:offset atIndex:slot];
      [e setFragmentBuffer:b offset:offset atIndex:slot];
    };
    both(use(d.uniforms), d.uniform_offset, 0);
    const uint32_t n = p.desc.texture_count();
    for (uint32_t k = 0; k < n; ++k) {
      id<MTLTexture> t = texture(k == 0 ? d.texture : d.more[k - 1])->tex;
      [e setVertexTexture:t atIndex:texture_binding(k)];
      [e setFragmentTexture:t atIndex:texture_binding(k)];
    }
    if (n) [e setFragmentSamplerState:p.desc.repeat ? repeat_sampler_ : sampler_ atIndex:0];
    if (p.desc.frame_uniform_size) both(use(d.frame_uniforms), 0, 8);
    if (p.desc.storage) {
      for (uint32_t i = 0; i < kStorageBuffers; ++i) both(use(d.storage[i]), 0, 9 + i);
      [e setVertexBytes:kNoSizes length:sizeof kNoSizes atIndex:kSizesSlot];
      [e setFragmentBytes:kNoSizes length:sizeof kNoSizes atIndex:kSizesSlot];
    }
  }

  static bool clip_to(const Rect& c, uint32_t width, uint32_t height, MTLScissorRect& out) {
    const int64_t x0 = std::max<int64_t>(c.x, 0), y0 = std::max<int64_t>(c.y, 0);
    const int64_t x1 = std::min<int64_t>(int64_t(c.x) + c.width, width), y1 = std::min<int64_t>(int64_t(c.y) + c.height, height);
    if (x1 <= x0 || y1 <= y0) return false;
    out = {NSUInteger(x0), NSUInteger(y0), NSUInteger(x1 - x0), NSUInteger(y1 - y0)};
    return true;
  }

  // levels를 올리기 버퍼에 담아 복사한다. 앞에 기록한 패스 뒤에 이어 기록해 순서를 지킨다
  bool copy_in(Texture& t, std::span<const std::span<const uint8_t>> levels) {
    @autoreleasepool {
      uint64_t total = 0;
      for (const auto& l : levels) total += (l.size() + 15) & ~uint64_t(15);
      id<MTLBuffer> up = [device_ newBufferWithLength:total options:MTLResourceStorageModeShared];
      if (!up || !begin()) return fail("upload: out of memory");
      id<MTLBlitCommandEncoder> e = [cmd_ blitCommandEncoder];
      const uint32_t depth = std::max(1u, t.desc.depth);
      uint64_t off = 0;
      for (uint32_t i = 0; i < levels.size(); ++i) {
        std::memcpy(static_cast<uint8_t*>(up.contents) + off, levels[i].data(), levels[i].size());
        const uint32_t w = mip_size(t.desc.width, i), h = mip_size(t.desc.height, i);
        const uint64_t row = is_block_compressed(t.desc.format) ? uint64_t((w + 3) / 4) * block_bytes(t.desc.format)
                                                                : uint64_t(w) * bytes_per_pixel(t.desc.format);
        [e copyFromBuffer:up sourceOffset:off sourceBytesPerRow:row sourceBytesPerImage:levels[i].size() / depth
                    sourceSize:MTLSizeMake(w, h, depth) toTexture:t.tex destinationSlice:0 destinationLevel:i
             destinationOrigin:MTLOriginMake(0, 0, 0)];
        off += (levels[i].size() + 15) & ~uint64_t(15);
      }
      [e endEncoding];
      pending_upload_ += total;
      // 텍스처를 잔뜩 올릴 때 올리기 버퍼가 쌓이지 않게 끊어 보낸다
      return pending_upload_ > (256u << 20) ? flush() : true;
    }
  }

  void init_timers() {
    if (![device_ supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) return;
    for (id<MTLCounterSet> set in device_.counterSets) {
      if (![set.name isEqualToString:MTLCommonCounterSetTimestamp]) continue;
      MTLCounterSampleBufferDescriptor* d = [MTLCounterSampleBufferDescriptor new];
      d.counterSet = set;
      d.sampleCount = kMaxTimed * 2;
      d.storageMode = MTLStorageModeShared;
      samples_ = [device_ newCounterSampleBufferWithDescriptor:d error:nil];
    }
    [device_ sampleTimestamps:&cpu0_ gpuTimestamp:&gpu0_];
  }

  // 창: 그린 그림을 화면 크기에 맞춰 옮기는 삼각형 하나
  bool init_surface(const SurfaceDesc& s) {
    void* raw = s.metal_layer ? s.metal_layer() : nullptr;
    if (!raw) return fail("metal: 창의 레이어를 얻지 못했다");
    layer_ = (__bridge CAMetalLayer*)raw;
    layer_.device = device_;
    layer_.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer_.framebufferOnly = YES;
    static NSString* const kSource = @"#include <metal_stdlib>\n"
        "using namespace metal; struct V { float4 p [[position]]; float2 uv; };"
        "vertex V vs(uint i [[vertex_id]]) { float2 q = float2((i << 1) & 2, i & 2);"
        "  return {float4(q.x * 2 - 1, 1 - q.y * 2, 0, 1), q}; }"
        "fragment float4 fs(V v [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {"
        "  return float4(t.sample(s, v.uv).rgb, 1); }";
    NSError* err = nil;
    id<MTLLibrary> lib = [device_ newLibraryWithSource:kSource options:nil error:&err];
    if (!lib) return fail("present: " + text(err));
    MTLRenderPipelineDescriptor* d = [MTLRenderPipelineDescriptor new];
    d.label = @"present";
    d.vertexFunction = [lib newFunctionWithName:@"vs"];
    d.fragmentFunction = [lib newFunctionWithName:@"fs"];
    d.colorAttachments[0].pixelFormat = layer_.pixelFormat;
    present_ = [device_ newRenderPipelineStateWithDescriptor:d error:&err];
    return present_ ? true : fail("present: " + text(err));
  }

  bool begin() {
    if (sent_) flush();  // 앞에 낸 것이 끝난 뒤에 새 묶음을 연다
    if (cmd_) return true;
    cmd_ = [queue_ commandBuffer];
    if (!cmd_) return fail("command buffer");
    ++batch_id_;
    return true;
  }
  bool begin_pass() {
    if (labels_.size() >= kMaxTimed) flush();
    return begin();
  }
  void end_pass(const char* label) { labels_.push_back(label); }

  bool flush() {
    if (!cmd_) return true;
    @autoreleasepool {
      id<MTLCommandBuffer> c = std::exchange(cmd_, nil);
      pending_upload_ = 0;
      const bool sent = std::exchange(sent_, false);  // start_read가 이미 냈다
      if (!sent) [c commit];
      [c waitUntilCompleted];
      const auto labels = std::exchange(labels_, {});
      if (sent && c.status == MTLCommandBufferStatusError) read_ok_ = false;
      if (c.status == MTLCommandBufferStatusError) return fail("command buffer: " + text(c.error));
      if (samples_ && !labels.empty()) take_samples(labels);
    }
    return true;
  }

  void take_samples(const std::vector<std::string>& labels) {
    MTLTimestamp cpu = 0, gpu = 0;
    [device_ sampleTimestamps:&cpu gpuTimestamp:&gpu];
    // GPU 눈금 하나의 ns: CPU 시각(ns)과 나란히 잰 두 점으로 정한다
    const double ns = gpu > gpu0_ ? double(cpu - cpu0_) / double(gpu - gpu0_) : 1.0;
    NSData* data = [samples_ resolveCounterRange:NSMakeRange(0, labels.size() * 2)];
    if (!data || data.length < labels.size() * 2 * sizeof(MTLCounterResultTimestamp)) return;
    const auto* s = static_cast<const MTLCounterResultTimestamp*>(data.bytes);
    // 타일 GPU는 뒤 패스의 정점 단계를 앞 패스와 겹쳐 돌린다. 앞 패스가 끝난 뒤부터 세어 합이 실제 시간을 넘지 않게 한다
    uint64_t done = 0;
    for (size_t i = 0; i < labels.size() && timings_.size() < 4096; ++i) {
      const uint64_t a = s[i * 2].timestamp, b = s[i * 2 + 1].timestamp;
      if (a == MTLCounterErrorValue || b == MTLCounterErrorValue || b < a || !a) continue;
      const uint64_t from = std::max(a, done);
      timings_.push_back({labels[i], b > from ? double(b - from) * ns * 1e-6 : 0.0});
      done = std::max(done, b);
    }
  }

  id<MTLDevice> device_ = nil;
  id<MTLCommandQueue> queue_ = nil;
  id<MTLCommandBuffer> cmd_ = nil;  // 열린 묶음
  bool sent_ = false;               // cmd_를 이미 냈다 (start_read). 더 적을 수 없고 끝나기를 기다리기만 한다
  id<MTLBuffer> read_ = nil;        // start_read가 받는 곳 (다시 쓴다)
  NSUInteger read_size_ = 0;
  bool read_ok_ = false;
  id<MTLSamplerState> sampler_ = nil, repeat_sampler_ = nil;
  id<MTLCounterSampleBuffer> samples_ = nil;
  CAMetalLayer* layer_ = nil;  // 창 없는 장치면 nil
  id<MTLRenderPipelineState> present_ = nil;
  MTLTimestamp cpu0_ = 0, gpu0_ = 0;
  uint64_t batch_id_ = 0, pending_upload_ = 0;
  std::vector<std::string> labels_;
  std::vector<PassTiming> timings_;
  std::map<const char*, id<MTLLibrary>> libraries_;
  std::vector<Texture> textures_;
  std::vector<Buffer> buffers_;
  std::vector<Pipeline> pipelines_;
  std::vector<ComputePipeline> compute_pipelines_;
  std::vector<Accel> accels_;
  std::vector<bool> traced_;  // 다시 쓴다
  DeviceInfo info_{Backend::Metal, "", "", false};
  std::string error_;
};

}  // namespace

std::unique_ptr<Device> create_metal_device(const DeviceDesc& desc, std::string* error) {
  auto d = std::make_unique<MetalDevice>();
  if (!d->init(desc)) {
    if (error) *error = d->last_error();
    return nullptr;
  }
  return d;
}

}  // namespace prism::gpu
