// Vulkan 백엔드: 인스턴스, 장치, 오프스크린 색·깊이 타깃, 버퍼, 동적 렌더링 파이프라인, 픽셀 읽기.
// 기준: Vulkan 1.3 코어의 dynamic rendering과 synchronization2. 큐는 그래픽 하나.
// 메모리는 아직 리소스마다 직접 할당한다. 버퍼는 호스트에서 보이는 메모리에 두고 계속 매핑해 둔다
// (render가 끝날 때까지 기다리므로 write_buffer가 그리는 중인 데이터를 건드리지 않는다).
// 리소스가 많아지는 스트리밍 단계(C3)에서 VMA와 스테이징 업로드로 바꾼다.
#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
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
  }
  return VK_FORMAT_UNDEFINED;
}

VkFormat to_vk(VertexFormat f) {
  switch (f) {
    case VertexFormat::Float32x2: return VK_FORMAT_R32G32_SFLOAT;
    case VertexFormat::Float32x3: return VK_FORMAT_R32G32B32_SFLOAT;
    case VertexFormat::Float32x4: return VK_FORMAT_R32G32B32A32_SFLOAT;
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
};

struct Pipeline {
  VkPipeline pipeline = VK_NULL_HANDLE;
  uint32_t uniform_size = 0;
  bool has_vertices = false;
};

struct Buffer {
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory memory = VK_NULL_HANDLE;
  void* mapped = nullptr;
  BufferDesc desc;
};

class VulkanDevice final : public Device {
public:
  ~VulkanDevice() override { destroy(); }

  bool init(const DeviceDesc& desc) {
    error_sink_ = desc.validation_error_sink;
    if (!create_instance(desc)) return false;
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
    VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, kMaxUniformSets};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = kMaxUniformSets;
    dp.poolSizeCount = 1;
    dp.pPoolSizes = &pool_size;
    if (vkCreateDescriptorPool(device_, &dp, nullptr, &descriptor_pool_) != VK_SUCCESS) return fail("descriptor pool");
    return true;
  }

  DeviceInfo info() const override { return info_; }
  uint32_t validation_errors() const override { return validation_errors_; }
  std::string last_error() const override { return error_; }

  TextureHandle create_texture(const TextureDesc& desc) override {
    Texture t;
    t.desc = desc;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = to_vk(desc.format);
    ici.extent = {desc.width, desc.height, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = is_depth(desc.format) ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
                                      : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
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
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = ici.format;
    vci.subresourceRange = {aspect(desc.format), 0, 1, 0, 1};
    VK_TRY(vkCreateImageView(device_, &vci, nullptr, &t.view));
    textures_.push_back(t);
    return {static_cast<uint32_t>(textures_.size())};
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
    if (desc.usage & BufferUsage::Uniform) bci.usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    VK_TRY(vkCreateBuffer(device_, &bci, nullptr, &b.buffer));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device_, b.buffer, &req);
    b.memory = allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (!b.memory) {
      vkDestroyBuffer(device_, b.buffer, nullptr);
      return {};
    }
    buffers_.push_back(b);  // 실패해도 destroy()가 지우도록 먼저 넣는다
    Buffer& stored = buffers_.back();
    VK_TRY(vkBindBufferMemory(device_, stored.buffer, stored.memory, 0));
    VK_TRY(vkMapMemory(device_, stored.memory, 0, VK_WHOLE_SIZE, 0, &stored.mapped));
    std::memset(stored.mapped, 0, size_t(stored.desc.size));
    if (!initial.empty()) std::memcpy(stored.mapped, initial.data(), initial.size());
    return {static_cast<uint32_t>(buffers_.size())};
  }

  void write_buffer(BufferHandle handle, uint64_t offset, std::span<const uint8_t> bytes) override {
    Buffer* b = buffer(handle);
    if (!b || !b->mapped || offset % 4 || bytes.size() % 4 || offset + bytes.size() > b->desc.size) {
      fail("write_buffer: bad buffer or range");
      return;
    }
    std::memcpy(static_cast<uint8_t*>(b->mapped) + offset, bytes.data(), bytes.size());
  }

  PipelineHandle create_pipeline(const PipelineDesc& desc) override {
    if (!desc.shader || !desc.shader->spirv || desc.shader->spirv_words == 0) {
      fail("pipeline: shader has no SPIR-V");
      return {};
    }
    VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smci.codeSize = desc.shader->spirv_words * 4;
    smci.pCode = desc.shader->spirv;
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
    VkVertexInputBindingDescription vbinding{0, desc.vertex.stride, VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription vattrs[4]{};
    if (desc.vertex.stride > 0) {
      for (uint32_t i = 0; i < desc.vertex.attribute_count && i < 4; ++i) {
        const VertexAttribute& a = desc.vertex.attributes[i];
        vattrs[i] = {a.location, 0, to_vk(a.format), a.offset};
      }
      vin.vertexBindingDescriptionCount = 1;
      vin.pVertexBindingDescriptions = &vbinding;
      vin.vertexAttributeDescriptionCount = desc.vertex.attribute_count < 4 ? desc.vertex.attribute_count : 4;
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
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                           VK_COLOR_COMPONENT_A_BIT;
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
    gp.layout = desc.uniform_size ? uniform_layout_ : empty_layout_;
    Pipeline p;
    p.uniform_size = desc.uniform_size;
    p.has_vertices = desc.vertex.stride > 0;
    VkResult r = vkCreateGraphicsPipelines(device_, VK_NULL_HANDLE, 1, &gp, nullptr, &p.pipeline);
    vkDestroyShaderModule(device_, module, nullptr);
    if (r != VK_SUCCESS) {
      fail("vkCreateGraphicsPipelines -> " + std::to_string(r));
      return {};
    }
    pipelines_.push_back(p);
    return {static_cast<uint32_t>(pipelines_.size())};
  }

  void render(const PassDesc& pass, std::span<const Draw> draws) override {
    Texture* t = texture(pass.color);
    if (!t || is_depth(t->desc.format)) {
      fail("render: bad color texture");
      return;
    }
    Texture* depth = pass.depth.id ? texture(pass.depth) : nullptr;
    if (pass.depth.id && (!depth || !is_depth(depth->desc.format) || depth->desc.width != t->desc.width ||
                          depth->desc.height != t->desc.height)) {
      fail("render: bad depth texture");
      return;
    }
    // 디스크립터 세트는 기록 전에 만든다(실패하면 아무것도 제출하지 않는다).
    std::vector<VkDescriptorSet> sets(draws.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < draws.size(); ++i) {
      const Draw& d = draws[i];
      Pipeline* p = pipeline(d.pipeline);
      if (!p || !p->uniform_size) continue;
      sets[i] = uniform_set(d.uniforms, p->uniform_size);
      if (!sets[i]) return;
    }
    if (!begin()) return;
    transition(*t, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
               VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo depth_info{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    if (depth) {
      // 매 패스마다 지우므로 이전 내용은 버린다(discard: UNDEFINED에서 옮김).
      transition(*depth, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                 VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                 VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                 /*discard=*/true);
      depth_info.imageView = depth->view;
      depth_info.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
      depth_info.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
      depth_info.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
      depth_info.clearValue.depthStencil.depth = pass.clear_depth;
    }
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = t->view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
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
    VkRect2D scissor{{0, 0}, {t->desc.width, t->desc.height}};
    vkCmdSetViewport(cmd_, 0, 1, &viewport);
    vkCmdSetScissor(cmd_, 0, 1, &scissor);
    for (size_t i = 0; i < draws.size(); ++i) {
      const Draw& d = draws[i];
      Pipeline* p = pipeline(d.pipeline);
      if (!p) continue;
      Buffer* vb = p->has_vertices ? buffer(d.vertices) : nullptr;
      if (p->has_vertices && !vb) continue;
      vkCmdBindPipeline(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, p->pipeline);
      if (sets[i]) {
        vkCmdBindDescriptorSets(cmd_, VK_PIPELINE_BIND_POINT_GRAPHICS, uniform_layout_, 0, 1, &sets[i], 1,
                                &d.uniform_offset);
      }
      if (vb) {
        VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(cmd_, 0, 1, &vb->buffer, &zero);
      }
      if (Buffer* ib = d.indices.id ? buffer(d.indices) : nullptr) {
        vkCmdBindIndexBuffer(cmd_, ib->buffer, 0, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(cmd_, d.count, d.instances, 0, 0, 0);
      } else {
        vkCmdDraw(cmd_, d.count, d.instances, 0, 0);
      }
    }
    vkCmdEndRendering(cmd_);
    submit_and_wait();
  }

  void read_texture(TextureHandle handle, ReadCallback done) override {
    Texture* t = texture(handle);
    if (!t || is_depth(t->desc.format)) {
      done(false, {});
      return;
    }
    VkDeviceSize size = VkDeviceSize(t->desc.width) * t->desc.height * 4;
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
    if (validation) ici.pNext = &features;
    VkResult r = vkCreateInstance(&ici, nullptr, &instance_);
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
      for (uint32_t i = 0; i < qn; ++i)
        if (qs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
          family = int(i);
          break;
        }
      if (family < 0) continue;
      int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                  : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                                                                                 : 1;
      if (score > best_score) {
        best_score = score;
        physical_ = d;
        queue_family_ = uint32_t(family);
        info_.adapter = props.deviceName;
      }
    }
    if (!physical_) return fail("no Vulkan 1.3 device with a graphics queue");
    VkPhysicalDeviceVulkan12Properties p12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &p12;
    vkGetPhysicalDeviceProperties2(physical_, &p2);
    info_.driver = std::string(p12.driverName) + " " + p12.driverInfo;
    return true;
  }

  bool create_device() {
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = &f13;
    vkGetPhysicalDeviceFeatures2(physical_, &f2);
    if (!f13.dynamicRendering || !f13.synchronization2) return fail("device lacks dynamicRendering/synchronization2");
    VkPhysicalDeviceVulkan13Features want13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    want13.dynamicRendering = VK_TRUE;
    want13.synchronization2 = VK_TRUE;
    float priority = 1.0f;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = queue_family_;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.pNext = &want13;
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &q;
    VkResult r = vkCreateDevice(physical_, &dci, nullptr, &device_);
    if (r != VK_SUCCESS) return fail("vkCreateDevice -> " + std::to_string(r));
    vkGetDeviceQueue(device_, queue_family_, 0, &queue_);
    vkGetPhysicalDeviceMemoryProperties(physical_, &memory_props_);
    info_.backend = Backend::Vulkan;
    return true;
  }

  VkDeviceMemory allocate(const VkMemoryRequirements& req, VkMemoryPropertyFlags flags) {
    for (uint32_t i = 0; i < memory_props_.memoryTypeCount; ++i) {
      if (!(req.memoryTypeBits & (1u << i))) continue;
      if ((memory_props_.memoryTypes[i].propertyFlags & flags) != flags) continue;
      VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
      mai.allocationSize = req.size;
      mai.memoryTypeIndex = i;
      VkDeviceMemory mem = VK_NULL_HANDLE;
      if (vkAllocateMemory(device_, &mai, nullptr, &mem) == VK_SUCCESS) return mem;
    }
    fail("no memory type");
    return VK_NULL_HANDLE;
  }

  Texture* texture(TextureHandle h) { return h.id && h.id <= textures_.size() ? &textures_[h.id - 1] : nullptr; }
  Buffer* buffer(BufferHandle h) { return h.id && h.id <= buffers_.size() ? &buffers_[h.id - 1] : nullptr; }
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
    if (vkAllocateDescriptorSets(device_, &ai, &set) != VK_SUCCESS) {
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

  bool begin() {
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd_, &bi) != VK_SUCCESS) return fail("vkBeginCommandBuffer");
    return true;
  }

  bool submit_and_wait() {
    if (vkEndCommandBuffer(cmd_) != VK_SUCCESS) return fail("vkEndCommandBuffer");
    VkCommandBufferSubmitInfo cbsi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cbsi.commandBuffer = cmd_;
    VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    si.commandBufferInfoCount = 1;
    si.pCommandBufferInfos = &cbsi;
    if (vkQueueSubmit2(queue_, 1, &si, fence_) != VK_SUCCESS) return fail("vkQueueSubmit2");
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
      default:  // 복사 원본(읽기만 했으므로 실행 순서만 지킨다)
        b.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        b.srcAccessMask = VK_ACCESS_2_NONE;
        break;
    }
    b.dstStageMask = dst_stage;
    b.dstAccessMask = dst_access;
    b.oldLayout = discard ? VK_IMAGE_LAYOUT_UNDEFINED : t.layout;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = t.image;
    b.subresourceRange = {aspect(t.desc.format), 0, 1, 0, 1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd_, &dep);
    t.layout = to;
  }

  void destroy() {
    if (device_) {
      vkDeviceWaitIdle(device_);
      for (auto& p : pipelines_) vkDestroyPipeline(device_, p.pipeline, nullptr);
      for (auto& b : buffers_) {
        vkDestroyBuffer(device_, b.buffer, nullptr);
        vkFreeMemory(device_, b.memory, nullptr);  // 매핑은 메모리와 함께 풀린다
      }
      if (descriptor_pool_) vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
      if (uniform_layout_) vkDestroyPipelineLayout(device_, uniform_layout_, nullptr);
      if (uniform_set_layout_) vkDestroyDescriptorSetLayout(device_, uniform_set_layout_, nullptr);
      for (auto& t : textures_) {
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
    if (instance_) vkDestroyInstance(instance_, nullptr);
  }

  VkInstance instance_ = VK_NULL_HANDLE;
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
  static constexpr uint32_t kMaxUniformSets = 256;
  std::map<std::pair<uint32_t, uint32_t>, VkDescriptorSet> uniform_sets_;
  std::vector<Texture> textures_;
  std::vector<Pipeline> pipelines_;
  std::vector<Buffer> buffers_;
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
