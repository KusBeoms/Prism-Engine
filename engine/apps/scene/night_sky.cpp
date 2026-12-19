#include "night_sky.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "prism/gfx/environment.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct NightBlock {
  Mat4 inv_view_proj;
  Vec4 rect, rot0, rot1, rot2, stars, moon_dir, moon_col, sun_dir, sky_ref, aurora;
};
static_assert(sizeof(NightBlock) <= gpu::kUniformAlign);

double smooth(double a, double b, double x) {
  const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

constexpr double kMoonRadiusCos = 0.99998971;  // cos(0.26°)

}  // namespace

bool NightSkyRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  if (!uniforms_.id) {
    if (error) *error = "밤하늘 유니폼: " + device.last_error();
    return false;
  }
  return set_shader(device, shaders::night_sky, error);
}

void NightSkyRenderer::shutdown(gpu::Device& device) {
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  uniforms_ = {};
}

bool NightSkyRenderer::set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.uniform_size = sizeof(NightBlock);
  pd.blend_mode = gpu::Blend::Add;
  pd.depth_write = false;
  const gpu::PipelineHandle h = device.create_pipeline(pd);
  if (!h.id) {
    if (error) *error = "밤하늘 파이프라인: " + device.last_error();
    return false;
  }
  pipeline_ = h;
  return true;
}

NightSkyStats NightSkyRenderer::draw(gpu::Device& device, gpu::TextureHandle color, const gfx::RenderSettings& s,
                                     const NightSkyFrame& f) {
  NightSkyStats st;
  if (!pipeline_.id || !s.stars) return st;
  const double moon_illum = s.moon_real ? (1 - std::cos(s.moon_phase * 2 * 3.14159265358979)) / 2 : 1.0;
  const double moon_el = std::asin(std::clamp(f.moon_dir[1], -1.0, 1.0)) * 180 / 3.14159265358979;
  const double dark = smooth(-4, -14, s.sun_elevation);  // 해가 지고 하늘이 어두워진 만큼 별이 보인다
  const double limit = gfx::star_limiting_magnitude(s.sun_elevation, s.light_pollution, moon_el, moon_illum);
  const double star_k = dark * s.star_brightness * f.clear_sky;
  const bool moon_up = moon_el > -1;
  const bool any_aurora = s.aurora > 0.001 && dark > 0;
  if (star_k <= 0 && !moon_up && s.rainbow <= 0.001 && !any_aurora) return st;
  NightBlock b{};
  b.inv_view_proj = f.inv_view_proj;
  b.rect = f.rect;
  const std::array<double, 9> r = gfx::equatorial_from_world(s.sky_lst, s.sky_latitude, s.sky_north);
  b.rot0 = {float(r[0]), float(r[1]), float(r[2]), 0};
  b.rot1 = {float(r[3]), float(r[4]), float(r[5]), 0};
  b.rot2 = {float(r[6]), float(r[7]), float(r[8]), 0};
  b.stars = {float(std::max(0.0, star_k) * 0.6), float(limit), float(std::fmod(f.time, 3600.0)),
             float(s.milky_way * std::pow(1 - std::clamp(s.light_pollution, 0.0, 1.0), 2.0))};
  if (moon_up) {
    // 달빛이 구름에 가리면 원반도 흐려진다
    const double k = f.clear_sky;
    b.moon_dir = {float(f.moon_dir[0]), float(f.moon_dir[1]), float(f.moon_dir[2]), float(kMoonRadiusCos)};
    b.moon_col = {float(f.moon_color[0] * k), float(f.moon_color[1] * k), float(f.moon_color[2] * k), 0.012f};
  }
  b.sun_dir = {float(f.sun_dir[0]), float(f.sun_dir[1]), float(f.sun_dir[2]), float(std::clamp(s.rainbow, 0.0, 1.0))};
  b.sky_ref = {float(f.rainbow_light[0]), float(f.rainbow_light[1]), float(f.rainbow_light[2]),
               float(any_aurora ? s.aurora * dark : 0.0)};
  b.aurora = {float(std::fmod(f.time, 3600.0)), 0, 0, 0};
  device.write_buffer(uniforms_, 0, gpu::as_bytes(b));
  gpu::Draw d;
  d.pipeline = pipeline_;
  d.count = 3;
  d.uniforms = uniforms_;
  d.uniform_offset = 0;
  gpu::PassDesc pass;
  pass.color = color;
  pass.load = true;
  pass.label = "prism.render/night_sky";
  device.render(pass, std::span<const gpu::Draw>(&d, 1));
  st.drawn = true;
  st.limiting_magnitude = star_k > 0 ? limit : 0.0;
  st.rainbow = s.rainbow;
  return st;
}

}  // namespace prism::scene
