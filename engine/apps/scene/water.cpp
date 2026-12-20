#include "water.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct BodyBlock {
  Mat4 model;
  Vec4 grid, ring, color, look, flow;
};
static_assert(sizeof(BodyBlock) <= gpu::kUniformAlign);

struct WaterFrameBlock {
  Mat4 view_proj;
  Vec4 sun_dir, sun_color, env, screen, eye;
  Vec4 waves[kMaxWaterBodies * gfx::kWaterWaves * 2];
};
static_assert(sizeof(WaterFrameBlock) <= gpu::kMaxFrameUniform);

constexpr double kFold = 1024.0;
float fold(double v) { return float(v - kFold * std::floor(v / kFold)); }

double len3(const std::array<double, 3>& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

// 바다 고리: 첫 간격 r0, 고리마다 g배. r0·(g^N − 1)/(g − 1) = far가 되는 g를 반 나누기로
double ring_growth(double r0, int rings, double far) {
  double lo = 1.0001, hi = 2.0;
  for (int i = 0; i < 60; ++i) {
    const double g = 0.5 * (lo + hi);
    const double r = r0 * (std::pow(g, rings) - 1) / (g - 1);
    (r > far ? hi : lo) = g;
  }
  return 0.5 * (lo + hi);
}

}  // namespace

bool WaterRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({gpu::kUniformAlign * kMaxWaterBodies, gpu::BufferUsage::Uniform});
  frame_ = device.create_buffer({sizeof(WaterFrameBlock), gpu::BufferUsage::Uniform});
  if (!uniforms_.id || !frame_.id) {
    if (error) *error = "물 유니폼: " + device.last_error();
    return false;
  }
  return set_shader(device, shaders::water, error);
}

void WaterRenderer::shutdown(gpu::Device& device) {
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  if (frame_.id) device.destroy_buffer(frame_);
  uniforms_ = frame_ = {};
}

bool WaterRenderer::set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.depth_format = gpu::Format::Depth32Float;
  pd.uniform_size = sizeof(BodyBlock);
  pd.textures = 2;
  pd.frame_uniform_size = sizeof(WaterFrameBlock);
  pd.cull = gpu::CullMode::None;
  const gpu::PipelineHandle surface = device.create_pipeline(pd);
  if (!surface.id) {
    if (error) *error = "물 파이프라인: " + device.last_error();
    return false;  // 앞의 것을 그대로 쓴다
  }
  pd.vertex_entry = "vs_full";
  pd.fragment_entry = "fs_under";
  pd.depth_format = gpu::Format::Undefined;
  pd.depth_write = false;
  const gpu::PipelineHandle under = device.create_pipeline(pd);
  if (!under.id) {
    if (error) *error = "물 밑 파이프라인: " + device.last_error();
    return false;
  }
  surface_ = surface;
  under_ = under;
  return true;
}

bool WaterRenderer::underwater(const WaterFrameInput& in, const Camera& cam) const {
  for (const WaterBodyInput& b : in.bodies) {
    if (b.params.kind != gfx::WaterKind::Ocean) continue;
    const gfx::WaterWaves waves = gfx::water_waves(b.params, in.wind_speed, in.wind_direction, in.seed);
    return cam.eye.y < b.position[1] + gfx::water_height(waves, cam.eye.x, cam.eye.z, in.time);
  }
  return false;
}

WaterStats WaterRenderer::draw(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle depth,
                               gpu::TextureHandle scene_copy, gpu::TextureHandle env, uint32_t w, uint32_t h,
                               const Camera& cam, const Mat4& view_proj, const WaterFrameInput& in, const WaterLook& look) {
  WaterStats st;
  if (!surface_.id || in.bodies.empty()) return st;
  WaterFrameBlock fb{};
  fb.view_proj = view_proj;
  fb.sun_dir = {look.sun_dir.x, look.sun_dir.y, look.sun_dir.z, float(std::clamp(look.ssr_steps, 0, 48))};
  fb.sun_color = {look.sun_color.x, look.sun_color.y, look.sun_color.z, float(std::fmod(in.time, 3600.0))};
  fb.env = {look.env.x, look.env.y, look.env.z, float(std::clamp(look.rain, 0.0, 1.0))};
  fb.eye = {fold(cam.eye.x), fold(cam.eye.z), float(cam.eye.y), float(in.wind_speed)};
  const int rings = std::clamp(look.rings, 16, 512);
  std::vector<gpu::Draw> draws;
  const WaterBodyInput* ocean = nullptr;
  int ocean_slot = -1;
  for (const WaterBodyInput& b : in.bodies) {
    if (int(draws.size()) >= kMaxWaterBodies) break;
    const int slot = int(draws.size());
    const gfx::WaterWaves waves = gfx::water_waves(b.params, in.wind_speed, in.wind_direction, in.seed);
    for (int i = 0; i < gfx::kWaterWaves; ++i) {
      const gfx::WaterWave& wv = waves.w[size_t(i)];
      const size_t k = size_t(slot * gfx::kWaterWaves + i) * 2;
      fb.waves[k] = {float(wv.dir_x), float(wv.dir_z), float(wv.k), float(wv.amp)};
      fb.waves[k + 1] = {float(wv.q), float(gfx::water_phase(wv, cam.eye.x, cam.eye.z, in.time)), 0, 0};
    }
    BodyBlock bb{};
    const gfx::WaterParams& p = b.params;
    bb.color = {float(p.color[0]), float(p.color[1]), float(p.color[2]), float(p.clarity)};
    bb.look = {float(p.roughness), float(p.foam), float(p.flow_speed), 2.0f};
    gpu::Draw d;
    d.pipeline = surface_;
    d.uniforms = uniforms_;
    d.uniform_offset = uint32_t(slot) * gpu::kUniformAlign;
    d.texture = scene_copy;
    d.more[0] = env;
    d.frame_uniforms = frame_;
    const double wa = in.wind_direction * 3.14159265358979 / 180.0;
    if (p.kind == gfx::WaterKind::Ocean) {
      ocean = &b;
      ocean_slot = slot;
      const double above = std::max(0.0, std::abs(cam.eye.y - b.position[1]));
      const double r0 = std::max(0.2, above * 0.012);
      const int segs = rings + rings / 2;
      const double far = std::max(20000.0, above * 40.0);
      bb.grid = {0, float(rings), float(segs), float(slot)};
      bb.ring = {float(r0), float(ring_growth(r0, rings, far)), float(far), float(b.position[1] - cam.eye.y)};
      // 잔물결은 바람을 따라 흐른다
      const double drift = 0.2 + 0.05 * in.wind_speed;
      bb.flow = {0, 0, fold(cam.eye.x - std::sin(wa) * drift * in.time), fold(cam.eye.z - std::cos(wa) * drift * in.time)};
      d.count = uint32_t(rings * segs * 6);
    } else {
      const double sx = len3(b.axis_x), sz = len3(b.axis_z);
      if (sx < 1e-3 || sz < 1e-3) continue;
      const int nx = std::clamp(int(std::ceil(sx / 0.75)), 2, rings), nz = std::clamp(int(std::ceil(sz / 0.75)), 2, rings);
      const Vec3 o{float(b.position[0] - cam.eye.x), float(b.position[1] - cam.eye.y), float(b.position[2] - cam.eye.z)};
      Mat4 m = Mat4::identity();
      for (int r = 0; r < 3; ++r) {
        m.m[size_t(0 * 4 + r)] = float(b.axis_x[size_t(r)]);
        m.m[size_t(1 * 4 + r)] = float(b.axis_y[size_t(r)]);
        m.m[size_t(2 * 4 + r)] = float(b.axis_z[size_t(r)]);
      }
      m.m[12] = o.x;
      m.m[13] = o.y;
      m.m[14] = o.z;
      bb.model = m;
      bb.grid = {float(int(p.kind)), float(nx), float(nz), float(slot)};
      // 판 무늬 좌표: 로컬 m. 흐름은 로컬 -Z 쪽이라 무늬가 −Z로 흐르게 +Z로 민다. 고인 물은 바람 쪽으로 천천히
      const double drift = p.flow_speed > 0 ? p.flow_speed : 0.15 + 0.03 * in.wind_speed;
      bb.flow = {float(sx), float(sz), p.flow_speed > 0 ? 0.0f : fold(-std::sin(wa) * drift * in.time),
                 fold(p.flow_speed > 0 ? drift * in.time : -std::cos(wa) * drift * in.time)};
      d.count = uint32_t(nx * nz * 6);
    }
    device.write_buffer(uniforms_, uint64_t(slot) * gpu::kUniformAlign, gpu::as_bytes(bb));
    draws.push_back(d);
    st.vertices += d.count;
  }
  st.bodies = int(draws.size());
  if (draws.empty()) return st;
  // 카메라가 바다 밑인지 (파도 포함)
  double cam_depth = 0;
  if (ocean) {
    const gfx::WaterWaves waves = gfx::water_waves(ocean->params, in.wind_speed, in.wind_direction, in.seed);
    cam_depth = ocean->position[1] + gfx::water_height(waves, cam.eye.x, cam.eye.z, in.time) - cam.eye.y;
    st.underwater = cam_depth > 0;
  }
  fb.screen = {float(w), float(h), st.underwater ? 1.0f : 0.0f, float(std::max(0.0, cam_depth))};
  device.write_buffer(frame_, 0, gpu::as_bytes(fb));
  if (st.underwater && look.underwater && under_.id) {
    gpu::Draw d = draws[size_t(ocean_slot)];
    d.pipeline = under_;
    d.count = 3;
    gpu::PassDesc pass;
    pass.color = color;
    pass.load = true;
    pass.label = "prism.render/underwater";
    device.render(pass, std::span<const gpu::Draw>(&d, 1));
  }
  gpu::PassDesc pass;
  pass.color = color;
  pass.depth = depth;
  pass.load = true;
  pass.load_depth = true;
  pass.label = "prism.render/water";
  device.render(pass, draws);
  return st;
}

}  // namespace prism::scene
