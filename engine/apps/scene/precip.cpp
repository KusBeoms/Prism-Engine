#include "precip.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct PrecipBlock {
  Mat4 view_proj;
  Vec4 box, eye, fall, look, light;
};
static_assert(sizeof(PrecipBlock) <= gpu::kUniformAlign);

}  // namespace

bool PrecipRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  if (!uniforms_.id) {
    if (error) *error = "비 유니폼: " + device.last_error();
    return false;
  }
  return set_shader(device, shaders::precip, error);
}

void PrecipRenderer::shutdown(gpu::Device& device) {
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  uniforms_ = {};
}

bool PrecipRenderer::set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.depth_format = gpu::Format::Depth32Float;
  pd.depth_write = false;
  pd.uniform_size = sizeof(PrecipBlock);
  pd.blend_mode = gpu::Blend::Over;
  pd.cull = gpu::CullMode::None;
  const gpu::PipelineHandle h = device.create_pipeline(pd);
  if (!h.id) {
    if (error) *error = "비 파이프라인: " + device.last_error();
    return false;  // 앞의 것을 그대로 쓴다
  }
  pipeline_ = h;
  return true;
}

uint32_t PrecipRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, const Camera& cam,
                              const Mat4& view_proj, const PrecipFrame& f) {
  if (!pipeline_.id || f.intensity <= 0.001) return 0;
  const bool snow = f.kind == 2;
  // 상자: 비는 넓고 낮게, 눈은 느려 더 좁게. 방울 수는 세기에 비례
  const float bx = snow ? 36.0f : 44.0f, by = snow ? 24.0f : 30.0f;
  const uint32_t drops = std::min(f.max_drops, uint32_t(std::lround(f.intensity * double(f.max_drops))));
  if (drops == 0) return 0;
  PrecipBlock b{};
  b.view_proj = view_proj;
  b.box = {bx, by, bx, float(drops)};
  auto fold = [](double v, double p) { return float(std::fmod(std::fmod(v, p) + p, p)); };
  b.eye = {fold(cam.eye.x, bx), fold(cam.eye.y, by), fold(cam.eye.z, bx), float(std::fmod(f.time, 3600.0))};
  const float down = snow ? -1.2f : f.kind == 1 ? -5.0f : -8.5f;  // 떨어지는 빠르기 (m/s)
  const float drift = snow ? 0.6f : 0.35f;                        // 바람을 따르는 정도
  b.fall = {f.wind.x * drift, down, f.wind.z * drift, snow ? 0.0f : 0.012f};
  b.look = {snow ? 0.035f : 0.012f, float(snow ? 0.85 : 0.35 + 0.25 * f.intensity), float(f.kind), snow ? 0.25f : 0.0f};
  b.light = {f.light.x, f.light.y, f.light.z, 0};
  device.write_buffer(uniforms_, 0, gpu::as_bytes(b));
  gpu::Draw d;
  d.pipeline = pipeline_;
  d.count = drops * 6;
  d.uniforms = uniforms_;
  d.uniform_offset = 0;
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = true;
  pass.load_depth = true;
  pass.label = "prism.render/precip";
  device.render(pass, std::span<const gpu::Draw>(&d, 1));
  return drops;
}

}  // namespace prism::scene
