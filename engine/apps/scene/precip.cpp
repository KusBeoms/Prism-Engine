#include "precip.hpp"

#include <algorithm>
#include <array>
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

Vec3 precip_fall(gfx::PrecipKind kind, const Vec3& wind) {
  const bool snow = kind == gfx::PrecipKind::Snow;
  const float down = snow ? -1.2f : kind == gfx::PrecipKind::Sleet ? -5.0f : -8.5f;
  const float drift = snow ? 0.6f : 0.35f;
  return {wind.x * drift, down, wind.z * drift};
}

Vec3 precip_slant(gfx::PrecipKind kind, double snow, const Vec3& wind) {
  if (kind == gfx::PrecipKind::Sleet || snow <= 0 || snow >= 1)
    return precip_fall(kind == gfx::PrecipKind::Sleet ? kind : snow >= 1 ? gfx::PrecipKind::Snow : gfx::PrecipKind::Rain, wind);
  const Vec3 r = precip_fall(gfx::PrecipKind::Rain, wind), s = precip_fall(gfx::PrecipKind::Snow, wind);
  const float t = float(snow);
  auto slope = [t](float a, float ay, float b, float by) { return -(a / ay * (1 - t) + b / by * t); };
  return {slope(r.x, r.y, s.x, s.y), -1.0f, slope(r.z, r.y, s.z, s.y)};
}

bool PrecipRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({gpu::kUniformAlign * 2, gpu::BufferUsage::Uniform});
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
  // 비와 눈을 겹마다 그린다: 눈의 몫만큼 눈송이, 나머지는 빗줄기. 못 박은 진눈깨비는 느린 빗줄기 한 겹이다
  const bool sleet = f.kind == gfx::PrecipKind::Sleet;
  const double share = sleet ? 0.0 : std::clamp(f.snow, 0.0, 1.0);
  const double total = std::min(double(f.max_drops), double(std::lround(f.intensity * double(f.max_drops))));
  PrecipStats stats;
  std::array<gpu::Draw, 2> draws;
  size_t n = 0;
  for (const bool snow : {false, true}) {
    const uint32_t want = uint32_t(std::lround(total * (snow ? share : 1 - share)));
    const uint32_t drops = f.streaks ? want : 0;
    // 튀는 물방울은 땅 높이를 아는 지도가 있을 때만. 눈은 튀지 않고 진눈깨비는 반만
    const uint32_t splashes = f.splashes && f.cover && !snow ? want / (sleet ? 8 : 4) : 0;
    if (drops + splashes == 0) continue;
    const gfx::PrecipKind kind = snow ? gfx::PrecipKind::Snow : sleet ? gfx::PrecipKind::Sleet : gfx::PrecipKind::Rain;
    // 상자: 비는 넓고 낮게, 눈은 느려 더 좁게
    const float bx = snow ? 36.0f : 44.0f, by = snow ? 24.0f : 30.0f;
    PrecipBlock b{};
    b.view_proj = view_proj;
    b.box = {bx, by, bx, float(drops)};
    auto fold = [](double v, double p) { return float(std::fmod(std::fmod(v, p) + p, p)); };
    b.eye = {fold(cam.eye.x, bx), fold(cam.eye.y, by), fold(cam.eye.z, bx), float(std::fmod(f.time, 3600.0))};
    const Vec3 fall = precip_fall(kind, f.wind);
    b.fall = {fall.x, fall.y, fall.z, snow ? 0.0f : 0.012f};
    b.look = {snow ? 0.035f : 0.012f, float(snow ? 0.85 : 0.35 + 0.25 * f.intensity), float(int(kind)), snow ? 0.25f : 0.0f};
    b.light = {f.light.x, f.light.y, f.light.z, 0};
    if (f.cover) {
      const gfx::RainCover& c = *f.cover;
      b.cover0 = {float(c.k[0]), float(c.k[1]), float(1 / c.extent), float(c.height)};
      b.cover1 = {float(c.off[0]), float(c.off[1]), float(c.floor), float(kSplashBox)};
      b.splash = {fold(cam.eye.x - c.k[0] * cam.eye.y, float(kSplashBox)), fold(cam.eye.z - c.k[1] * cam.eye.y, float(kSplashBox)),
                  float(kSplashTime), float(0.35 + 0.3 * f.intensity)};
    }
    const uint32_t offset = snow ? gpu::kUniformAlign : 0;
    device.write_buffer(uniforms_, offset, gpu::as_bytes(b));
    gpu::Draw& d = draws[n++];
    d.pipeline = pipeline_;
    d.count = (drops + splashes) * 6;
    d.texture = f.cover_map;
    d.uniforms = uniforms_;
    d.uniform_offset = offset;
    stats.drops += drops;
    stats.splashes += splashes;
  }
  if (n == 0) return {};
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = true;
  pass.load_depth = true;
  pass.label = "prism.render/precip";
  device.render(pass, std::span<const gpu::Draw>(draws.data(), n));
  return stats;
}

}  // namespace prism::scene
