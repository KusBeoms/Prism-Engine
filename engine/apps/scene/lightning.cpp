#include "lightning.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct BoltBlock {
  Mat4 view_proj;
  Vec4 origin, color, size;
};
static_assert(sizeof(BoltBlock) <= gpu::kUniformAlign);

struct BoltVertex {
  float a[3], b[3];
  float shape[4];  // x 폭 쪽 -1..1, y 길이 쪽 0..1, z 굵기, w 밝기
};

constexpr float kCorners[6][2] = {{-1, 0}, {1, 0}, {-1, 1}, {-1, 1}, {1, 0}, {1, 1}};

}  // namespace

bool LightningRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  if (!uniforms_.id) {
    if (error) *error = "번개 유니폼: " + device.last_error();
    return false;
  }
  return set_shader(device, shaders::lightning, error);
}

void LightningRenderer::shutdown(gpu::Device& device) {
  for (gpu::BufferHandle* b : {&uniforms_, &vertices_}) {
    if (b->id) device.destroy_buffer(*b);
    *b = {};
  }
  capacity_ = 0;
  segments_ = 0;
  started_ = -1;
}

bool LightningRenderer::set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.depth_format = gpu::Format::Depth32Float;
  pd.depth_write = false;
  pd.uniform_size = sizeof(BoltBlock);
  pd.blend_mode = gpu::Blend::Add;
  pd.cull = gpu::CullMode::None;
  pd.vertex.stride = sizeof(BoltVertex);
  pd.vertex.attribute_count = 3;
  pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x3, 0};
  pd.vertex.attributes[1] = {1, gpu::VertexFormat::Float32x3, 12};
  pd.vertex.attributes[2] = {2, gpu::VertexFormat::Float32x4, 24};
  const gpu::PipelineHandle h = device.create_pipeline(pd);
  if (!h.id) {
    if (error) *error = "번개 파이프라인: " + device.last_error();
    return false;
  }
  pipeline_ = h;
  return true;
}

uint32_t LightningRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, const Camera& cam,
                                 const Mat4& view_proj, const BoltFrame& f) {
  if (!pipeline_.id) return 0;
  if (f.flash.started != started_ || f.flash.azimuth != azimuth_ || f.cloud_base != base_ || f.detail != detail_) {
    const std::vector<gfx::BoltSegment> bolt = gfx::lightning_bolt(f.flash, f.cloud_base, f.detail);
    std::vector<BoltVertex> v;
    v.reserve(bolt.size() * 6);
    for (const gfx::BoltSegment& s : bolt)
      for (const auto& c : kCorners)
        v.push_back({{s.a[0], s.a[1], s.a[2]}, {s.b[0], s.b[1], s.b[2]}, {c[0], c[1], s.width, s.brightness}});
    const auto bytes = gpu::as_bytes(std::span<const BoltVertex>(v));
    if (bytes.size() > capacity_) {
      if (vertices_.id) device.destroy_buffer(vertices_);
      vertices_ = device.create_buffer({bytes.size(), gpu::BufferUsage::Vertex});
      capacity_ = vertices_.id ? bytes.size() : 0;
    }
    if (!capacity_) return 0;
    device.write_buffer(vertices_, 0, bytes);
    segments_ = uint32_t(bolt.size());
    started_ = f.flash.started;
    azimuth_ = f.flash.azimuth;
    base_ = f.cloud_base;
    detail_ = f.detail;
    origin_ = {cam.eye.x, 0, cam.eye.z};
  }
  BoltBlock b{};
  b.view_proj = view_proj;
  const Vec3 o = to_float(origin_ - cam.eye);
  // 화소 하나의 각도: 이보다 가늘면 넓히고 그만큼 어둡게 하지 않는다 (번진 빛으로 보이는 줄기라서)
  b.origin = {o.x, o.y, o.z, 2.0f * std::tan(cam.fov_y * 0.5f) / float(std::max(1u, f.height))};
  const float k = float(f.luminance * f.flash.intensity);
  b.color = {k * 0.78f, k * 0.84f, k, float(f.fog_density)};
  b.size = {2.2f, 1.1f, float(f.cloud_base), 0};
  device.write_buffer(uniforms_, 0, gpu::as_bytes(b));
  gpu::Draw d;
  d.pipeline = pipeline_;
  d.vertices = vertices_;
  d.count = segments_ * 6;
  d.uniforms = uniforms_;
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = true;
  pass.load_depth = true;
  pass.label = "prism.render/lightning";
  device.render(pass, std::span<const gpu::Draw>(&d, 1));
  return segments_;
}

}  // namespace prism::scene
