#include "night_sky.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <vector>

#include "moon_near_png.hpp"
#include "prism/gfx/atmosphere.hpp"
#include "prism/gfx/environment.hpp"
#include "prism/gfx/stars.hpp"
#include "prism/image/image.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct NightBlock {
  Mat4 inv_view_proj;
  Vec4 rect, rot0, rot1, rot2, stars, moon_dir, moon_col, sun_dir, sky_ref, aurora;
};
static_assert(sizeof(NightBlock) <= gpu::kUniformAlign);

// shaders/stars.wgsl의 Stars와 같은 배치
struct StarBlock {
  Mat4 view_proj;
  Vec4 rot0, rot1, rot2, look, moon;
};
static_assert(sizeof(StarBlock) <= gpu::kUniformAlign);

struct StarVertex {
  float dir[3];
  float corner, mag, bv;
};

void put_star(StarVertex* v, float x, float y, float z, float mag, float bv) {
  for (int c = 0; c < 6; ++c) v[c] = {{x, y, z}, float(c), mag, bv};
}

double smooth(double a, double b, double x) {
  const double t = std::clamp((x - a) / (b - a), 0.0, 1.0);
  return t * t * (3 - 2 * t);
}

constexpr double kMoonRadius = 0.00452;  // 평균 0.259도 (rad)

// 달 앞면 그림을 풀어 밉까지 올린다. 작은 달에서 분화구가 반짝이지 않게 단계마다 네 화소를 평균낸다
gpu::TextureHandle load_moon(gpu::Device& device, std::string* error) {
  image::Image img;
  if (!image::decode_png(kMoonNearPng, &img, error)) return {};
  std::vector<std::vector<uint8_t>> levels{std::move(img.rgba8)};
  for (uint32_t w = img.width / 2; w >= 4; w /= 2) {
    const std::vector<uint8_t>& big = levels.back();
    std::vector<uint8_t> half(size_t(w) * w * 4);
    for (size_t y = 0; y < w; ++y)
      for (size_t x = 0; x < w; ++x)
        for (size_t c = 0; c < 4; ++c) {
          const size_t a = (y * 2 * w * 2 + x * 2) * 4 + c, b = a + size_t(w) * 8;
          half[(y * w + x) * 4 + c] = uint8_t((big[a] + big[a + 4] + big[b] + big[b + 4] + 2) / 4);
        }
    levels.push_back(std::move(half));
  }
  gpu::TextureDesc td{img.width, img.height, gpu::Format::RGBA8Unorm};
  td.mips = uint32_t(levels.size());
  const gpu::TextureHandle t = device.create_texture(td);
  const std::vector<std::span<const uint8_t>> spans(levels.begin(), levels.end());
  if (t.id && device.upload_texture(t, spans)) return t;
  if (error) *error = "달 그림: " + device.last_error();
  if (t.id) device.destroy_texture(t);
  return {};
}

}  // namespace

bool NightSkyRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({2 * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  if (!uniforms_.id) {
    if (error) *error = "밤하늘 유니폼: " + device.last_error();
    return false;
  }
  moon_ = load_moon(device, error);
  if (!moon_.id) return false;
  const auto catalog = gfx::star_catalog();
  std::vector<StarVertex> v(catalog.size() * 6);
  for (size_t i = 0; i < catalog.size(); ++i) {
    const gfx::CatalogStar& c = catalog[i];
    put_star(&v[i * 6], float(c.x) / 32767.0f, float(c.y) / 32767.0f, float(c.z) / 32767.0f, float(c.mag) / 100.0f, float(c.bv) / 100.0f);
  }
  star_vertices_ = device.create_buffer({v.size() * sizeof(StarVertex), gpu::BufferUsage::Vertex},
                                        gpu::as_bytes(std::span<const StarVertex>(v)));
  planet_vertices_ = device.create_buffer({gfx::kPlanetCount * 6 * sizeof(StarVertex), gpu::BufferUsage::Vertex});
  if (!star_vertices_.id || !planet_vertices_.id) {
    if (error) *error = "별 정점: " + device.last_error();
    return false;
  }
  return set_shader(device, "night_sky", shaders::night_sky, error) && set_shader(device, "stars", shaders::stars, error);
}

void NightSkyRenderer::shutdown(gpu::Device& device) {
  for (gpu::BufferHandle* b : {&uniforms_, &star_vertices_, &planet_vertices_}) {
    if (b->id) device.destroy_buffer(*b);
    *b = {};
  }
  if (moon_.id) device.destroy_texture(moon_);
  moon_ = {};
}

bool NightSkyRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  const bool stars = name == "stars";
  pd.texture = !stars;
  pd.uniform_size = stars ? sizeof(StarBlock) : sizeof(NightBlock);
  if (stars) {
    pd.vertex.stride = sizeof(StarVertex);
    pd.vertex.attribute_count = 2;
    pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x3, 0};
    pd.vertex.attributes[1] = {1, gpu::VertexFormat::Float32x3, 12};
  }
  pd.blend_mode = gpu::Blend::Add;
  pd.depth_write = false;
  const gpu::PipelineHandle h = device.create_pipeline(pd);
  if (!h.id) {
    if (error) *error = "밤하늘 파이프라인: " + device.last_error();
    return false;
  }
  (stars ? star_pipeline_ : pipeline_) = h;
  return true;
}

namespace {
struct NightLook {
  double moon_illum = 1, moon_el = 0, dark = 0, star_k = 0, moon_radius = 0;
  bool moon_up = false, any_aurora = false;
};
NightLook night_look(const gfx::RenderSettings& s, const NightSkyFrame& f) {
  NightLook l;
  l.moon_illum = s.moon_real ? (1 - std::cos(s.moon_phase * 2 * 3.14159265358979)) / 2 : 1.0;
  l.moon_el = std::asin(std::clamp(f.moon_dir[1], -1.0, 1.0)) * 180 / 3.14159265358979;
  l.dark = smooth(-4, -14, s.sun_elevation);  // 해가 지고 하늘이 어두워진 만큼 별이 보인다
  l.star_k = l.dark * s.star_brightness * f.clear_sky;
  l.moon_radius = kMoonRadius * s.moon_size;
  l.moon_up = l.moon_el * 3.14159265358979 / 180 > -l.moon_radius;
  l.any_aurora = s.aurora > 0.001 && l.dark > 0;
  return l;
}
}  // namespace

bool NightSkyRenderer::shown(const gfx::RenderSettings& s, const NightSkyFrame& f) const {
  if (!pipeline_.id || !s.stars) return false;
  const NightLook l = night_look(s, f);
  return l.star_k > 0 || l.moon_up || s.rainbow > 0.001 || l.any_aurora;
}

NightSkyStats NightSkyRenderer::draw(gpu::Device& device, gpu::TextureHandle color, const gfx::RenderSettings& s,
                                     const NightSkyFrame& f) {
  NightSkyStats st;
  if (!shown(s, f)) return st;
  const auto [moon_illum, moon_el, dark, star_k, moon_radius, moon_up, any_aurora] = night_look(s, f);
  const double limit = gfx::star_limiting_magnitude(s.sun_elevation, s.light_pollution, moon_el, moon_illum);
  NightBlock b{};
  b.inv_view_proj = f.inv_view_proj;
  b.rect = f.rect;
  // 월드 → 그날 적도 → J2000 적도 (별 목록과 은하수가 J2000이다). 시간대가 꺼져 있으면 세차 없이
  const std::array<double, 9> w = gfx::equatorial_from_world(s.sky_lst, s.sky_latitude, s.sky_north);
  std::array<double, 9> r = w;
  if (s.sky_day > 0) {
    const std::array<double, 9> p = gfx::precession(s.sky_day);
    for (size_t i = 0; i < 3; ++i)
      for (size_t j = 0; j < 3; ++j) r[i * 3 + j] = p[i] * w[j] + p[i + 3] * w[j + 3] + p[i + 6] * w[j + 6];
  }
  b.rot0 = {float(r[0]), float(r[1]), float(r[2]), 0};
  b.rot1 = {float(r[3]), float(r[4]), float(r[5]), 0};
  b.rot2 = {float(r[6]), float(r[7]), float(r[8]), 0};
  b.stars = {float(std::max(0.0, star_k) * 0.6), float(limit), float(std::fmod(f.time, 3600.0)),
             float(s.milky_way * std::pow(1 - std::clamp(s.light_pollution, 0.0, 1.0), 2.0))};
  double moon_slope = 0;
  if (moon_up) {
    // 달빛이 구름에 가리면 원반도 흐려진다
    const double k = f.clear_sky;
    const gfx::SkyDisc disc = gfx::sky_disc(moon_el * 3.14159265358979 / 180, moon_radius, {s.atmo_rayleigh, s.atmo_mie, 0.2});
    b.moon_dir = {float(f.moon_dir[0]), float(f.moon_dir[1]), float(f.moon_dir[2]), float(moon_radius)};
    // 지구 반사광은 달이 가늘수록 밝다 (달에서 본 지구가 보름에 가깝다)
    b.moon_col = {float(f.moon_color[0] * k * disc.transmittance[0]), float(f.moon_color[1] * k * disc.transmittance[1]),
                  float(f.moon_color[2] * k * disc.transmittance[2]), float(0.012 * (1 - moon_illum))};
    moon_slope = disc.slope;
  }
  b.sun_dir = {float(f.sun_dir[0]), float(f.sun_dir[1]), float(f.sun_dir[2]), float(std::clamp(s.rainbow, 0.0, 1.0))};
  b.sky_ref = {float(f.rainbow_light[0]), float(f.rainbow_light[1]), float(f.rainbow_light[2]),
               float(any_aurora ? s.aurora * dark : 0.0)};
  b.aurora = {float(std::fmod(f.time, 3600.0)), float(moon_slope), 0, 0};
  device.write_buffer(uniforms_, 0, gpu::as_bytes(b));
  std::array<gpu::Draw, 3> draws;
  size_t draw_count = 0;
  gpu::Draw d;
  d.pipeline = pipeline_;
  d.count = 3;
  d.uniforms = uniforms_;
  d.uniform_offset = 0;
  d.texture = moon_;
  draws[draw_count++] = d;
  if (star_k > 0 && star_pipeline_.id) {
    StarBlock sb;
    sb.view_proj = f.view_proj;
    sb.rot0 = {float(r[0]), float(r[3]), float(r[6]), 0};
    sb.rot1 = {float(r[1]), float(r[4]), float(r[7]), 0};
    sb.rot2 = {float(r[2]), float(r[5]), float(r[8]), 0};
    sb.look = {float(star_k * 0.6), float(limit), float(std::fmod(f.time, 3600.0)), f.pixel};
    sb.moon = b.moon_dir;
    device.write_buffer(uniforms_, gpu::kUniformAlign, gpu::as_bytes(sb));
    d.pipeline = star_pipeline_;
    d.texture = {};
    d.uniform_offset = gpu::kUniformAlign;
    // 목록은 밝은 것부터라 한계 등급까지만 그린다 (도시 하늘에서는 수백 개)
    st.stars = gfx::stars_brighter_than(limit);
    d.vertices = star_vertices_;
    d.count = st.stars * 6;
    if (d.count) draws[draw_count++] = d;
    if (s.planets && s.sky_day > 0) {
      std::array<StarVertex, gfx::kPlanetCount * 6> v;
      for (const gfx::Planet& p : gfx::planets(s.sky_day))
        if (p.magnitude < limit)
          put_star(&v[st.planets++ * 6], float(p.dir[0]), float(p.dir[1]), float(p.dir[2]), float(p.magnitude), float(p.bv + 10));
      if (st.planets) {
        device.write_buffer(planet_vertices_, 0, gpu::as_bytes(std::span<const StarVertex>(v.data(), st.planets * 6)));
        d.vertices = planet_vertices_;
        d.count = st.planets * 6;
        draws[draw_count++] = d;
      }
    }
  }
  gpu::PassDesc pass;
  pass.color = color;
  pass.load = true;
  pass.label = "prism.render/night_sky";
  device.render(pass, std::span<const gpu::Draw>(draws.data(), draw_count));
  st.drawn = true;
  st.limiting_magnitude = star_k > 0 ? limit : 0.0;
  st.rainbow = s.rainbow;
  return st;
}

}  // namespace prism::scene
