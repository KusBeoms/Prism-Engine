#include "precip.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct PrecipBlock {
  Mat4 view_proj;
  Vec4 box, eye, fall, look, light, cover0, cover1, splash;
};
static_assert(sizeof(PrecipBlock) <= gpu::kUniformAlign);

constexpr double kSplashBox = 24;     // 튀는 물방울을 세우는 카메라 둘레 한 변 (m)
constexpr double kSplashTime = 0.22;  // 한 번 튀는 시간 (초)

}  // namespace

Vec3 precip_fall(int kind, const Vec3& wind) {
  const float down = kind == 2 ? -1.2f : kind == 1 ? -5.0f : -8.5f;
  const float drift = kind == 2 ? 0.6f : 0.35f;
  return {wind.x * drift, down, wind.z * drift};
}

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
  pd.textures = 1;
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

PrecipStats PrecipRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth, const Camera& cam,
                              const Mat4& view_proj, const PrecipFrame& f) {
  if (!pipeline_.id || f.intensity <= 0.001 || !f.cover_map.id) return {};
  const bool snow = f.kind == 2;
  // 상자: 비는 넓고 낮게, 눈은 느려 더 좁게. 방울 수는 세기에 비례
  const float bx = snow ? 36.0f : 44.0f, by = snow ? 24.0f : 30.0f;
  const uint32_t want = std::min(f.max_drops, uint32_t(std::lround(f.intensity * double(f.max_drops))));
  const uint32_t drops = f.streaks ? want : 0;
  // 튀는 물방울은 땅 높이를 아는 지도가 있을 때만. 눈은 튀지 않고 진눈깨비는 반만
  const uint32_t splashes = f.splashes && f.cover && !snow ? want / (f.kind == 1 ? 8 : 4) : 0;
  if (drops + splashes == 0) return {};
  PrecipBlock b{};
  b.view_proj = view_proj;
  b.box = {bx, by, bx, float(drops)};
  auto fold = [](double v, double p) { return float(std::fmod(std::fmod(v, p) + p, p)); };
  b.eye = {fold(cam.eye.x, bx), fold(cam.eye.y, by), fold(cam.eye.z, bx), float(std::fmod(f.time, 3600.0))};
  const Vec3 fall = precip_fall(f.kind, f.wind);
  b.fall = {fall.x, fall.y, fall.z, snow ? 0.0f : 0.012f};
  b.look = {snow ? 0.035f : 0.012f, float(snow ? 0.85 : 0.35 + 0.25 * f.intensity), float(f.kind), snow ? 0.25f : 0.0f};
  b.light = {f.light.x, f.light.y, f.light.z, 0};
  if (f.cover) {
    const gfx::RainCover& c = *f.cover;
    b.cover0 = {float(c.k[0]), float(c.k[1]), float(1 / c.extent), float(c.height)};
    b.cover1 = {float(c.off[0]), float(c.off[1]), float(c.floor), float(kSplashBox)};
    b.splash = {fold(cam.eye.x - c.k[0] * cam.eye.y, float(kSplashBox)), fold(cam.eye.z - c.k[1] * cam.eye.y, float(kSplashBox)),
                float(kSplashTime), float(0.35 + 0.3 * f.intensity)};
  }
  device.write_buffer(uniforms_, 0, gpu::as_bytes(b));
  gpu::Draw d;
  d.pipeline = pipeline_;
  d.count = (drops + splashes) * 6;
  d.texture = f.cover_map;
  d.uniforms = uniforms_;
  d.uniform_offset = 0;
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = true;
  pass.load_depth = true;
  pass.label = "prism.render/precip";
  device.render(pass, std::span<const gpu::Draw>(&d, 1));
  return {drops, splashes};
}

}  // namespace prism::scene
