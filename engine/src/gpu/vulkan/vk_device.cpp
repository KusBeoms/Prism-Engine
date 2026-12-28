// Vulkan 백엔드: 인스턴스, 장치, 오프스크린 색·깊이 타깃, 버퍼, 동적 렌더링 파이프라인, 픽셀 읽기.
// 기준: Vulkan 1.3 코어의 dynamic rendering과 synchronization2. 큐는 그래픽 하나(창이 있으면 표시도 같은 큐).
// 창에 보여 줄 때는 오프스크린 색 텍스처를 스왑체인 이미지로 blit한다(형식·크기 변환을 blit이 맡는다).
// macOS(MoltenVK)는 portability 확장을 켜야 장치가 보인다.
// 메모리는 아직 리소스마다 직접 할당한다. 버퍼는 호스트에서 보이는 메모리에 두고 계속 매핑해 둔다
// (제출은 끝날 때까지 기다리고, 묶음 안의 패스가 읽는 버퍼는 write_buffer가 명령으로 순서를 지켜 쓴다).
// 리소스가 많아지는 스트리밍 단계(C3)에서 VMA와 스테이징 업로드로 바꾼다.
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "prism/gpu/device.hpp"

namespace prism::gpu {
namespace {

#define VK_TRY(expr)                                               \
  do {                                                             \
    VkResult vk_try_r_ = (expr);                                   \
    if (vk_try_r_ != VK_SUCCESS) {                                 \
      fail(std::string(#expr) + " -> " + std::to_string(vk_try_r_)); \
      return {};                                                   \
    }                                                              \
  } while (0)

VkFormat to_vk(Format f) {
  switch (f) {
    case Format::Undefined: return VK_FORMAT_UNDEFINED;
    case Format::RGBA8Unorm: return VK_FORMAT_R8G8B8A8_UNORM;
    case Format::Depth32Float: return VK_FORMAT_D32_SFLOAT;
    case Format::RGBA16Float: return VK_FORMAT_R16G16B16A16_SFLOAT;
    case Format::BC1: return VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case Format::BC3: return VK_FORMAT_BC3_UNORM_BLOCK;
    case Format::BC5: return VK_FORMAT_BC5_UNORM_BLOCK;
    case Format::BC7: return VK_FORMAT_BC7_UNORM_BLOCK;
    case Format::R16Float: return VK_FORMAT_R16_SFLOAT;
    case Format::RG16Float: return VK_FORMAT_R16G16_SFLOAT;
    case Format::R32Float: return VK_FORMAT_R32_SFLOAT;
    case Format::RGBA32Float: return VK_FORMAT_R32G32B32A32_SFLOAT;
  }
  return VK_FORMAT_UNDEFINED;
}

VkFormat to_vk(VertexFormat f) {
  switch (f) {
    case VertexFormat::Float32x2: return VK_FORMAT_R32G32_SFLOAT;
    case VertexFormat::Float32x3: return VK_FORMAT_R32G32B32_SFLOAT;
    case VertexFormat::Float32x4: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case VertexFormat::Unorm8x4: return VK_FORMAT_R8G8B8A8_UNORM;
  }
  return VK_FORMAT_UNDEFINED;
}

VkCompareOp to_vk(CompareOp op) {
  switch (op) {
    case CompareOp::Always: return VK_COMPARE_OP_ALWAYS;
    case CompareOp::Greater: return VK_COMPARE_OP_GREATER;
    case CompareOp::GreaterEqual: return VK_COMPARE_OP_GREATER_OR_EQUAL;
  }
  return VK_COMPARE_OP_ALWAYS;
}

bool is_depth(Format f) { return f == Format::Depth32Float; }

struct Texture {
  VkImage image = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  VkImageView view = VK_NULL_HANDLE;
  VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
  TextureDesc desc;
  uint64_t bytes = 0;  // 드라이버가 말한 할당 크기
};

struct Pipeline {
  VkPipeline pipeline = VK_NULL_HANDLE;
  uint32_t uniform_size = 0;
  bool has_vertices = false;
  bool has_instances = false;  // slot 1 (인스턴스마다)
  uint32_t textures = 0;  // 쓰는 텍스처 수 (0~6)
  uint32_t frame_size = 0;  // binding 8 프레임 유니폼 (0이면 없음)
  bool storage = false;     // binding 9~11 저장 버퍼
  bool repeat = false;
  // 하드웨어 광선 질의 판: Draw::accel이 처음 올 때 만든다 (쓰지 않는 장면이 두 배로 컴파일하지 않게)
  struct RayQuery {
    PipelineDesc desc;  // shader는 쓰지 않는다 (아래 사본)
    std::string vertex_entry, fragment_entry;
    std::vector<uint32_t> spirv;
    VkPipeline pipeline = VK_NULL_HANDLE;
    bool failed = false;
  };
  std::shared_ptr<RayQuery> rq;
  // 디스크립터 배치 번호: 0 텍스처만, 1 + 프레임 유니폼, 2 + 저장 버퍼 (3 + 가속 구조는 광선 질의 판만)
  uint32_t layout_index() const { return storage ? 2 : frame_size ? 1 : 0; }
};

// 텍스처를 쓰는 디스크립터 세트의 열쇠: (유니폼 버퍼, 범위, 텍스처들, 샘플러)
struct TextureSetKey {
  uint32_t buffer = 0;
  uint32_t range = 0;
  uint32_t textures[kMaxTextures] = {};
  uint32_t count = 0;
  uint32_t frame = 0, frame_range = 0;  // 프레임 유니폼 버퍼와 범위
  uint32_t storage[kStorageBuffers] = {0, 0, 0};  // 저장 버퍼 (binding 9~11)
  uint32_t accel = 0;                             // 위층 가속 구조 (binding 18)
  bool repeat = false;
  auto tie() const {
    static_assert(kMaxTextures == 12, "열쇠에 텍스처를 모두 넣는다");
    return std::tie(buffer, range, textures[0], textures[1], textures[2], textures[3], textures[4], textures[5],
                    textures[6], textures[7], textures[8], textures[9], textures[10], textures[11], count, frame, frame_range, storage[0], storage[1], storage[2], accel, repeat);
  }
  bool uses_buffer(uint32_t b) const {
    return buffer == b || frame == b || storage[0] == b || storage[1] == b || storage[2] == b;
  }
  bool operator<(const TextureSetKey& o) const { return tie() < o.tie(); }
  bool uses(uint32_t t) const {
    for (uint32_t i = 0; i < count; ++i)
      if (textures[i] == t) return true;
    return false;
  }
};

// 계산 파이프라인: 배치(디스크립터 세트 배치와 파이프라인 배치)를 파이프라인마다 따로 만든다
struct ComputePipeline {
  VkPipeline pipeline = VK_NULL_HANDLE;
  VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
  VkPipelineLayout layout = VK_NULL_HANDLE;
  ComputePipelineDesc desc;
};
// 계산 파이프라인 핸들은 위 비트를 켜서 그리기 파이프라인과 나눈다
constexpr uint32_t kComputeBit = 0x80000000u;

struct Buffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  void* mapped = nullptr;
  BufferDesc desc;
  uint64_t bytes = 0;  // 드라이버가 말한 할당 크기
  uint64_t batch = 0;  // 마지막으로 이 버퍼를 읽은 묶음
};

constexpr uint32_t kAccelBinding = 18;

// 가속 구조가 쓰는 버퍼 (장치 주소가 있다). 핸들로 드러내지 않는다
struct RawBuffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  void* mapped = nullptr;
  VkDeviceAddress address = 0;
  uint64_t bytes = 0;
};

// start_read가 받는 버퍼
struct RawRead {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  void* mapped = nullptr;
  VkDeviceSize size = 0, used = 0;
};

struct Accel {
  VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
  VkDeviceAddress address = 0;
  std::shared_ptr<RawBuffer> block;  // 담긴 버퍼 (한 번에 지은 아래층들이 하나를 나눠 쓴다)
  uint32_t capacity = 0;             // 아래층은 삼각형 수, 위층은 담을 수 있는 인스턴스 수
  bool scene = false, opaque = true, fast = false;
  RawBuffer instances, scratch;  // 위층만: 프레임마다 다시 쓴다
  uint64_t batch = 0;            // 마지막으로 instances를 읽은 묶음
};

class VulkanDevice final : public Device {
public:
  ~VulkanDevice() override { destroy(); }

  bool init(const DeviceDesc& desc) {
    error_sink_ = desc.validation_error_sink;
    if (!create_instance(desc)) return false;
    if (desc.surface) {
      if (!desc.surface->create_surface) return fail("surface: create_surface missing");
      uint64_t raw = desc.surface->create_surface(static_cast<void*>(instance_));
      if (!raw) return fail("surface: create_surface failed");
      std::memcpy(&surface_, &raw, sizeof surface_);  // 32비트에서는 VkSurfaceKHR가 uint64, 64비트에서는 포인터
    }
    if (!pick_device()) return false;
    if (!create_device()) return false;
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool.queueFamilyIndex = queue_family_;
    if (vkCreateCommandPool(device_, &pool, nullptr, &pool_) != VK_SUCCESS) return fail("command pool");
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool = pool_;
    alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    alloc.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(device_, &alloc, &cmd_) != VK_SUCCESS) return fail("command buffer");
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (vkCreateFence(device_, &fence, nullptr, &fence_) != VK_SUCCESS) return fail("fence");
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    if (vkCreatePipelineLayout(device_, &layout, nullptr, &empty_layout_) != VK_SUCCESS) return fail("layout");
    // 유니폼 하나(group 0, binding 0, 동적 오프셋)를 쓰는 파이프라인의 배치
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo dsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dsl.bindingCount = 1;
    dsl.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(device_, &dsl, nullptr, &uniform_set_layout_) != VK_SUCCESS)
      return fail("descriptor set layout");
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &uniform_set_layout_;
    if (vkCreatePipelineLayout(device_, &layout, nullptr, &uniform_layout_) != VK_SUCCESS) return fail("layout");
    // 유니폼 + 텍스처(binding 1) + 샘플러(binding 2) + 텍스처(binding 3~7, 12~15) [+ 프레임 유니폼(binding 8)]
    // [+ 저장 버퍼(binding 9~11)]: 텍스처 수(1~10)와 (없음, 프레임 유니폼, + 저장 버퍼, + 가속 구조)마다 배치 하나
    for (uint32_t f = 0; f < (ray_query_ ? 4u : 3u); ++f)
      for (uint32_t n = 1; n <= kMaxTextures; ++n) {
        VkDescriptorSetLayoutBinding tex_bindings[kMaxTextures + 4 + kStorageBuffers]{};
        tex_bindings[0] = binding;
        uint32_t k = 1;
        for (uint32_t i = 0; i < n; ++i) {
          VkDescriptorSetLayoutBinding& b = tex_bindings[k++];
          b.binding = texture_binding(i);
          b.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
          b.descriptorCount = 1;
          b.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutBinding& sb = tex_bindings[k++];
        sb.binding = 2;
        sb.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        sb.descriptorCount = 1;
        sb.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        if (f) {
          VkDescriptorSetLayoutBinding& fb = tex_bindings[k++];
          fb.binding = 8;
          fb.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
          fb.descriptorCount = 1;
          fb.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        if (f >= 2)
          for (uint32_t i = 0; i < kStorageBuffers; ++i) {
            VkDescriptorSetLayoutBinding& stb = tex_bindings[k++];
            stb.binding = 9 + i;
            stb.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            stb.descriptorCount = 1;
            stb.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
          }
        if (f == 3) {
          VkDescriptorSetLayoutBinding& ab = tex_bindings[k++];
          ab.binding = kAccelBinding;
          ab.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
          ab.descriptorCount = 1;
          ab.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        dsl.bindingCount = k;
        dsl.pBindings = tex_bindings;
        if (vkCreateDescriptorSetLayout(device_, &dsl, nullptr, &texture_set_layouts_[f][n - 1]) != VK_SUCCESS)
          return fail("descriptor set layout (texture)");
        layout.pSetLayouts = &texture_set_layouts_[f][n - 1];
        if (vkCreatePipelineLayout(device_, &layout, nullptr, &texture_layouts_[f][n - 1]) != VK_SUCCESS)
          return fail("layout");
      }
    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
    // 밉이 있는 텍스처는 단계 사이를 선형으로 섞는다 (밉이 하나뿐이면 늘 0단계)
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.maxLod = VK_LOD_CLAMP_NONE;
    if (vkCreateSampler(device_, &sci, nullptr, &sampler_) != VK_SUCCESS) return fail("sampler");
    // 재질 그림: 되풀이, 비스듬한 바닥이 흐려지지 않게 비등방 필터 (장치가 받으면 8배)
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    if (anisotropy_ > 1.0f) {
      sci.anisotropyEnable = VK_TRUE;
      sci.maxAnisotropy = anisotropy_;
    }
    if (vkCreateSampler(device_, &sci, nullptr, &repeat_sampler_) != VK_SUCCESS) return fail("sampler");
    VkDescriptorPoolSize pool_sizes[7] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, kMaxUniformSets},
                                          {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kMaxUniformSets * kMaxTextures},
                                          {VK_DESCRIPTOR_TYPE_SAMPLER, kMaxUniformSets},
                                          {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kMaxUniformSets},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kMaxUniformSets * kComputeBuffers},
                                          {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kMaxUniformSets * kComputeImages},
                                          {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, kMaxUniformSets}};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;  // 텍스처를 지우면 그 세트도 돌려준다
    dp.maxSets = kMaxUniformSets;
    dp.poolSizeCount = ray_query_ ? 7 : 6;  // 확장을 켜지 않은 장치에는 가속 구조 꼴이 없다
    dp.pPoolSizes = pool_sizes;
    if (vkCreateDescriptorPool(device_, &dp, nullptr, &descriptor_pool_) != VK_SUCCESS) return fail("descriptor pool");
    if (timestamp_period_ > 0) {
      VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
      qp.queryType = VK_QUERY_TYPE_TIMESTAMP;
      qp.queryCount = kMaxTimed * 2;
      if (vkCreateQueryPool(device_, &qp, nullptr, &query_pool_) != VK_SUCCESS) query_pool_ = VK_NULL_HANDLE;
    }
    return true;
  }

  bool gpu_timers() const override { return query_pool_ != VK_NULL_HANDLE; }
  std::vector<PassTiming> take_timings() override {
    flush();
    return std::exchange(timings_, {});
  }

  DeviceInfo info() const override { return info_; }
  uint32_t validation_errors() const override { return validation_errors_; }
  std::string last_error() const override { return error_; }

  TextureHandle create_texture(const TextureDesc& desc) override {
    Texture t;
    t.desc = desc;
    const bool volume = desc.depth > 1;
    if (volume && (is_depth(desc.format) || is_block_compressed(desc.format) || desc.mips > 1)) {
      fail("create_texture: 3D textures take a color format and one mip");
      return {};
    }
    if (desc.storage && !is_storage_format(desc.format)) {
      fail("create_texture: storage textures take RGBA8, RGBA16F, R32F or RGBA32F");
      return {};
    }
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = volume ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ici.format = to_vk(desc.format);
    ici.extent = {desc.width, desc.height, volume ? desc.depth : 1};
    ici.mipLevels = std::max(1u, desc.mips);
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    if (!supports(desc.format)) {
      fail("create_texture: format not supported by this device");
      return {};
    }
    ici.usage = is_depth(desc.format)                 ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
                : is_block_compressed(desc.format) ? VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                                                   : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                                         VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (volume) ici.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (desc.storage) ici.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VK_TRY(vkCreateImage(device_, &ici, nullptr, &t.image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device_, t.image, &req);
    t.memory = allocate(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (!t.memory) {
      vkDestroyImage(device_, t.image, nullptr);
      return {};
    }
    VK_TRY(vkBindImageMemory(device_, t.image, t.memory, 0));
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = t.image;
    vci.viewType = volume ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D;
    vci.format = ici.format;
    vci.subresourceRange = {aspect(desc.format), 0, ici.mipLevels, 0, 1};
    VK_TRY(vkCreateImageView(device_, &vci, nullptr, &t.view));
    t.bytes = req.size;
    track_texture(t.bytes, true);
    textures_.push_back(t);
    return {static_cast<uint32_t>(textures_.size())};
  }

  void destroy_texture(TextureHandle handle) override {
    Texture* t = texture(handle);
    if (!t || !t->image) return;
    flush();
    vkDeviceWaitIdle(device_);
    for (auto it = texture_sets_.begin(); it != texture_sets_.end();) {
      if (it->first.uses(handle.id)) {
        vkFreeDescriptorSets(device_, descriptor_pool_, 1, &it->second);
        it = texture_sets_.erase(it);
      } else {
        ++it;
      }
    }
    vkDestroyImageView(device_, t->view, nullptr);
    vkDestroyImage(device_, t->image, nullptr);
    vkFreeMemory(device_, t->memory, nullptr);
    track_texture(t->bytes, false);
    *t = Texture{};
  }

  BufferHandle create_buffer(const BufferDesc& desc, std::span<const uint8_t> initial) override {
    if (desc.size == 0 || initial.size() > desc.size) {
      fail("create_buffer: bad size");
      return {};
    }
    Buffer b;
    b.desc = desc;
    b.desc.size = (desc.size + 3) & ~uint64_t(3);
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = b.desc.size;
    if (desc.usage & BufferUsage::Vertex) bci.usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    if (desc.usage & BufferUsage::Index) bci.usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
    bci.usage |= VK_BUFFER_USAGE_TRANSFER_DST_BIT;  // 묶음 안에서 고쳐 쓰기 (write_buffer)
    if (desc.usage & BufferUsage::Uniform) bci.usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    if (desc.usage & BufferUsage::Storage) bci.usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if (desc.usage & BufferUsage::Indirect) bci.usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;
    VK_TRY(vkCreateBuffer(device_, &bci, nullptr, &b.buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, b.buffer, &req);
    b.memory = allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (!b.memory) {
      vkDestroyBuffer(device_, b.buffer, nullptr);
      return {};
    }
    b.bytes = req.size;
    track_buffer(b.bytes, true);
    buffers_.push_back(b);  // 실패해도 destroy()가 지우도록 먼저 넣는다
    Buffer& stored = buffers_.back();
    VK_TRY(vkBindBufferMemory(device_, stored.buffer, stored.memory, 0));
    VK_TRY(vkMapMemory(device_, stored.memory, 0, VK_WHOLE_SIZE, 0, &stored.mapped));
    std::memset(stored.mapped, 0, size_t(stored.desc.size));
    if (!initial.empty()) std::memcpy(stored.mapped, initial.data(), initial.size());
    return {static_cast<uint32_t>(buffers_.size())};
  }

  void destroy_buffer(BufferHandle handle) override {
    Buffer* b = buffer(handle);
    if (!b) return;
    flush();
    vkDeviceWaitIdle(device_);
    for (auto it = uniform_sets_.begin(); it != uniform_sets_.end();) {
      if (it->first.first == handle.id) {
        vkFreeDescriptorSets(device_, descriptor_pool_, 1, &it->second);
        it = uniform_sets_.erase(it);
      } else {
        ++it;
      }
    }
    for (auto it = texture_sets_.begin(); it != texture_sets_.end();) {
      if (it->first.uses_buffer(handle.id)) {
        vkFreeDescriptorSets(device_, descriptor_pool_, 1, &it->second);
        it = texture_sets_.erase(it);
      } else {
        ++it;
      }
    }
    vkDestroyBuffer(device_, b->buffer, nullptr);
    vkFreeMemory(device_, b->memory, nullptr);
    track_buffer(b->bytes, false);
    *b = Buffer{};
  }

  void write_buffer(BufferHandle handle, uint64_t offset, std::span<const uint8_t> bytes) override {
    Buffer* b = buffer(handle);
    if (!b || !b->mapped || offset % 4 || bytes.size() % 4 || offset + bytes.size() > b->desc.size) {
      fail("write_buffer: bad buffer or range");
      return;
    }
    if (bytes.empty()) return;
    if (batch_open_ && b->batch == batch_id_) {
      // 앞에 기록한 패스가 이 버퍼를 읽는다: 바로 쓰면 그 패스까지 새 값을 본다. 작은 것은 명령으로 순서를 지켜 쓴다
      if (bytes.size() <= 65536 && !batch_sent_) {
        memory_barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
                       VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        vkCmdUpdateBuffer(cmd_, b->buffer, offset, bytes.size(), bytes.data());
        return;
      }
      flush();
    }
    std::memcpy(static_cast<uint8_t*>(b->mapped) + offset, bytes.data(), bytes.size());
  }

  bool write_texture(TextureHandle handle, std::span<const uint8_t> rgba) override {
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format) || is_block_compressed(t->desc.format)) return fail("write_texture: bad texture");
    if (t->desc.mips > 1) {
      const std::span<const uint8_t> one[1] = {rgba};
      return upload_texture(handle, one);
    }
    const uint32_t layers = std::max(1u, t->desc.depth);
    VkDeviceSize size = VkDeviceSize(t->desc.width) * t->desc.height * layers * bytes_per_pixel(t->desc.format);
    if (rgba.size() != size) return fail("write_texture: size must be width*height*depth*bytes_per_pixel");
    VkBuffer staging = VK_NULL_HANDLE;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateBuffer(device_, &bci, nullptr, &staging) != VK_SUCCESS) return fail("write_texture: buffer");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, staging, &req);
    VkDeviceMemory memory = allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    void* mapped = nullptr;
    bool ok = memory && vkBindBufferMemory(device_, staging, memory, 0) == VK_SUCCESS &&
              vkMapMemory(device_, memory, 0, size, 0, &mapped) == VK_SUCCESS;
    if (ok) {
      std::memcpy(mapped, rgba.data(), rgba.size());
      vkUnmapMemory(device_, memory);
      ok = begin();
    }
    if (ok) {
      transition(*t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT, /*discard=*/true);
      VkBufferImageCopy region{};
      region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
      region.imageExtent = {t->desc.width, t->desc.height, layers};
      vkCmdCopyBufferToImage(cmd_, staging, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
      transition(*t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
      ok = submit_and_wait();
    }
    vkDestroyBuffer(device_, staging, nullptr);
    if (memory) vkFreeMemory(device_, memory, nullptr);
    return ok;
  }

  bool supports(Format f) const override { return !is_block_compressed(f) || bc_; }

  bool upload_texture(TextureHandle handle, std::span<const std::span<const uint8_t>> levels) override {
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) return fail("upload_texture: bad texture");
    const uint32_t mips = std::max(1u, t->desc.mips);
    if (levels.empty() || levels.size() > mips) return fail("upload_texture: level count");
    VkDeviceSize total = 0;
    for (uint32_t i = 0; i < levels.size(); ++i) {
      if (levels[i].size() != mip_bytes(t->desc.format, t->desc.width, t->desc.height, i))
        return fail("upload_texture: level " + std::to_string(i) + " size");
      total += (levels[i].size() + 15) & ~VkDeviceSize(15);
    }
    VkBuffer staging = VK_NULL_HANDLE;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = total;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateBuffer(device_, &bci, nullptr, &staging) != VK_SUCCESS) return fail("upload_texture: buffer");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, staging, &req);
    VkDeviceMemory memory = allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    void* mapped = nullptr;
    bool ok = memory && vkBindBufferMemory(device_, staging, memory, 0) == VK_SUCCESS &&
              vkMapMemory(device_, memory, 0, total, 0, &mapped) == VK_SUCCESS;
    std::vector<VkBufferImageCopy> regions;
    if (ok) {
      VkDeviceSize off = 0;
      for (uint32_t i = 0; i < levels.size(); ++i) {
        std::memcpy(static_cast<uint8_t*>(mapped) + off, levels[i].data(), levels[i].size());
        VkBufferImageCopy r{};
        r.bufferOffset = off;
        r.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
        r.imageExtent = {mip_size(t->desc.width, i), mip_size(t->desc.height, i), 1};
        regions.push_back(r);
        off += (levels[i].size() + 15) & ~VkDeviceSize(15);
      }
      vkUnmapMemory(device_, memory);
      ok = begin();
    }
    if (ok) {
      transition(*t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_WRITE_BIT, /*discard=*/true);
      vkCmdCopyBufferToImage(cmd_, staging, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(regions.size()),
                             regions.data());
      transition(*t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                 VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
      ok = submit_and_wait();
    }
    vkDestroyBuffer(device_, staging, nullptr);
    if (memory) vkFreeMemory(device_, memory, nullptr);
    return ok;
  }

  PipelineHandle create_pipeline(const PipelineDesc& desc) override {
    if (!desc.shader || !desc.shader->spirv || desc.shader->spirv_words == 0) {
      fail("pipeline: shader has no SPIR-V");
      return {};
    }
    const uint32_t ntex = desc.texture_count();
    if ((ntex && !desc.uniform_size) || ntex > kMaxTextures || (desc.frame_uniform_size && !ntex) ||
        desc.frame_uniform_size > kMaxFrameUniform || (desc.storage && !desc.frame_uniform_size)) {
      fail("pipeline: texture needs a uniform block (at most 12 textures; frame block needs textures, <= 16 KiB; "
           "storage needs a frame block)");
      return {};
    }
    Pipeline p;
    p.uniform_size = desc.uniform_size;
    p.frame_size = desc.frame_uniform_size;
    p.storage = desc.storage;
    p.has_vertices = desc.vertex.stride > 0;
    p.has_instances = p.has_vertices && desc.instance.stride > 0;
    p.textures = ntex;
    p.repeat = desc.repeat;
    p.pipeline = build_graphics(desc, {desc.shader->spirv, desc.shader->spirv_words},
                                ntex ? texture_layouts_[p.layout_index()][ntex - 1]
                                     : desc.uniform_size ? uniform_layout_ : empty_layout_);
    if (!p.pipeline) return {};
    if (ray_query_ && desc.storage && desc.shader->spirv_rq) {
      p.rq = std::make_shared<Pipeline::RayQuery>();
      p.rq->desc = desc;
      p.rq->desc.shader = nullptr;
      p.rq->vertex_entry = desc.vertex_entry;
      p.rq->fragment_entry = desc.fragment_entry;
      p.rq->spirv.assign(desc.shader->spirv_rq, desc.shader->spirv_rq + desc.shader->spirv_rq_words);
    }
    pipelines_.push_back(p);
    return {static_cast<uint32_t>(pipelines_.size())};
  }

  VkPipeline build_graphics(const PipelineDesc& desc, std::span<const uint32_t> spirv, VkPipelineLayout layout) {
    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smci.codeSize = spirv.size_bytes();
    smci.pCode = spirv.data();
    VkShaderModule module = VK_NULL_HANDLE;
    VK_TRY(vkCreateShaderModule(device_, &smci, nullptr, &module));

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = module;
    stages[0].pName = desc.vertex_entry;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = module;
    stages[1].pName = desc.fragment_entry;

    VkPipelineVertexInputStateCreateInfo vin{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    const VkVertexInputBindingDescription vbindings[2] = {{0, desc.vertex.stride, VK_VERTEX_INPUT_RATE_VERTEX},
                                                          {1, desc.instance.stride, VK_VERTEX_INPUT_RATE_INSTANCE}};
    VkVertexInputAttributeDescription vattrs[8]{};
    if (desc.vertex.stride > 0) {
      uint32_t n = 0;
      for (uint32_t slot = 0; slot < (desc.instance.stride ? 2u : 1u); ++slot) {
        const VertexLayout& l = slot ? desc.instance : desc.vertex;
        for (uint32_t i = 0; i < l.attribute_count && i < 4; ++i)
          vattrs[n++] = {l.attributes[i].location, slot, to_vk(l.attributes[i].format), l.attributes[i].offset};
      }
      vin.vertexBindingDescriptionCount = desc.instance.stride ? 2 : 1;
      vin.pVertexBindingDescriptions = vbindings;
      vin.vertexAttributeDescriptionCount = n;
      vin.pVertexAttributeDescriptions = vattrs;
    }
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = desc.cull == CullMode::Back ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
    // naga가 WGSL을 SPIR-V로 바꿀 때 y를 뒤집어서 화면에 보이는 그림이 WebGPU와 같다.
    // 그래서 앞면도 WebGPU처럼 COUNTER_CLOCKWISE다(lavapipe에서 확인: CLOCKWISE면 상자 안쪽 면이 보였다).
    // scene 테스트의 감김 검사(앞면 삼각형은 보이고 뒷면은 안 보임)가 두 백엔드에서 이 짝을 지킨다.
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blend{};
    const Blend mode = desc.effective_blend();
    if (mode != Blend::Off) {
      blend.blendEnable = VK_TRUE;
      blend.colorBlendOp = VK_BLEND_OP_ADD;
      blend.alphaBlendOp = VK_BLEND_OP_ADD;
      if (mode == Blend::Add) {
        blend.srcColorBlendFactor = blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.srcAlphaBlendFactor = blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      } else if (mode == Blend::Multiply) {
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
      } else {
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.srcAlphaBlendFactor = mode == Blend::Over ? VK_BLEND_FACTOR_ZERO : VK_BLEND_FACTOR_ONE;
        blend.dstAlphaBlendFactor = mode == Blend::Over ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
      }
    }
    static_assert(VK_COLOR_COMPONENT_R_BIT == 1 && VK_COLOR_COMPONENT_G_BIT == 2 && VK_COLOR_COMPONENT_B_BIT == 4 &&
                  VK_COLOR_COMPONENT_A_BIT == 8);
    blend.colorWriteMask = desc.write_mask;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;
    VkDynamicState dyn_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dyn_states;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    if (desc.depth_format != Format::Undefined) {
      ds.depthTestEnable = VK_TRUE;
      ds.depthWriteEnable = desc.depth_write ? VK_TRUE : VK_FALSE;
      ds.depthCompareOp = to_vk(desc.depth_compare);
    }
    VkFormat color = to_vk(desc.color_format);
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &color;
    rendering.depthAttachmentFormat = to_vk(desc.depth_format);

    VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gp.pNext = &rendering;
    gp.stageCount = 2;
    gp.pStages = stages;
    gp.pVertexInputState = &vin;
    gp.pInputAssemblyState = &ia;
    gp.pViewportState = &vp;
    gp.pRasterizationState = &rs;
    gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds;
    gp.pColorBlendState = &cb;
    gp.pDynamicState = &dyn;
    gp.layout = layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkResult r = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &gp, nullptr, &pipeline);
    vkDestroyShaderModule(device_, module, nullptr);
    if (r != VK_SUCCESS) {
      fail("vkCreateGraphicsPipelines -> " + std::to_string(r));
      return VK_NULL_HANDLE;
    }
    return pipeline;
  }

  // 이 그리기를 광선 질의 판으로 할 것인가 (처음이면 그 판을 만든다)
  bool use_ray_query(const Draw& d, Pipeline& p) {
    if (!d.accel.id || !p.rq || p.rq->failed) return false;
    const Accel* a = accel(d.accel);
    if (!a || !a->scene) return false;
    Pipeline::RayQuery& rq = *p.rq;
    if (!rq.pipeline) {
      rq.desc.vertex_entry = rq.vertex_entry.c_str();
      rq.desc.fragment_entry = rq.fragment_entry.c_str();
      rq.pipeline = build_graphics(rq.desc, rq.spirv, texture_layouts_[3][p.textures - 1]);
      if (!rq.pipeline) {
        rq.failed = true;  // 소프트웨어 판으로 그린다
        std::fprintf(stderr, "[vulkan] 광선 질의 파이프라인 %s: %s\n", rq.fragment_entry.c_str(), error_.c_str());
        return false;
      }
    }
    return true;
  }

  bool ray_query() const override { return ray_query_; }

  bool build_mesh_accels(std::span<const MeshAccelDesc> meshes, std::span<AccelHandle> out) override {
    if (!ray_query_ || meshes.size() != out.size()) return fail("build_mesh_accels: not supported or bad size");
    bool all = true;
    for (size_t at = 0; at < meshes.size();) {
      // 한 번에 짓는 크기를 묶는다: 큰 도시를 처음 올릴 때 정점 사본과 작업 버퍼가 한꺼번에 잡히지 않게
      constexpr uint64_t kChunk = 64ull << 20;
      size_t end = at;
      uint64_t bytes = 0;
      while (end < meshes.size() && (end == at || bytes + meshes[end].positions.size_bytes() <= kChunk))
        bytes += meshes[end++].positions.size_bytes();
      if (at) flush();
      if (!build_mesh_chunk(meshes.subspan(at, end - at), out.subspan(at, end - at), bytes)) all = false;
      at = end;
    }
    return all;
  }

  bool build_scene_accel(AccelHandle& handle, std::span<const AccelInstance> instances) override {
    if (!ray_query_) return fail("build_scene_accel: not supported");
    const uint32_t n = uint32_t(instances.size());
    VkAccelerationStructureGeometryKHR geo{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    geo.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    geo.geometry.instances.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
    VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    info.geometryCount = 1;
    info.pGeometries = &geo;
    Accel* a = accel(handle);
    if (!a || !a->scene || a->capacity < n) {
      Accel next;
      next.scene = true;
      next.capacity = std::max(64u, n + n / 2);
      VkAccelerationStructureBuildSizesInfoKHR sizes{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
      accel_fn_.sizes(device_, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &next.capacity, &sizes);
      next.block = make_block(sizes.accelerationStructureSize);
      if (!next.block) return false;
      if (!make_raw(next.instances, next.capacity * sizeof(VkAccelerationStructureInstanceKHR),
                    VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, true) ||
          !make_raw(next.scratch, sizes.buildScratchSize + scratch_align_, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false) ||
          !create_accel(next, 0, sizes.accelerationStructureSize)) {
        free_accel(next);
        return false;
      }
      if (a) destroy_accels(std::span<const AccelHandle>(&handle, 1));
      accels_.push_back(next);
      handle = {uint32_t(accels_.size())};
      a = &accels_.back();
    }
    if (batch_open_ && a->batch == batch_id_) flush();  // 앞에 기록한 짓기가 아직 이 목록을 읽지 않았다
    auto* rows = static_cast<VkAccelerationStructureInstanceKHR*>(a->instances.mapped);
    for (uint32_t i = 0; i < n; ++i) {
      const Accel* mesh = accel(instances[i].mesh);
      VkAccelerationStructureInstanceKHR row{};
      static_assert(sizeof row.transform == sizeof instances[i].transform);
      std::memcpy(&row.transform, instances[i].transform, sizeof row.transform);
      row.instanceCustomIndex = instances[i].custom_index & 0xffffffu;
      row.mask = 0xffu;
      row.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR & 0xffu;
      row.accelerationStructureReference = mesh && !mesh->scene ? mesh->address : 0;  // 0이면 광선이 닿지 않는다
      std::memcpy(rows + i, &row, sizeof row);
    }
    geo.geometry.instances.data.deviceAddress = a->instances.address;
    info.dstAccelerationStructure = a->handle;
    info.scratchData.deviceAddress = align_up(a->scratch.address, scratch_align_);
    if (!begin_pass()) return false;
    a->batch = batch_id_;
    const VkAccelerationStructureBuildRangeInfoKHR range{n, 0, 0, 0};
    const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
    accel_fn_.build(cmd_, 1, &info, &ranges);
    end_pass("prism.render/accel");
    return true;
  }

  void destroy_accels(std::span<const AccelHandle> handles) override {
    flush();  // 기록해 둔 패스가 읽을 수 있다 (flush는 끝날 때까지 기다린다)
    for (AccelHandle h : handles) {
      Accel* a = accel(h);
      if (!a) continue;
      if (a->scene)
        for (auto it = texture_sets_.begin(); it != texture_sets_.end();) {
          if (it->first.accel == h.id) {
            vkFreeDescriptorSets(device_, descriptor_pool_, 1, &it->second);
            it = texture_sets_.erase(it);
          } else {
            ++it;
          }
        }
      free_accel(*a);
      *a = Accel{};
    }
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
    // 디스크립터 세트는 기록 전에 만든다(실패하면 아무것도 제출하지 않는다).
    std::vector<VkDescriptorSet> sets(draws.size(), VK_NULL_HANDLE);
    std::vector<uint8_t> traced(draws.size(), 0);  // 광선 질의 판으로 그리는 것
    std::vector<Texture*> sampled;
    for (size_t i = 0; i < draws.size(); ++i) {
      const Draw& d = draws[i];
      Pipeline* p = pipeline(d.pipeline);
      if (!p || !p->uniform_size) continue;
      if (p->textures) {
        for (uint32_t k = 0; k < p->textures; ++k) {
          Texture* st = texture(k == 0 ? d.texture : d.more[k - 1]);
          if (!st || is_depth(st->desc.format) || st == t || st->desc.depth > 1) {
            fail("render: draw needs 2D color textures that are not the pass target");
            return;
          }
          if (std::find(sampled.begin(), sampled.end(), st) == sampled.end()) sampled.push_back(st);
        }
        traced[i] = use_ray_query(d, *p);
        sets[i] = texture_set(d, *p, traced[i] != 0);
      } else {
        sets[i] = uniform_set(d.uniforms, p->uniform_size);
      }
      if (!sets[i]) return;
    }
    if (!begin_pass()) return;
    for (const Draw& d : draws) {
      for (BufferHandle h : {d.vertices, d.indices, d.uniforms, d.frame_uniforms, d.indirect}) use(h);
      for (BufferHandle h : d.storage) use(h);
    }
    for (Texture* st : sampled)
      if (st->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
        // 계산 셰이더가 채운 지도는 정점 셰이더도 읽는다 (바다 파도). 다른 그림은 정점을 기다리게 하지 않는다 (타일 GPU가 패스를 겹쳐 돌린다)
        transition(*st, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | (st->desc.storage ? VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT : VK_PIPELINE_STAGE_2_NONE),
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    transition(*t, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
               VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                   (pass.load ? VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT : VK_ACCESS_2_NONE));
    VkRenderingAttachmentInfo depth_info{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (depth) {
      // 지우는 패스는 이전 내용을 버린다(discard: UNDEFINED에서 옮김). 이어 그리는 패스는 둔다.
      transition(*depth, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 /*discard=*/!pass.load_depth);
      depth_info.imageView = depth->view;
      depth_info.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
      depth_info.loadOp = pass.load_depth ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
      depth_info.storeOp = pass.keep_depth ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
      depth_info.clearValue.depthStencil.depth = pass.clear_depth;
    }
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = t->view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = pass.load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    std::memcpy(color.clearValue.color.float32, pass.clear, sizeof pass.clear);
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, {t->desc.width, t->desc.height}};
    ri.layerCount = 1;
    ri.colorAttachmentCount = 1;
    ri.pColorAttachments = &color;
    if (depth) ri.pDepthAttachment = &depth_info;
    vkCmdBeginRendering(cmd_, &ri);
    VkViewport viewport{0, 0, float(t->desc.width), float(t->desc.height), 0, 1};
    const VkRect2D full{{0, 0}, {t->desc.width, t->desc.height}};
    vkCmdSetViewport(cmd_, 0, 1, &viewport);
    vkCmdSetScissor(cmd_, 0, 1, &full);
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
        VkRect2D r;
        if (!clip_to(d.clip_rect, t->desc.width, t->desc.height, r)) continue;  // 보이는 곳이 없다
        vkCmdSetScissor(cmd_, 0, 1, &r);
        clipped = true;
      } else if (clipped) {
        vkCmdSetScissor(cmd_, 0, 1, &full);
        clipped = false;
      }
      vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, traced[i] ? p->rq->pipeline : p->pipeline);
      if (sets[i]) {
        vkCmdBindDescriptorSets(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                p->textures ? texture_layouts_[traced[i] ? 3 : p->layout_index()][p->textures - 1] : uniform_layout_,
                                0, 1, &sets[i], 1,
                                &d.uniform_offset);
      }
      if (vb) {
        VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(cmd_, 0, 1, &vb->buffer, &zero);
        if (inst) {
          const VkDeviceSize at = d.instance_offset;
          vkCmdBindVertexBuffers(cmd_, 1, 1, &inst->buffer, &at);
        }
      }
      Buffer* args = d.indirect.id ? buffer(d.indirect) : nullptr;
      if (d.indirect.id && (!args || !(args->desc.usage & BufferUsage::Indirect) || d.indirect_offset % 4)) continue;
      if (Buffer* ib = d.indices.id ? buffer(d.indices) : nullptr) {
        vkCmdBindIndexBuffer(cmd_, ib->buffer, 0, VK_INDEX_TYPE_UINT32);
        if (args)
          vkCmdDrawIndexedIndirect(cmd_, args->buffer, d.indirect_offset, 1, 0);
        else
          vkCmdDrawIndexed(cmd_, d.count, d.instances, d.first_index, d.base_vertex, 0);
      } else if (args) {
        vkCmdDrawIndirect(cmd_, args->buffer, d.indirect_offset, 1, 0);
      } else {
        vkCmdDraw(cmd_, d.count, d.instances, 0, 0);
      }
    }
    vkCmdEndRendering(cmd_);
    end_pass(pass.label ? pass.label : "pass");
  }

  bool present(TextureHandle handle, uint32_t width, uint32_t height) override {
    if (!surface_) return fail("present: device has no surface");
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format)) return fail("present: bad color texture");
    if (width == 0 || height == 0) return true;  // 창이 접혀 있다
    if (!swapchain_ || swap_dirty_ || width != swap_request_[0] || height != swap_request_[1]) {
      if (!create_swapchain(width, height)) return false;
      if (!swapchain_) return true;  // 표면 크기가 0(접힘)
    }
    uint32_t index = 0;
    VkResult r = vkAcquireNextImageKHR(device_, swapchain_, UINT64_MAX, acquire_semaphore_, VK_NULL_HANDLE, &index);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) {
      swap_dirty_ = true;  // 다음 프레임에 다시 만든다
      return true;
    }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return fail("vkAcquireNextImageKHR -> " + std::to_string(r));
    if (r == VK_SUBOPTIMAL_KHR) swap_dirty_ = true;
    if (!begin()) return false;
    transition(*t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkImage image = swap_images_[index];
    // 획득 세마포어를 BLIT 단계에서 기다리므로 같은 단계에서 배리어를 시작해 사슬을 잇는다.
    VkImageMemoryBarrier2 to_dst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    to_dst.srcStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT;
    to_dst.srcAccessMask = VK_ACCESS_2_NONE;
    to_dst.dstStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT;
    to_dst.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    to_dst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;  // 통째로 덮어쓴다
    to_dst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_dst.srcQueueFamilyIndex = to_dst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    to_dst.image = image;
    to_dst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &to_dst;
    vkCmdPipelineBarrier2(cmd_, &dep);
    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {int32_t(t->desc.width), int32_t(t->desc.height), 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstOffsets[1] = {int32_t(swap_extent_.width), int32_t(swap_extent_.height), 1};
    vkCmdBlitImage(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                   &blit, VK_FILTER_LINEAR);
    VkImageMemoryBarrier2 to_present = to_dst;
    to_present.srcStageMask = VK_PIPELINE_STAGE_2_BLIT_BIT;
    to_present.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    to_present.dstStageMask = VK_PIPELINE_STAGE_2_NONE;  // 표시 엔진은 세마포어로 기다린다
    to_present.dstAccessMask = VK_ACCESS_2_NONE;
    to_present.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_present.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    dep.pImageMemoryBarriers = &to_present;
    vkCmdPipelineBarrier2(cmd_, &dep);
    if (vkEndCommandBuffer(cmd_) != VK_SUCCESS) return fail("vkEndCommandBuffer");
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    wait.semaphore = acquire_semaphore_;
    wait.stageMask = VK_PIPELINE_STAGE_2_BLIT_BIT;
    VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    signal.semaphore = present_semaphores_[index];  // 이미지마다 따로: 표시가 아직 기다리는 세마포어를 다시 쓰지 않는다
    signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkCommandBufferSubmitInfo cbsi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cbsi.commandBuffer = cmd_;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.waitSemaphoreInfoCount = 1;
    si.pWaitSemaphoreInfos = &wait;
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cbsi;
    si.signalSemaphoreInfoCount = 1;
    si.pSignalSemaphoreInfos = &signal;
    if (vkQueueSubmit2(queue_, 1, &si, fence_) != VK_SUCCESS) return fail("vkQueueSubmit2 (present)");
    if (vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX) != VK_SUCCESS) return fail("vkWaitForFences");
    vkResetFences(device_, 1, &fence_);
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &present_semaphores_[index];
    pi.swapchainCount = 1;
    pi.pSwapchains = &swapchain_;
    pi.pImageIndices = &index;
    r = vkQueuePresentKHR(queue_, &pi);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) {
      swap_dirty_ = true;
      return true;
    }
    if (r != VK_SUCCESS) return fail("vkQueuePresentKHR -> " + std::to_string(r));
    return true;
  }

  bool start_read(TextureHandle handle) override {
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) return fail("start_read: bad texture");
    if (batch_sent_) flush();
    const VkDeviceSize size = VkDeviceSize(t->desc.width) * t->desc.height * bytes_per_pixel(t->desc.format);
    if (read_.size < size) {
      free_read();
      VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
      bci.size = size;
      bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
      VK_TRY(vkCreateBuffer(device_, &bci, nullptr, &read_.buffer));
      VkMemoryRequirements req;
      vkGetBufferMemoryRequirements(device_, read_.buffer, &req);
      // 통째로 읽으므로 CPU 캐시가 되는 메모리가 훨씬 빠르다. 없는 장치면 보통 것으로
      read_.memory = allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
      if (!read_.memory) read_.memory = allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
      if (!read_.memory || vkBindBufferMemory(device_, read_.buffer, read_.memory, 0) != VK_SUCCESS ||
          vkMapMemory(device_, read_.memory, 0, VK_WHOLE_SIZE, 0, &read_.mapped) != VK_SUCCESS) {
        free_read();
        return fail("start_read: readback buffer");
      }
      read_.size = size;
    }
    if (!begin_pass()) return false;
    transition(*t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {t->desc.width, t->desc.height, 1};
    vkCmdCopyImageToBuffer(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read_.buffer, 1, &region);
    memory_barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
    if (query_pool_)
      vkCmdWriteTimestamp2(cmd_, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, query_pool_, uint32_t(batch_labels_.size()) * 2 + 1);
    batch_labels_.push_back("prism.render/readback");
    read_.used = size;
    if (!submit()) {
      batch_open_ = false;
      return false;
    }
    batch_sent_ = read_ok_ = true;
    return true;
  }
  bool read_ready() override { return !batch_sent_ || vkGetFenceStatus(device_, fence_) != VK_NOT_READY; }
  void finish_read(ReadCallback done) override {
    if (batch_sent_) flush();
    if (std::exchange(read_ok_, false)) done(true, {static_cast<const uint8_t*>(read_.mapped), size_t(read_.used)});
    else done(false, {});
  }

  void read_texture(TextureHandle handle, ReadCallback done) override {
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format) || t->desc.depth > 1) {
      done(false, {});
      return;
    }
    VkDeviceSize size = VkDeviceSize(t->desc.width) * t->desc.height * bytes_per_pixel(t->desc.format);
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (vkCreateBuffer(device_, &bci, nullptr, &buffer) != VK_SUCCESS) {
      fail("readback buffer");
      done(false, {});
      return;
    }
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, buffer, &req);
    memory = allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    bool ok = memory && vkBindBufferMemory(device_, buffer, memory, 0) == VK_SUCCESS && begin();
    if (ok) {
      transition(*t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                 VK_ACCESS_2_TRANSFER_READ_BIT);
      VkBufferImageCopy region{};
      region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
      region.imageExtent = {t->desc.width, t->desc.height, 1};
      vkCmdCopyImageToBuffer(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
      VkBufferMemoryBarrier2 host{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2};
      host.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
      host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
      host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
      host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
      host.srcQueueFamilyIndex = host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
      host.buffer = buffer;
      host.size = VK_WHOLE_SIZE;
      VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
      dep.bufferMemoryBarrierCount = 1;
      dep.pBufferMemoryBarriers = &host;
      vkCmdPipelineBarrier2(cmd_, &dep);
      ok = submit_and_wait();
    }
    void* mapped = nullptr;
    if (ok && vkMapMemory(device_, memory, 0, size, 0, &mapped) == VK_SUCCESS) {
      done(true, {static_cast<const uint8_t*>(mapped), size_t(size)});
      vkUnmapMemory(device_, memory);
    } else {
      done(false, {});
    }
    vkDestroyBuffer(device_, buffer, nullptr);
    if (memory) vkFreeMemory(device_, memory, nullptr);
  }


  PipelineHandle create_compute_pipeline(const ComputePipelineDesc& desc) override {
    if (!desc.shader || !desc.shader->spirv || desc.shader->spirv_words == 0) {
      fail("compute pipeline: shader has no SPIR-V");
      return {};
    }
    if (desc.textures > kComputeTextures || desc.buffers > kComputeBuffers || desc.images > kComputeImages) {
      fail("compute pipeline: too many textures, buffers or images");
      return {};
    }
    for (uint32_t i = 0; i < desc.images; ++i)
      if (!is_storage_format(desc.image_format[i])) {
        fail("compute pipeline: image format must be RGBA8, RGBA16F, R32F or RGBA32F");
        return {};
      }
    ComputePipeline cp;
    cp.desc = desc;
    VkDescriptorSetLayoutBinding b[2 + kComputeTextures + kComputeBuffers + kComputeImages]{};
    uint32_t n = 0;
    auto add = [&](uint32_t binding, VkDescriptorType type) {
      b[n].binding = binding;
      b[n].descriptorType = type;
      b[n].descriptorCount = 1;
      b[n].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
      ++n;
    };
    if (desc.uniform_size) add(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC);
    if (desc.textures) add(1, VK_DESCRIPTOR_TYPE_SAMPLER);
    for (uint32_t i = 0; i < desc.textures; ++i) add(2 + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE);
    for (uint32_t i = 0; i < desc.buffers; ++i) add(6 + i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
    for (uint32_t i = 0; i < desc.images; ++i) add(10 + i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
    VkDescriptorSetLayoutCreateInfo dsl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dsl.bindingCount = n;
    dsl.pBindings = b;
    VK_TRY(vkCreateDescriptorSetLayout(device_, &dsl, nullptr, &cp.set_layout));
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &cp.set_layout;
    if (vkCreatePipelineLayout(device_, &pl, nullptr, &cp.layout) != VK_SUCCESS) {
      vkDestroyDescriptorSetLayout(device_, cp.set_layout, nullptr);
      fail("compute pipeline: layout");
      return {};
    }
    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smci.codeSize = desc.shader->spirv_words * 4;
    smci.pCode = desc.shader->spirv;
    VkShaderModule module = VK_NULL_HANDLE;
    VkResult r = vkCreateShaderModule(device_, &smci, nullptr, &module);
    if (r == VK_SUCCESS) {
      VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
      ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
      ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
      ci.stage.module = module;
      ci.stage.pName = desc.entry;
      ci.layout = cp.layout;
      r = vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &ci, nullptr, &cp.pipeline);
      vkDestroyShaderModule(device_, module, nullptr);
    }
    if (r != VK_SUCCESS) {
      vkDestroyPipelineLayout(device_, cp.layout, nullptr);
      vkDestroyDescriptorSetLayout(device_, cp.set_layout, nullptr);
      fail("vkCreateComputePipelines -> " + std::to_string(r));
      return {};
    }
    compute_pipelines_.push_back(cp);
    return {kComputeBit | static_cast<uint32_t>(compute_pipelines_.size())};
  }

  void compute(std::span<const Dispatch> dispatches, const char* label) override {
    count(dispatches);
    // 디스크립터 세트는 기록 전에 만든다 (실패하면 아무것도 제출하지 않는다). 묶음이 끝나면 돌려준다.
    std::vector<VkDescriptorSet> sets(dispatches.size(), VK_NULL_HANDLE);
    auto release = [&] {
      for (VkDescriptorSet s : sets)
        if (s) vkFreeDescriptorSets(device_, descriptor_pool_, 1, &s);
    };
    for (size_t i = 0; i < dispatches.size(); ++i) {
      const Dispatch& d = dispatches[i];
      ComputePipeline* cp = compute_pipeline(d.pipeline);
      if (!cp) {
        release();
        fail("compute: bad pipeline");
        return;
      }
      sets[i] = compute_set(d, *cp);
      if (!sets[i]) {
        release();
        return;
      }
    }
    if (!begin_pass()) {
      release();
      return;
    }
    batch_sets_.insert(batch_sets_.end(), sets.begin(), sets.end());
    for (const Dispatch& d : dispatches) {
      use(d.uniforms);
      use(d.indirect);
      for (BufferHandle h : d.buffers) use(h);
    }
    for (size_t i = 0; i < dispatches.size(); ++i) {
      const Dispatch& d = dispatches[i];
      ComputePipeline& cp = *compute_pipeline(d.pipeline);
      for (uint32_t k = 0; k < cp.desc.textures; ++k) {
        Texture* st = texture(d.textures[k]);
        if (st->layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
          transition(*st, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                     VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
      }
      for (uint32_t k = 0; k < cp.desc.images; ++k) {
        Texture* it = texture(d.images[k]);
        if (it->layout != VK_IMAGE_LAYOUT_GENERAL)
          transition(*it, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                     VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
      }
      vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_COMPUTE, cp.pipeline);
      vkCmdBindDescriptorSets(cmd_, VK_PIPELINE_BIND_POINT_COMPUTE, cp.layout, 0, 1, &sets[i],
                              cp.desc.uniform_size ? 1 : 0, &d.uniform_offset);
      if (Buffer* args = d.indirect.id ? buffer(d.indirect) : nullptr)
        vkCmdDispatchIndirect(cmd_, args->buffer, d.indirect_offset);
      else
        vkCmdDispatch(cmd_, d.x, d.y, d.z);
      // 다음 디스패치(또는 다음 패스·간접 인자·CPU 읽기)가 이 디스패치가 쓴 것을 본다
      memory_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
                     VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT |
                         VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT |
                         VK_ACCESS_2_HOST_READ_BIT);
    }
    end_pass(label ? label : "compute");
  }

  void read_buffer(BufferHandle handle, uint64_t offset, uint64_t size, ReadCallback done) override {
    // 버퍼는 CPU가 보는 메모리다: 기록해 둔 패스를 끝내고 바로 읽는다
    flush();
    Buffer* b = buffer(handle);
    if (!b || !b->mapped || offset + size > b->desc.size) {
      fail("read_buffer: bad buffer or range");
      done(false, {});
      return;
    }
    done(true, {static_cast<const uint8_t*>(b->mapped) + offset, size_t(size)});
  }

private:
  bool fail(std::string what) {
    error_ = std::move(what);
    return false;
  }

  static VKAPI_ATTR VkBool32 VKAPI_CALL on_debug(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                  VkDebugUtilsMessageTypeFlagsEXT,
                                                  const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    auto* self = static_cast<VulkanDevice*>(user);
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
      ++self->validation_errors_;
      if (self->error_sink_) ++*self->error_sink_;
      std::fprintf(stderr, "[vulkan] %s\n", data && data->pMessage ? data->pMessage : "");
    }
    return VK_FALSE;
  }

  bool create_instance(const DeviceDesc& desc) {
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());
    bool has_validation = false;
    for (auto& l : layers)
      if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) has_validation = true;
    bool validation = desc.validation && has_validation;

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Prism Engine";
    app.pEngineName = "Prism";
    app.apiVersion = VK_API_VERSION_1_3;
    std::vector<const char*> layer_names, extensions;
    if (validation) {
      layer_names.push_back("VK_LAYER_KHRONOS_validation");
      extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
    if (desc.surface)
      for (const char* e : desc.surface->instance_extensions) extensions.push_back(e);
    // macOS의 MoltenVK처럼 완전히 맞지 않는 구현은 이 확장을 켜고 플래그를 줘야 목록에 나온다.
    uint32_t ext_count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &ext_count, nullptr);
    std::vector<VkExtensionProperties> available(ext_count);
    vkEnumerateInstanceExtensionProperties(nullptr, &ext_count, available.data());
    bool portability = false;
    for (auto& e : available)
      if (std::strcmp(e.extensionName, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) == 0) portability = true;
    if (portability) extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
    VkDebugUtilsMessengerCreateInfoEXT dbg{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    dbg.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    dbg.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                      VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    dbg.pfnUserCallback = on_debug;
    dbg.pUserData = this;
    // 동기화 검증도 켠다: 배리어 실수를 테스트에서 잡는다.
    VkValidationFeatureEnableEXT enables[] = {VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT};
    VkValidationFeaturesEXT features{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
    features.enabledValidationFeatureCount = 1;
    features.pEnabledValidationFeatures = enables;
    features.pNext = &dbg;

    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    ici.enabledLayerCount = uint32_t(layer_names.size());
    ici.ppEnabledLayerNames = layer_names.data();
    ici.enabledExtensionCount = uint32_t(extensions.size());
    ici.ppEnabledExtensionNames = extensions.data();
    if (portability) ici.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    if (validation) ici.pNext = &features;
    VkResult r = vkCreateInstance(&ici, nullptr, &instance_);
    if (r == VK_ERROR_LAYER_NOT_PRESENT && validation) {
      // 레이어 목록엔 있는데 라이브러리를 못 여는 경우(예: brew 설치 후 DYLD 경로 없음).
      // 검증 없이 다시 만든다. 검증이 꼭 필요한 CI는 PRISM_REQUIRE_VALIDATION으로 실패시킨다.
      std::fprintf(stderr, "[vulkan] 검증 레이어를 열지 못해 검증 없이 시작합니다\n");
      validation = false;
      layer_names.clear();
      std::erase_if(extensions, [](const char* e) { return std::strcmp(e, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) == 0; });
      ici.enabledLayerCount = 0;
      ici.ppEnabledLayerNames = nullptr;
      ici.enabledExtensionCount = uint32_t(extensions.size());
      ici.ppEnabledExtensionNames = extensions.data();
      ici.pNext = nullptr;
      r = vkCreateInstance(&ici, nullptr, &instance_);
    }
    if (r != VK_SUCCESS) return fail("vkCreateInstance -> " + std::to_string(r));
    if (validation) {
      auto create = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
          vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
      if (create && create(instance_, &dbg, nullptr, &messenger_) == VK_SUCCESS) info_.validation = true;
    }
    return true;
  }

  bool pick_device() {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    if (count == 0) return fail("no Vulkan device");
    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());
    int best_score = -1;
    for (VkPhysicalDevice d : devices) {
      VkPhysicalDeviceProperties props;
      vkGetPhysicalDeviceProperties(d, &props);
      if (props.apiVersion < VK_API_VERSION_1_3) continue;
      uint32_t qn = 0;
      vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
      std::vector<VkQueueFamilyProperties> qs(qn);
      vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());
      int family = -1;
      uint32_t family_timestamp_bits = 0;
      for (uint32_t i = 0; i < qn; ++i) {
        // 그리기와 계산을 한 큐에서 한다 (그래픽 큐가 있는 장치에는 둘 다 되는 큐가 있다)
        if ((qs[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) !=
            (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))
          continue;
        if (surface_) {
          VkBool32 can_present = VK_FALSE;
          vkGetPhysicalDeviceSurfaceSupportKHR(d, i, surface_, &can_present);
          if (!can_present) continue;
        }
        family = int(i);
        family_timestamp_bits = qs[i].timestampValidBits;
        break;
      }
      if (family < 0) continue;
      if (surface_ && !has_device_extension(d, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) continue;
      int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                  : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                                                                                 : 1;
      if (score > best_score) {
        best_score = score;
        physical_ = d;
        queue_family_ = uint32_t(family);
        info_.adapter = props.deviceName;
        timestamp_period_ = family_timestamp_bits ? props.limits.timestampPeriod : 0.0f;
        timestamp_mask_ = family_timestamp_bits >= 64 ? ~uint64_t(0) : (uint64_t(1) << family_timestamp_bits) - 1;
      }
    }
    if (!physical_)
      return fail(surface_ ? "no Vulkan 1.3 device that can draw and present to this window"
                           : "no Vulkan 1.3 device with a graphics queue");
    VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &p12;
    vkGetPhysicalDeviceProperties2(physical_, &p2);
    info_.driver = std::string(p12.driverName) + " " + p12.driverInfo;
    // lavapipe(Mesa 소프트웨어 Vulkan)는 광선 질의를 내놓지만 믿고 쓸 수 없어 소프트웨어 BVH로 그린다.
    // 25.2.8은 첫 프레임에서 널 주소를 읽고 죽는다. 26.3.2는 물 장면의 경로 추적이 CPU와 셰이더 코드 모양에 따라 죽는다:
    // 같은 장면·같은 광선인데 아무 값도 바꾸지 않는 비교식 하나를 넣으면 죽던 CPU에서 돌고, 돌던 CPU에서 죽는다.
    // 검증 레이어 오류는 0이고, 광선 인자의 NaN·무한대·0 방향도 (맥에서 세어) 없었다. Mesa의 어느 코드가 잘못인지는 못 찾았다.
    ray_query_broken_ = p12.driverID == VK_DRIVER_ID_MESA_LLVMPIPE;
    return true;
  }

  bool create_device() {
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f13;
    // 하드웨어 광선 추적: 확장 셋과 기능 셋이 다 있을 때만 켠다 (MoltenVK에는 없다)
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR fas{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    VkPhysicalDeviceRayQueryFeaturesKHR frq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    const bool rq_extensions = has_device_extension(physical_, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
                               has_device_extension(physical_, VK_KHR_RAY_QUERY_EXTENSION_NAME) &&
                               has_device_extension(physical_, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
    if (rq_extensions) {
      f13.pNext = &f12;
      f12.pNext = &fas;
      fas.pNext = &frq;
    }
    vkGetPhysicalDeviceFeatures2(physical_, &f2);
    if (!f13.dynamicRendering || !f13.synchronization2) return fail("device lacks dynamicRendering/synchronization2");
    VkPhysicalDeviceVulkan13Features want13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    want13.dynamicRendering = VK_TRUE;
    want13.synchronization2 = VK_TRUE;
    // 있으면 켠다: 블록 압축 그림(BC), 비등방 필터
    VkPhysicalDeviceFeatures2 want{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    want.pNext = &want13;
    want.features.textureCompressionBC = f2.features.textureCompressionBC;
    want.features.samplerAnisotropy = f2.features.samplerAnisotropy;
    bc_ = f2.features.textureCompressionBC == VK_TRUE;
    if (f2.features.samplerAnisotropy) {
      VkPhysicalDeviceProperties props;
      vkGetPhysicalDeviceProperties(physical_, &props);
      anisotropy_ = std::min(8.0f, props.limits.maxSamplerAnisotropy);
    }
    VkPhysicalDeviceVulkan12Features want12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR want_as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    VkPhysicalDeviceRayQueryFeaturesKHR want_rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    ray_query_ = rq_extensions && f12.bufferDeviceAddress && fas.accelerationStructure && frq.rayQuery && !ray_query_broken_;
    if (ray_query_) {
      want12.bufferDeviceAddress = VK_TRUE;
      want_as.accelerationStructure = VK_TRUE;
      want_rq.rayQuery = VK_TRUE;
      want13.pNext = &want12;
      want12.pNext = &want_as;
      want_as.pNext = &want_rq;
    }
    float priority = 1.0f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = queue_family_;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    std::vector<const char*> extensions;
    if (surface_) extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    // 이 확장을 내놓는 구현(MoltenVK)에서는 반드시 켜야 한다.
    if (has_device_extension(physical_, "VK_KHR_portability_subset")) extensions.push_back("VK_KHR_portability_subset");
    if (ray_query_)
      for (const char* e : {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, VK_KHR_RAY_QUERY_EXTENSION_NAME,
                            VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME})
        extensions.push_back(e);
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &want;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &q;
    dci.enabledExtensionCount = uint32_t(extensions.size());
    dci.ppEnabledExtensionNames = extensions.data();
    VkResult r = vkCreateDevice(physical_, &dci, nullptr, &device_);
    if (r != VK_SUCCESS) return fail("vkCreateDevice -> " + std::to_string(r));
    vkGetDeviceQueue(device_, queue_family_, 0, &queue_);
    vkGetPhysicalDeviceMemoryProperties(physical_, &memory_props_);
    if (ray_query_) {
      auto load = [&](auto& fn, const char* name) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(vkGetDeviceProcAddr(device_, name));
        return fn != nullptr;
      };
      if (!load(accel_fn_.create, "vkCreateAccelerationStructureKHR") ||
          !load(accel_fn_.destroy, "vkDestroyAccelerationStructureKHR") ||
          !load(accel_fn_.sizes, "vkGetAccelerationStructureBuildSizesKHR") ||
          !load(accel_fn_.build, "vkCmdBuildAccelerationStructuresKHR") ||
          !load(accel_fn_.address, "vkGetAccelerationStructureDeviceAddressKHR"))
        return fail("VK_KHR_acceleration_structure functions missing");
      VkPhysicalDeviceAccelerationStructurePropertiesKHR pas{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
      VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
      p2.pNext = &pas;
      vkGetPhysicalDeviceProperties2(physical_, &p2);
      scratch_align_ = std::max(1u, pas.minAccelerationStructureScratchOffsetAlignment);
    }
    if (surface_) {
      VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      if (vkCreateSemaphore(device_, &sci, nullptr, &acquire_semaphore_) != VK_SUCCESS) return fail("semaphore");
    }
    info_.backend = Backend::Vulkan;
    return true;
  }

  static bool has_device_extension(VkPhysicalDevice d, const char* name) {
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(d, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateDeviceExtensionProperties(d, nullptr, &n, exts.data());
    for (auto& e : exts)
      if (std::strcmp(e.extensionName, name) == 0) return true;
    return false;
  }

  // 스왑체인을 (다시) 만든다. 표면 크기가 0이면 스왑체인 없이 true를 돌려준다.
  bool create_swapchain(uint32_t width, uint32_t height) {
    vkDeviceWaitIdle(device_);
    swap_request_[0] = width;
    swap_request_[1] = height;
    swap_dirty_ = false;
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_, surface_, &caps) != VK_SUCCESS)
      return fail("vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == 0xFFFFFFFFu) {  // 표면이 크기를 정하지 않음: 창 크기를 쓴다
      extent.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
      extent.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    destroy_swapchain();
    if (extent.width == 0 || extent.height == 0) return true;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT))
      return fail("present: swapchain images cannot be blit targets");
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_, surface_, &n, formats.data());
    // 오프스크린 색은 이미 화면용 값(감마 적용)이므로 UNORM 스왑체인을 먼저 고른다(SRGB면 두 번 밝아진다).
    auto blit_ok = [&](VkFormat f) {
      VkFormatProperties fp;
      vkGetPhysicalDeviceFormatProperties(physical_, f, &fp);
      return (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT) != 0;
    };
    const VkSurfaceFormatKHR* chosen = nullptr;
    for (auto& f : formats)
      if ((f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) && blit_ok(f.format)) {
        chosen = &f;
        break;
      }
    if (!chosen)
      for (auto& f : formats)
        if (blit_ok(f.format)) {
          chosen = &f;
          break;
        }
    if (!chosen) return fail("present: no surface format can be a blit target");
    VkSwapchainCreateInfoKHR sci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sci.surface = surface_;
    sci.minImageCount = caps.minImageCount + 1;
    if (caps.maxImageCount && sci.minImageCount > caps.maxImageCount) sci.minImageCount = caps.maxImageCount;
    sci.imageFormat = chosen->format;
    sci.imageColorSpace = chosen->colorSpace;
    sci.imageExtent = extent;
    sci.imageArrayLayers = 1;
    sci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    sci.preTransform = caps.currentTransform;
    sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & sci.compositeAlpha))
      for (uint32_t bit = 1; bit <= VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR; bit <<= 1)
        if (caps.supportedCompositeAlpha & bit) {
          sci.compositeAlpha = VkCompositeAlphaFlagBitsKHR(bit);
          break;
        }
    sci.presentMode = VK_PRESENT_MODE_FIFO_KHR;  // 모든 구현이 지원한다(수직 동기)
    sci.clipped = VK_TRUE;
    VkResult r = vkCreateSwapchainKHR(device_, &sci, nullptr, &swapchain_);
    if (r != VK_SUCCESS) return fail("vkCreateSwapchainKHR -> " + std::to_string(r));
    swap_extent_ = extent;
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, nullptr);
    swap_images_.resize(n);
    vkGetSwapchainImagesKHR(device_, swapchain_, &n, swap_images_.data());
    present_semaphores_.assign(n, VK_NULL_HANDLE);
    VkSemaphoreCreateInfo semi{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (auto& s : present_semaphores_)
      if (vkCreateSemaphore(device_, &semi, nullptr, &s) != VK_SUCCESS) return fail("semaphore");
    return true;
  }

  void destroy_swapchain() {
    for (VkSemaphore s : present_semaphores_)
      if (s) vkDestroySemaphore(device_, s, nullptr);
    present_semaphores_.clear();
    swap_images_.clear();
    if (swapchain_) vkDestroySwapchainKHR(device_, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
  }

  VkDeviceMemory allocate(const VkMemoryRequirements& req, VkMemoryPropertyFlags flags, bool address = false) {
    VkMemoryAllocateFlagsInfo with_address{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};
    with_address.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    for (uint32_t i = 0; i < memory_props_.memoryTypeCount; ++i) {
      if (!(req.memoryTypeBits & (1u << i))) continue;
      if ((memory_props_.memoryTypes[i].propertyFlags & flags) != flags) continue;
      VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
      if (address) mai.pNext = &with_address;
      mai.allocationSize = req.size;
      mai.memoryTypeIndex = i;
      VkDeviceMemory mem = VK_NULL_HANDLE;
      if (vkAllocateMemory(device_, &mai, nullptr, &mem) == VK_SUCCESS) return mem;
    }
    fail("no memory type");
    return VK_NULL_HANDLE;
  }

  // --- 가속 구조
  static VkDeviceAddress align_up(VkDeviceAddress v, uint64_t a) { return (v + a - 1) / a * a; }

  Accel* accel(AccelHandle h) {
    return h.id && h.id <= accels_.size() && accels_[h.id - 1].handle ? &accels_[h.id - 1] : nullptr;
  }

  bool make_raw(RawBuffer& b, uint64_t size, VkBufferUsageFlags usage, bool host) {
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = std::max<uint64_t>(size, 256);
    bci.usage = usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    if (vkCreateBuffer(device_, &bci, nullptr, &b.buffer) != VK_SUCCESS) return fail("accel: buffer");
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, b.buffer, &req);
    b.memory = allocate(req,
                        host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                             : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                        /*address=*/true);
    if (!b.memory || vkBindBufferMemory(device_, b.buffer, b.memory, 0) != VK_SUCCESS ||
        (host && vkMapMemory(device_, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped) != VK_SUCCESS)) {
      free_raw(b);
      return fail("accel: memory");
    }
    b.bytes = req.size;
    track_buffer(b.bytes, true);
    VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
    ai.buffer = b.buffer;
    b.address = vkGetBufferDeviceAddress(device_, &ai);
    return true;
  }
  void free_read() {
    if (read_.buffer) vkDestroyBuffer(device_, read_.buffer, nullptr);
    if (read_.memory) vkFreeMemory(device_, read_.memory, nullptr);
    read_ = {};
  }
  void free_raw(RawBuffer& b) {
    if (b.buffer) vkDestroyBuffer(device_, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(device_, b.memory, nullptr);
    if (b.bytes) track_buffer(b.bytes, false);
    b = {};
  }
  // 가속 구조가 담기는 버퍼. 나눠 쓰는 것이 모두 사라지면 지운다 (free_accel이 GPU가 끝난 뒤에 부른다)
  std::shared_ptr<RawBuffer> make_block(uint64_t size) {
    RawBuffer b;
    if (!make_raw(b, size, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, false)) return nullptr;
    return std::shared_ptr<RawBuffer>(new RawBuffer(b), [this](RawBuffer* p) {
      free_raw(*p);
      delete p;
    });
  }
  bool create_accel(Accel& a, uint64_t offset, uint64_t size) {
    VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
    ci.buffer = a.block->buffer;
    ci.offset = offset;
    ci.size = size;
    ci.type = a.scene ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
    if (accel_fn_.create(device_, &ci, nullptr, &a.handle) != VK_SUCCESS) return fail("vkCreateAccelerationStructureKHR");
    VkAccelerationStructureDeviceAddressInfoKHR ai{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR};
    ai.accelerationStructure = a.handle;
    a.address = accel_fn_.address(device_, &ai);
    return true;
  }
  void free_accel(Accel& a) {
    if (a.handle) accel_fn_.destroy(device_, a.handle, nullptr);
    a.handle = VK_NULL_HANDLE;
    free_raw(a.instances);
    free_raw(a.scratch);
    a.block.reset();
  }

  // 아래층 여럿을 명령 하나로 짓는다. 새로 만드는 것들은 버퍼 하나를 나눠 쓴다
  bool build_mesh_chunk(std::span<const MeshAccelDesc> meshes, std::span<AccelHandle> out, uint64_t vertex_bytes) {
    const size_t n = meshes.size();
    std::vector<VkAccelerationStructureGeometryKHR> geos(n);
    std::vector<VkAccelerationStructureBuildGeometryInfoKHR> infos;
    std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(n);
    std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> range_ptrs;
    std::vector<uint64_t> scratch_at, sizes(n, 0), offsets(n, 0);
    RawBuffer vertices, scratch;
    if (!make_raw(vertices, vertex_bytes, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, true))
      return false;
    uint64_t at = 0, scratch_bytes = 0, block_bytes = 0;
    bool ok = true;
    std::vector<size_t> which;
    for (size_t i = 0; i < n; ++i) {
      const MeshAccelDesc& m = meshes[i];
      const uint32_t tris = uint32_t(m.positions.size() / 9);
      const Accel* old = accel(out[i]);
      if (!tris || (out[i].id && (!old || old->scene || old->capacity != tris || old->opaque != m.opaque || old->fast != m.fast_build))) {
        ok = fail("build_mesh_accels: empty mesh, or a rebuild that does not match");
        continue;
      }
      VkAccelerationStructureGeometryKHR& g = geos[i];
      g = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
      g.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
      // 후보마다 한 번만: 색유리가 같은 삼각형을 두 번 곱하지 않게
      g.flags = m.opaque ? VK_GEOMETRY_OPAQUE_BIT_KHR : VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR;
      auto& t = g.geometry.triangles;
      t.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
      t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
      t.vertexData.deviceAddress = vertices.address + at;
      t.vertexStride = 12;
      t.maxVertex = tris * 3 - 1;
      t.indexType = VK_INDEX_TYPE_NONE_KHR;
      std::memcpy(static_cast<uint8_t*>(vertices.mapped) + at, m.positions.data(), size_t(tris) * 36);
      at += uint64_t(tris) * 36;
      VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
      info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
      info.flags = m.fast_build ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR
                                : VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
      info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
      info.geometryCount = 1;
      info.pGeometries = &g;
      VkAccelerationStructureBuildSizesInfoKHR sz{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
      accel_fn_.sizes(device_, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &tris, &sz);
      sizes[i] = sz.accelerationStructureSize;
      offsets[i] = block_bytes;
      if (!old) block_bytes = align_up(block_bytes + sizes[i], 256);
      scratch_at.push_back(scratch_bytes);
      scratch_bytes = align_up(scratch_bytes + sz.buildScratchSize, scratch_align_);
      ranges[i] = {tris, 0, 0, 0};
      infos.push_back(info);
      range_ptrs.push_back(&ranges[i]);
      which.push_back(i);
    }
    std::shared_ptr<RawBuffer> block = block_bytes ? make_block(block_bytes) : nullptr;
    if (which.empty() || (block_bytes && !block) ||
        !make_raw(scratch, scratch_bytes + scratch_align_, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, false)) {
      free_raw(vertices);
      return which.empty() ? ok : false;
    }
    std::vector<uint8_t> made(n, 0);
    const VkDeviceAddress scratch_base = align_up(scratch.address, scratch_align_);
    for (size_t k = 0; k < which.size(); ++k) {
      const size_t i = which[k];
      if (!out[i].id) {
        Accel a;
        a.block = block;
        a.capacity = ranges[i].primitiveCount;
        a.opaque = meshes[i].opaque;
        a.fast = meshes[i].fast_build;
        if (!create_accel(a, offsets[i], sizes[i])) {
          ok = false;
          break;
        }
        accels_.push_back(a);
        out[i] = {uint32_t(accels_.size())};
        made[i] = 1;
      }
      infos[k].dstAccelerationStructure = accel(out[i])->handle;
      infos[k].scratchData.deviceAddress = scratch_base + scratch_at[k];
    }
    const bool complete = std::all_of(infos.begin(), infos.end(), [](const auto& x) { return x.dstAccelerationStructure != VK_NULL_HANDLE; });
    if (!complete || !begin_pass()) {
      // 짓지 않은 것을 쓰지 않게 이번에 만든 것은 되돌린다
      for (size_t i = 0; i < n; ++i)
        if (made[i]) {
          free_accel(*accel(out[i]));
          out[i] = {};
        }
      free_raw(vertices);
      free_raw(scratch);
      return false;
    }
    batch_raw_.push_back(vertices);
    batch_raw_.push_back(scratch);
    accel_fn_.build(cmd_, uint32_t(infos.size()), infos.data(), range_ptrs.data());
    end_pass("prism.render/accel");
    return ok;
  }

  ComputePipeline* compute_pipeline(PipelineHandle h) {
    if (!(h.id & kComputeBit)) return nullptr;
    const uint32_t i = h.id & ~kComputeBit;
    return i && i <= compute_pipelines_.size() ? &compute_pipelines_[i - 1] : nullptr;
  }

  void memory_barrier(VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access, VkPipelineStageFlags2 dst_stage,
                      VkAccessFlags2 dst_access) {
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    mb.srcStageMask = src_stage;
    mb.srcAccessMask = src_access;
    mb.dstStageMask = dst_stage;
    mb.dstAccessMask = dst_access;
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.memoryBarrierCount = 1;
    dep.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cmd_, &dep);
  }

  // 디스패치 하나의 디스크립터 세트 (제출 뒤 돌려준다)
  VkDescriptorSet compute_set(const Dispatch& d, const ComputePipeline& cp) {
    const ComputePipelineDesc& pd = cp.desc;
    Buffer* ub = pd.uniform_size ? buffer(d.uniforms) : nullptr;
    if (pd.uniform_size && (!ub || !(ub->desc.usage & BufferUsage::Uniform) || pd.uniform_size > ub->desc.size)) {
      fail("compute: dispatch needs a uniform buffer");
      return VK_NULL_HANDLE;
    }
    for (uint32_t i = 0; i < pd.textures; ++i) {
      Texture* t = texture(d.textures[i]);
      if (!t || is_depth(t->desc.format) || !is_filterable(t->desc.format) || (t->desc.depth > 1) != pd.texture_3d[i]) {
        fail("compute: texture " + std::to_string(i) + " missing, unfilterable or wrong dimension");
        return VK_NULL_HANDLE;
      }
    }
    for (uint32_t i = 0; i < pd.buffers; ++i) {
      Buffer* sb = buffer(d.buffers[i]);
      if (!sb || !(sb->desc.usage & BufferUsage::Storage)) {
        fail("compute: buffer " + std::to_string(i) + " is not a storage buffer");
        return VK_NULL_HANDLE;
      }
    }
    for (uint32_t i = 0; i < pd.images; ++i) {
      Texture* t = texture(d.images[i]);
      if (!t || !t->desc.storage || t->desc.format != pd.image_format[i] || (t->desc.depth > 1) != pd.image_3d[i]) {
        fail("compute: image " + std::to_string(i) + " is not a storage texture of the declared format");
        return VK_NULL_HANDLE;
      }
      for (uint32_t k = 0; k < pd.textures; ++k)
        if (d.textures[k].id == d.images[i].id) {
          fail("compute: a texture cannot be read and written in the same dispatch");
          return VK_NULL_HANDLE;
        }
    }
    if (d.indirect.id) {
      Buffer* ab = buffer(d.indirect);
      if (!ab || !(ab->desc.usage & BufferUsage::Indirect) || d.indirect_offset % 4) {
        fail("compute: bad indirect buffer");
        return VK_NULL_HANDLE;
      }
    }
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = descriptor_pool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &cp.set_layout;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (!allocate_set(ai, set)) {
      fail("compute: out of descriptor sets");
      return VK_NULL_HANDLE;
    }
    VkWriteDescriptorSet w[2 + kComputeTextures + kComputeBuffers + kComputeImages]{};
    VkDescriptorBufferInfo binfo[1 + kComputeBuffers]{};
    VkDescriptorImageInfo iinfo[1 + kComputeTextures + kComputeImages]{};
    uint32_t nw = 0, nb = 0, ni = 0;
    auto write = [&](uint32_t binding, VkDescriptorType type) -> VkWriteDescriptorSet& {
      VkWriteDescriptorSet& x = w[nw++];
      x.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      x.dstSet = set;
      x.dstBinding = binding;
      x.descriptorCount = 1;
      x.descriptorType = type;
      return x;
    };
    if (ub) {
      binfo[nb] = {ub->buffer, 0, pd.uniform_size};
      write(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC).pBufferInfo = &binfo[nb++];
    }
    if (pd.textures) {
      iinfo[ni] = {pd.repeat ? repeat_sampler_ : sampler_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
      write(1, VK_DESCRIPTOR_TYPE_SAMPLER).pImageInfo = &iinfo[ni++];
    }
    for (uint32_t i = 0; i < pd.textures; ++i) {
      iinfo[ni] = {VK_NULL_HANDLE, texture(d.textures[i])->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      write(2 + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE).pImageInfo = &iinfo[ni++];
    }
    for (uint32_t i = 0; i < pd.buffers; ++i) {
      binfo[nb] = {buffer(d.buffers[i])->buffer, 0, VK_WHOLE_SIZE};
      write(6 + i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER).pBufferInfo = &binfo[nb++];
    }
    for (uint32_t i = 0; i < pd.images; ++i) {
      iinfo[ni] = {VK_NULL_HANDLE, texture(d.images[i])->view, VK_IMAGE_LAYOUT_GENERAL};
      write(10 + i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE).pImageInfo = &iinfo[ni++];
    }
    vkUpdateDescriptorSets(device_, nw, w, 0, nullptr);
    return set;
  }

  Texture* texture(TextureHandle h) {
    return h.id && h.id <= textures_.size() && textures_[h.id - 1].image ? &textures_[h.id - 1] : nullptr;
  }
  Buffer* buffer(BufferHandle h) {
    return h.id && h.id <= buffers_.size() && buffers_[h.id - 1].buffer ? &buffers_[h.id - 1] : nullptr;
  }
  Pipeline* pipeline(PipelineHandle h) {
    return h.id && h.id <= pipelines_.size() ? &pipelines_[h.id - 1] : nullptr;
  }

  static VkImageAspectFlags aspect(Format f) { return is_depth(f) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT; }

  // (버퍼, 범위)마다 디스크립터 세트 하나. 동적 오프셋으로 블록을 고른다.
  VkDescriptorSet uniform_set(BufferHandle handle, uint32_t range) {
    Buffer* b = buffer(handle);
    if (!b || !(b->desc.usage & BufferUsage::Uniform) || range > b->desc.size) {
      fail("render: draw needs a uniform buffer");
      return VK_NULL_HANDLE;
    }
    auto key = std::make_pair(handle.id, range);
    if (auto it = uniform_sets_.find(key); it != uniform_sets_.end()) return it->second;
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = descriptor_pool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &uniform_set_layout_;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (!allocate_set(ai, set)) {
      fail("render: out of uniform descriptor sets");
      return VK_NULL_HANDLE;
    }
    VkDescriptorBufferInfo info{b->buffer, 0, range};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstSet = set;
    w.dstBinding = 0;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    w.pBufferInfo = &info;
    vkUpdateDescriptorSets(device_, 1, &w, 0, nullptr);
    uniform_sets_[key] = set;
    return set;
  }

  // 사각형을 타깃 안으로 자른다. 남는 곳이 없으면 false.
  static bool clip_to(const Rect& c, uint32_t width, uint32_t height, VkRect2D& out) {
    int64_t x0 = std::max<int64_t>(c.x, 0), y0 = std::max<int64_t>(c.y, 0);
    int64_t x1 = std::min<int64_t>(int64_t(c.x) + c.width, width), y1 = std::min<int64_t>(int64_t(c.y) + c.height, height);
    if (x1 <= x0 || y1 <= y0) return false;
    out = {{int32_t(x0), int32_t(y0)}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
    return true;
  }

  // (버퍼, 범위, 텍스처들, 샘플러)마다 디스크립터 세트 하나.
  VkDescriptorSet texture_set(const Draw& d, const Pipeline& p, bool traced) {
    Buffer* b = buffer(d.uniforms);
    if (!b || !(b->desc.usage & BufferUsage::Uniform) || p.uniform_size > b->desc.size) {
      fail("render: draw needs a uniform buffer and textures");
      return VK_NULL_HANDLE;
    }
    Buffer* fb = p.frame_size ? buffer(d.frame_uniforms) : nullptr;
    if (p.frame_size && (!fb || !(fb->desc.usage & BufferUsage::Uniform) || p.frame_size > fb->desc.size)) {
      fail("render: draw needs a frame uniform buffer");
      return VK_NULL_HANDLE;
    }
    Buffer* sbuf[kStorageBuffers] = {};
    if (p.storage)
      for (uint32_t i = 0; i < kStorageBuffers; ++i) {
        sbuf[i] = buffer(d.storage[i]);
        if (!sbuf[i] || !(sbuf[i]->desc.usage & BufferUsage::Storage)) {
          fail("render: draw needs storage buffers");
          return VK_NULL_HANDLE;
        }
      }
    TextureSetKey key;
    key.buffer = d.uniforms.id;
    key.range = p.uniform_size;
    key.count = p.textures;
    key.repeat = p.repeat;
    key.frame = fb ? d.frame_uniforms.id : 0;
    key.frame_range = p.frame_size;
    for (uint32_t i = 0; i < p.textures; ++i) key.textures[i] = (i == 0 ? d.texture : d.more[i - 1]).id;
    if (p.storage)
      for (uint32_t i = 0; i < kStorageBuffers; ++i) key.storage[i] = d.storage[i].id;
    if (traced) key.accel = d.accel.id;
    if (auto it = texture_sets_.find(key); it != texture_sets_.end()) return it->second;
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = descriptor_pool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &texture_set_layouts_[traced ? 3 : p.layout_index()][p.textures - 1];
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (!allocate_set(ai, set)) {
      fail("render: out of texture descriptor sets");
      return VK_NULL_HANDLE;
    }
    VkDescriptorBufferInfo binfo{b->buffer, 0, p.uniform_size};
    VkDescriptorBufferInfo finfo{fb ? fb->buffer : VK_NULL_HANDLE, 0, p.frame_size};
    VkDescriptorImageInfo iinfo[kMaxTextures]{};
    VkDescriptorImageInfo sinfo{p.repeat ? repeat_sampler_ : sampler_, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
    VkDescriptorBufferInfo sinfos[kStorageBuffers]{};
    VkWriteDescriptorSet w[kMaxTextures + 4 + kStorageBuffers]{};
    VkWriteDescriptorSetAccelerationStructureKHR accel_write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR};
    for (auto& x : w) {
      x.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      x.dstSet = set;
      x.descriptorCount = 1;
    }
    w[0].dstBinding = 0;
    w[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    w[0].pBufferInfo = &binfo;
    w[1].dstBinding = 2;
    w[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    w[1].pImageInfo = &sinfo;
    for (uint32_t i = 0; i < p.textures; ++i) {
      iinfo[i] = {VK_NULL_HANDLE, texture({key.textures[i]})->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      w[2 + i].dstBinding = texture_binding(i);
      w[2 + i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
      w[2 + i].pImageInfo = &iinfo[i];
    }
    uint32_t nw = 2 + p.textures;
    if (fb) {
      w[nw].dstBinding = 8;
      w[nw].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
      w[nw].pBufferInfo = &finfo;
      ++nw;
    }
    if (p.storage)
      for (uint32_t i = 0; i < kStorageBuffers; ++i) {
        sinfos[i] = {sbuf[i]->buffer, 0, VK_WHOLE_SIZE};
        w[nw].dstBinding = 9 + i;
        w[nw].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        w[nw].pBufferInfo = &sinfos[i];
        ++nw;
      }
    if (traced) {
      accel_write.accelerationStructureCount = 1;
      accel_write.pAccelerationStructures = &accel(d.accel)->handle;
      w[nw].pNext = &accel_write;
      w[nw].dstBinding = kAccelBinding;
      w[nw].descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
      ++nw;
    }
    vkUpdateDescriptorSets(device_, nw, w, 0, nullptr);
    texture_sets_[key] = set;
    return set;
  }

  bool allocate_set(const VkDescriptorSetAllocateInfo& ai, VkDescriptorSet& set) {
    if (vkAllocateDescriptorSets(device_, &ai, &set) == VK_SUCCESS) return true;
    if (batch_sets_.empty()) return false;
    flush();  // 묶음이 쥔 세트를 돌려받고 한 번 더
    return vkAllocateDescriptorSets(device_, &ai, &set) == VK_SUCCESS;
  }

  // --- 묶음: render·compute는 명령 버퍼 하나에 이어 적고, 결과가 필요할 때(flush) 한 번에 제출해 기다린다.
  // 패스마다 기다리면 GPU가 패스 사이에 놀고, 노는 동안 클럭도 내려간다.
  void use(BufferHandle h) {
    if (Buffer* b = buffer(h)) b->batch = batch_id_;
  }

  bool begin_pass() {
    if (batch_sent_ || (batch_open_ && batch_labels_.size() >= kMaxTimed)) flush();
    if (!batch_open_) {
      if (!begin()) return false;
      batch_open_ = true;
      ++batch_id_;
      if (query_pool_) vkCmdResetQueryPool(cmd_, query_pool_, 0, kMaxTimed * 2);
    } else {
      // 앞 패스가 쓴 것(버퍼·그림)을 이 패스가 어느 단계에서 읽어도 되게 한다
      memory_barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
    }
    if (query_pool_)
      vkCmdWriteTimestamp2(cmd_, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, query_pool_, uint32_t(batch_labels_.size()) * 2);
    return true;
  }

  void end_pass(const char* label) {
    if (query_pool_)
      vkCmdWriteTimestamp2(cmd_, VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, query_pool_, uint32_t(batch_labels_.size()) * 2 + 1);
    batch_labels_.push_back(label);
    if (sync_passes_) flush();
  }

  // 기록해 둔 패스를 제출하고 끝날 때까지 기다린다
  bool flush() {
    if (!batch_open_) return true;
    batch_open_ = false;
    const bool sent = std::exchange(batch_sent_, false);  // start_read가 이미 냈다
    const bool ok = sent ? wait_submitted() : submit_and_wait();
    if (sent && !ok) read_ok_ = false;
    if (!batch_sets_.empty()) vkFreeDescriptorSets(device_, descriptor_pool_, uint32_t(batch_sets_.size()), batch_sets_.data());
    batch_sets_.clear();
    for (RawBuffer& b : batch_raw_) free_raw(b);
    batch_raw_.clear();
    if (ok && query_pool_ && !batch_labels_.empty()) {
      const uint32_t n = uint32_t(batch_labels_.size());
      std::vector<uint64_t> stamps(size_t(n) * 2);
      if (vkGetQueryPoolResults(device_, query_pool_, 0, n * 2, stamps.size() * sizeof(uint64_t), stamps.data(),
                                sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
        for (uint32_t i = 0; i < n && timings_.size() < 4096; ++i) {
          if (stamps[i * 2 + 1] < stamps[i * 2]) continue;
          const uint64_t ticks = (stamps[i * 2 + 1] - stamps[i * 2]) & timestamp_mask_;
          timings_.push_back({batch_labels_[i], double(ticks) * double(timestamp_period_) * 1e-6});
        }
    }
    batch_labels_.clear();
    return ok;
  }

  bool begin() {
    flush();
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd_, &bi) != VK_SUCCESS) return fail("vkBeginCommandBuffer");
    return true;
  }

  bool submit_and_wait() { return submit() && wait_submitted(); }
  bool submit() {
    if (vkEndCommandBuffer(cmd_) != VK_SUCCESS) return fail("vkEndCommandBuffer");
    VkCommandBufferSubmitInfo cbsi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cbsi.commandBuffer = cmd_;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cbsi;
    if (vkQueueSubmit2(queue_, 1, &si, fence_) != VK_SUCCESS) return fail("vkQueueSubmit2");
    return true;
  }
  bool wait_submitted() {
    if (vkWaitForFences(device_, 1, &fence_, VK_TRUE, UINT64_MAX) != VK_SUCCESS) return fail("vkWaitForFences");
    vkResetFences(device_, 1, &fence_);
    return true;
  }

  // 이전 레이아웃에서 새 레이아웃으로 옮긴다. 이전 쓰기는 지금 레이아웃으로 짐작한다
  // (색 출력, 깊이 출력, 복사). discard면 이전 내용을 버린다(oldLayout UNDEFINED).
  void transition(Texture& t, VkImageLayout to, VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access,
                  bool discard = false) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    switch (t.layout) {
      case VK_IMAGE_LAYOUT_UNDEFINED:
        b.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
        b.srcAccessMask = VK_ACCESS_2_NONE;
        break;
      case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        b.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        b.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        break;
      case VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL:
        b.srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        b.srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        break;
      case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        break;
      case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:  // 읽기만 했으므로 실행 순서만 지킨다
        b.srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT |
                         (t.desc.storage ? VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT : VK_PIPELINE_STAGE_2_NONE);
        b.srcAccessMask = VK_ACCESS_2_NONE;
        break;
      case VK_IMAGE_LAYOUT_GENERAL:  // 계산 셰이더가 저장 텍스처로 썼다
        b.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        b.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        break;
      default:  // 복사·blit 원본(읽기만 했으므로 실행 순서만 지킨다)
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        b.srcAccessMask = VK_ACCESS_2_NONE;
        break;
    }
    b.dstStageMask = dst_stage;
    b.dstAccessMask = dst_access;
    b.oldLayout = discard ? VK_IMAGE_LAYOUT_UNDEFINED : t.layout;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = t.image;
    b.subresourceRange = {aspect(t.desc.format), 0, std::max(1u, t.desc.mips), 0, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd_, &dep);
    t.layout = to;
  }

  void destroy() {
    if (device_) {
      flush();
      vkDeviceWaitIdle(device_);
      free_read();
      for (auto& p : pipelines_) {
        vkDestroyPipeline(device_, p.pipeline, nullptr);
        if (p.rq && p.rq->pipeline) vkDestroyPipeline(device_, p.rq->pipeline, nullptr);
      }
      for (Accel& a : accels_) free_accel(a);
      for (auto& cp : compute_pipelines_) {
        vkDestroyPipeline(device_, cp.pipeline, nullptr);
        vkDestroyPipelineLayout(device_, cp.layout, nullptr);
        vkDestroyDescriptorSetLayout(device_, cp.set_layout, nullptr);
      }
      for (auto& b : buffers_) {
        if (!b.buffer) continue;  // destroy_buffer로 이미 지움
        vkDestroyBuffer(device_, b.buffer, nullptr);
        vkFreeMemory(device_, b.memory, nullptr);  // 매핑은 메모리와 함께 풀린다
      }
      if (descriptor_pool_) vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
      if (uniform_layout_) vkDestroyPipelineLayout(device_, uniform_layout_, nullptr);
      if (uniform_set_layout_) vkDestroyDescriptorSetLayout(device_, uniform_set_layout_, nullptr);
      for (uint32_t f = 0; f < 4; ++f)
        for (uint32_t i = 0; i < kMaxTextures; ++i) {
          if (texture_layouts_[f][i]) vkDestroyPipelineLayout(device_, texture_layouts_[f][i], nullptr);
          if (texture_set_layouts_[f][i]) vkDestroyDescriptorSetLayout(device_, texture_set_layouts_[f][i], nullptr);
        }
      if (sampler_) vkDestroySampler(device_, sampler_, nullptr);
      if (repeat_sampler_) vkDestroySampler(device_, repeat_sampler_, nullptr);
      if (query_pool_) vkDestroyQueryPool(device_, query_pool_, nullptr);
      destroy_swapchain();
      if (acquire_semaphore_) vkDestroySemaphore(device_, acquire_semaphore_, nullptr);
      for (auto& t : textures_) {
        if (!t.image) continue;  // destroy_texture로 이미 지움
        vkDestroyImageView(device_, t.view, nullptr);
        vkDestroyImage(device_, t.image, nullptr);
        vkFreeMemory(device_, t.memory, nullptr);
      }
      if (empty_layout_) vkDestroyPipelineLayout(device_, empty_layout_, nullptr);
      if (fence_) vkDestroyFence(device_, fence_, nullptr);
      if (pool_) vkDestroyCommandPool(device_, pool_, nullptr);
      vkDestroyDevice(device_, nullptr);
    }
    if (messenger_) {
      auto destroy_fn = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
          vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
      if (destroy_fn) destroy_fn(instance_, messenger_, nullptr);
    }
    if (surface_) vkDestroySurfaceKHR(instance_, surface_, nullptr);
    if (instance_) vkDestroyInstance(instance_, nullptr);
  }

  VkInstance instance_ = VK_NULL_HANDLE;
  VkSurfaceKHR surface_ = VK_NULL_HANDLE;
  VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
  VkExtent2D swap_extent_{};
  uint32_t swap_request_[2] = {0, 0};
  bool swap_dirty_ = false;
  std::vector<VkImage> swap_images_;
  std::vector<VkSemaphore> present_semaphores_;
  VkSemaphore acquire_semaphore_ = VK_NULL_HANDLE;
  VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
  VkPhysicalDevice physical_ = VK_NULL_HANDLE;
  VkDevice device_ = VK_NULL_HANDLE;
  VkQueue queue_ = VK_NULL_HANDLE;
  uint32_t queue_family_ = 0;
  VkPhysicalDeviceMemoryProperties memory_props_{};
  VkCommandPool pool_ = VK_NULL_HANDLE;
  VkCommandBuffer cmd_ = VK_NULL_HANDLE;
  VkFence fence_ = VK_NULL_HANDLE;
  VkPipelineLayout empty_layout_ = VK_NULL_HANDLE;
  VkDescriptorSetLayout uniform_set_layout_ = VK_NULL_HANDLE;
  VkPipelineLayout uniform_layout_ = VK_NULL_HANDLE;
  VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
  // [0 없음, 1 프레임 유니폼, 2 + 저장 버퍼, 3 + 가속 구조 (광선 질의를 받는 장치만)][텍스처 1~12개]
  VkDescriptorSetLayout texture_set_layouts_[4][kMaxTextures] = {};
  VkPipelineLayout texture_layouts_[4][kMaxTextures] = {};
  VkSampler sampler_ = VK_NULL_HANDLE;
  VkSampler repeat_sampler_ = VK_NULL_HANDLE;
  bool bc_ = false;          // 블록 압축 그림을 받는가
  float anisotropy_ = 1.0f;  // 재질 샘플러의 비등방 배수 (1이면 끔)
  static constexpr uint32_t kMaxTimed = 256;  // 묶음 하나에 담는 패스 수
  VkQueryPool query_pool_ = VK_NULL_HANDLE;   // 패스마다 시작·끝 타임스탬프 둘
  // PRISM_GPU_SYNC=1: 패스마다 기다린다. 느리지만 패스별 시간이 섞이지 않는다 (타일 GPU는 이어진 패스를 겹쳐 돌린다)
  const bool sync_passes_ = std::getenv("PRISM_GPU_SYNC") != nullptr;
  bool batch_open_ = false;                   // 제출하지 않은 패스가 있다
  bool batch_sent_ = false;                   // 묶음을 이미 냈다 (start_read). 더 적을 수 없고 끝나기를 기다리기만 한다
  RawRead read_;                              // start_read가 받는 곳 (다시 쓴다)
  bool read_ok_ = false;
  uint64_t batch_id_ = 0;
  std::vector<std::string> batch_labels_;       // 묶음 안 패스 이름 (타임스탬프 순서)
  std::vector<VkDescriptorSet> batch_sets_;     // 묶음이 끝나면 돌려줄 계산 세트
  float timestamp_period_ = 0;               // 눈금 하나의 ns (0이면 못 잰다)
  uint64_t timestamp_mask_ = ~uint64_t(0);
  std::vector<PassTiming> timings_;
  std::map<TextureSetKey, VkDescriptorSet> texture_sets_;
  static constexpr uint32_t kMaxUniformSets = 1024;
  std::map<std::pair<uint32_t, uint32_t>, VkDescriptorSet> uniform_sets_;
  std::vector<Texture> textures_;
  std::vector<Pipeline> pipelines_;
  std::vector<ComputePipeline> compute_pipelines_;
  std::vector<Buffer> buffers_;
  bool ray_query_ = false;  // VK_KHR_ray_query와 가속 구조를 켰다
  bool ray_query_broken_ = false;  // 광선 질의를 내놓지만 그 드라이버가 죽는다
  struct {
    PFN_vkCreateAccelerationStructureKHR create = nullptr;
    PFN_vkDestroyAccelerationStructureKHR destroy = nullptr;
    PFN_vkGetAccelerationStructureBuildSizesKHR sizes = nullptr;
    PFN_vkCmdBuildAccelerationStructuresKHR build = nullptr;
    PFN_vkGetAccelerationStructureDeviceAddressKHR address = nullptr;
  } accel_fn_;
  uint32_t scratch_align_ = 256;
  std::vector<Accel> accels_;
  std::vector<RawBuffer> batch_raw_;  // 묶음이 끝나면 지울 짓기용 버퍼 (정점 사본, 작업 공간)
  DeviceInfo info_{Backend::Vulkan, "", "", false};
  uint32_t validation_errors_ = 0;
  uint32_t* error_sink_ = nullptr;
  std::string error_;
};

}  // namespace

std::unique_ptr<Device> create_vulkan_device(const DeviceDesc& desc, std::string* error) {
  auto d = std::make_unique<VulkanDevice>();
  if (!d->init(desc)) {
    if (error) *error = d->last_error();
    return nullptr;
  }
  return d;
}

}  // namespace prism::gpu
