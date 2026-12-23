#include "clouds.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

// shaders/clouds.wgsl의 Clouds와 같은 배치
struct CloudUniforms {
  Mat4 inv_view_proj;
  Mat4 prev_view_proj;
  Vec4 eye, sun_dir, sun_color, amb_top, amb_bottom, layer, shape, size, flags, shadow0, shadow1;
};
static_assert(sizeof(CloudUniforms) == 304);

constexpr uint32_t kShapeN = 64, kDetailN = 32;
constexpr double kMaxDistance = 60000;   // 구름을 보는 가장 먼 거리 (m)
constexpr double kSigma = 0.04;          // 짙기 1일 때 소광 (1/m): 적운 속 가시거리 수십 m
constexpr double kAlbedo = 0.95;
constexpr double kShadowExtent = 20000;  // 구름 그림자 지도 한 변 (m)

// 구름 모양 값: 진행과 그림자 지도가 같은 구름을 본다
void fill_shape(CloudUniforms& u, const gfx::RenderSettings& s) {
  const double bottom = s.cloud_height, top = s.cloud_height + std::max(50.0, s.cloud_thickness);
  u.amb_top.w = float(kSigma);
  u.layer = {float(bottom), float(top), float(std::clamp(s.cloud_cover, 0.0, 1.0)), float(std::clamp(s.cloud_density, 0.0, 1.0) * 1.5)};
  u.shape = {float(1.0 / std::max(200.0, s.cloud_scale * 2000.0)), float(std::clamp(s.cloud_detail, 0.0, 1.0)), 5.0f,
             float(std::clamp(s.cloud_type, 0, 5))};
}

}  // namespace

bool CloudRenderer::init(gpu::Device& device, std::string* error) {
  if (!set_shader(device, "clouds_noise", shaders::clouds_noise, error) || !set_shader(device, "clouds", shaders::clouds, error))
    return false;
  uniforms_ = device.create_buffer({512, gpu::BufferUsage::Uniform});
  shadow_uniforms_ = device.create_buffer({512, gpu::BufferUsage::Uniform});
  if (!uniforms_.id || !shadow_uniforms_.id) {
    if (error) *error = "구름 유니폼을 만들지 못함";
    return false;
  }
  return true;
}

bool CloudRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader,
                               std::string* error) {
  if (name == "clouds_noise") {
    gpu::ComputePipelineDesc cd;
    cd.shader = &shader;
    cd.images = 1;
    cd.image_3d[0] = true;
    cd.entry = "cs_shape";
    const gpu::PipelineHandle a = device.create_compute_pipeline(cd);
    cd.entry = "cs_detail";
    const gpu::PipelineHandle b = device.create_compute_pipeline(cd);
    if (!a.id || !b.id) {
      if (error) *error = "구름 잡음 파이프라인: " + device.last_error();
      return false;
    }
    shape_ = a;
    detail_ = b;
    noise_ready_ = false;  // 고친 셰이더로 다시 만든다
    return true;
  }
  gpu::ComputePipelineDesc cd;
  cd.shader = &shader;
  cd.entry = "cs_march";
  cd.uniform_size = sizeof(CloudUniforms);
  cd.textures = 4;
  cd.texture_3d[0] = cd.texture_3d[1] = true;
  cd.repeat = true;
  cd.images = 1;
  const gpu::PipelineHandle m = device.create_compute_pipeline(cd);
  cd.entry = "cs_shadow";
  cd.textures = 2;
  const gpu::PipelineHandle sh = device.create_compute_pipeline(cd);
  gpu::ComputePipelineDesc fd;
  fd.shader = &shader;
  fd.entry = "cs_shadow_flat";
  fd.uniform_size = sizeof(CloudUniforms);
  fd.images = 1;
  const gpu::PipelineHandle sf = device.create_compute_pipeline(fd);
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.vertex_entry = "vs_full";
  pd.fragment_entry = "fs_apply";
  pd.color_format = gpu::Format::RGBA16Float;
  pd.uniform_size = sizeof(CloudUniforms);
  pd.textures = 2;
  pd.depth_write = false;
  const gpu::PipelineHandle ap = device.create_pipeline(pd);
  if (!m.id || !sh.id || !sf.id || !ap.id) {
    if (error) *error = "구름 파이프라인: " + device.last_error();
    return false;
  }
  march_ = m;
  shadow_ = sh;
  shadow_flat_ = sf;
  apply_ = ap;
  return true;
}

bool CloudRenderer::make_noise(gpu::Device& device) {
  if (!shape_tex_.id)
    shape_tex_ = device.create_texture({.width = kShapeN, .height = kShapeN, .format = gpu::Format::RGBA16Float,
                                        .depth = kShapeN, .storage = true});
  if (!detail_tex_.id)
    detail_tex_ = device.create_texture({.width = kDetailN, .height = kDetailN, .format = gpu::Format::RGBA16Float,
                                         .depth = kDetailN, .storage = true});
  if (!shape_tex_.id || !detail_tex_.id) return false;
  gpu::Dispatch ds[2];
  ds[0].pipeline = shape_;
  ds[0].x = ds[0].y = ds[0].z = kShapeN / 4;
  ds[0].images[0] = shape_tex_;
  ds[1].pipeline = detail_;
  ds[1].x = ds[1].y = ds[1].z = kDetailN / 4;
  ds[1].images[0] = detail_tex_;
  device.compute(ds, "prism.render/clouds");
  noise_ready_ = true;
  return true;
}

void CloudRenderer::release_targets(gpu::Device& device) {
  for (auto& c : cloud_)
    if (c.id) {
      device.destroy_texture(c);
      c = {};
    }
  cw_ = ch_ = 0;
  history_ = false;
}

bool CloudRenderer::render(gpu::Device& device, const gfx::RenderSettings& s, const CloudFrame& f,
                           gpu::TextureHandle scene, gpu::TextureHandle out, uint32_t width, uint32_t height) {
  if (!march_.id || !apply_.id || !uniforms_.id) return false;
  if (!noise_ready_ && !make_noise(device)) return false;
  // 반 해상도 구름 그림 (번갈아 앞 프레임 그림이 된다)
  const uint32_t w = std::max(1u, (width + 1) / 2), h = std::max(1u, (height + 1) / 2);
  if (w != cw_ || h != ch_) {
    release_targets(device);
    for (auto& c : cloud_) c = device.create_texture({.width = w, .height = h, .format = gpu::Format::RGBA16Float, .storage = true});
    if (!cloud_[0].id || !cloud_[1].id) return false;
    cw_ = w;
    ch_ = h;
  }
  if (f.reset) history_ = false;
  CloudUniforms u{};
  u.inv_view_proj = f.inv_view_proj;
  u.prev_view_proj = f.prev_view_proj;
  u.eye = {float(f.noise_x), float(f.eye_y), float(f.noise_z), float(frame_++ % 1024)};
  u.sun_dir = {f.sun_dir.x, f.sun_dir.y, f.sun_dir.z, 0.75f};
  u.sun_color = {f.sun_color.x, f.sun_color.y, f.sun_color.z, float(kAlbedo)};
  u.amb_top = {f.amb_top.x, f.amb_top.y, f.amb_top.z, float(kSigma)};
  u.amb_bottom = {f.amb_bottom.x, f.amb_bottom.y, f.amb_bottom.z, float(kMaxDistance)};
  fill_shape(u, s);
  u.size = {float(w), float(h), float(std::clamp(s.cloud_steps, 8, 128)), s.cloud_steps >= 48 ? 6.0f : 4.0f};
  u.flags = {history_ ? 1.0f : 0.0f, 0.92f, float(width), float(height)};
  device.write_buffer(uniforms_, 0, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(&u), sizeof u));
  const int next = 1 - ping_;
  gpu::Dispatch d;
  d.pipeline = march_;
  d.x = (w + 7) / 8;
  d.y = (h + 7) / 8;
  d.uniforms = uniforms_;
  d.textures[0] = shape_tex_;
  d.textures[1] = detail_tex_;
  d.textures[2] = scene;
  d.textures[3] = cloud_[size_t(ping_)];
  d.images[0] = cloud_[size_t(next)];
  device.compute(std::span(&d, 1), "prism.render/clouds");
  ping_ = next;
  history_ = true;
  gpu::Draw dr;
  dr.pipeline = apply_;
  dr.count = 3;
  dr.uniforms = uniforms_;
  dr.texture = scene;
  dr.more[0] = cloud_[size_t(next)];
  gpu::PassDesc pass;
  pass.color = out;
  pass.label = "prism.render/clouds";
  device.render(pass, std::span(&dr, 1));
  return true;
}

gpu::TextureHandle CloudRenderer::render_shadow(gpu::Device& device, const gfx::RenderSettings& s, const CloudFrame& f,
                                                double dim, double strength, gfx::CloudShadowMap& map, bool flat) {
  if (!(flat ? shadow_flat_ : shadow_).id || !shadow_uniforms_.id) return {};
  if (!flat && !noise_ready_ && !make_noise(device)) return {};
  const uint32_t n = s.cloud_steps >= 64 ? 512 : 256;
  if (n != shadow_n_) {
    if (shadow_tex_.id) device.destroy_texture(shadow_tex_);
    shadow_tex_ = device.create_texture({.width = n, .height = n, .format = gpu::Format::RGBA16Float, .storage = true});
    shadow_n_ = shadow_tex_.id ? n : 0;
    if (!shadow_tex_.id) return {};
  }
  map = gfx::cloud_shadow_map(f.eye_y, f.noise_x, f.noise_z, {f.sun_dir.x, f.sun_dir.y, f.sun_dir.z}, s.cloud_height,
                              kShadowExtent, int(n));
  CloudUniforms u{};
  fill_shape(u, s);
  if (flat) {  // 하늘 패스의 판 구름 값 그대로 (덩어리 크기, 짙기 0..1)
    u.shape.x = float(1.0 / std::max(100.0, s.cloud_scale * 1000));
    u.layer.w = float(std::clamp(s.cloud_density, 0.0, 1.0));
  }
  u.shadow0 = {float(map.origin[0]), float(map.origin[1]), float(map.extent), float(n)};
  u.shadow1 = {float(map.k[0]), float(map.k[1]), float(dim), float(strength)};
  device.write_buffer(shadow_uniforms_, 0, std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(&u), sizeof u));
  gpu::Dispatch d;
  d.pipeline = flat ? shadow_flat_ : shadow_;
  d.x = d.y = (n + 7) / 8;
  d.uniforms = shadow_uniforms_;
  if (!flat) {
    d.textures[0] = shape_tex_;
    d.textures[1] = detail_tex_;
  }
  d.images[0] = shadow_tex_;
  device.compute(std::span(&d, 1), "prism.render/cloud_shadow");
  return shadow_tex_;
}

void CloudRenderer::shutdown(gpu::Device& device) {
  release_targets(device);
  if (shape_tex_.id) device.destroy_texture(shape_tex_);
  if (detail_tex_.id) device.destroy_texture(detail_tex_);
  shape_tex_ = detail_tex_ = {};
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  if (shadow_uniforms_.id) device.destroy_buffer(shadow_uniforms_);
  if (shadow_tex_.id) device.destroy_texture(shadow_tex_);
  uniforms_ = shadow_uniforms_ = {};
  shadow_tex_ = {};
  shadow_n_ = 0;
  noise_ready_ = false;
}

}  // namespace prism::scene
