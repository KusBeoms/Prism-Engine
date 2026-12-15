#include "frame.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "prism/gfx/brdf.hpp"
#include "prism/gpu/half.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

// shaders/post.wgsl의 Post와 같은 배치
struct PostUniforms {
  Mat4 inv_view_proj;
  Mat4 prev_view_proj;
  Vec4 texel{0, 0, 0, 0};
  Vec4 a{0, 0, 0, 0};
  Vec4 b{0, 0, 0, 0};
  Vec4 rect{0, 0, 1, 1};
};
static_assert(sizeof(PostUniforms) == 192 && sizeof(PostUniforms) <= gpu::kUniformAlign);

// shaders/sky.wgsl의 Sky와 같은 배치
struct SkyUniforms {
  Mat4 inv_view_proj;
  Vec4 sun_dir, zenith, horizon, ground, halo, rect;
};
static_assert(sizeof(SkyUniforms) == 160 && sizeof(SkyUniforms) <= gpu::kUniformAlign);

constexpr uint32_t kSlots = 40;     // 유니폼 칸 수 (한 프레임 패스 수보다 넉넉히)
constexpr int kLumSize = 64;        // 자동 노출: log 휘도를 먼저 줄이는 크기
constexpr float kSkyDistance = 60000.0f;

Vec4 v4(const gfx::V3& v, double w) { return {float(v[0]), float(v[1]), float(v[2]), float(w)}; }

gpu::PipelineDesc full_screen(const gpu::ShaderBlob* shader, const char* fragment, gpu::Format format, uint32_t textures,
                              uint32_t uniform_size) {
  gpu::PipelineDesc pd;
  pd.shader = shader;
  pd.vertex_entry = "vs_full";
  pd.fragment_entry = fragment;
  pd.color_format = format;
  pd.uniform_size = uniform_size;
  pd.textures = textures;
  pd.depth_write = false;
  return pd;
}

double halton(uint32_t i, uint32_t b) {
  double f = 1, r = 0;
  for (uint32_t n = i; n > 0; n /= b) {
    f /= b;
    r += f * double(n % b);
  }
  return r;
}

}  // namespace

std::array<float, 2> taa_jitter(uint32_t frame) {
  const uint32_t i = frame % 8 + 1;
  return {float(halton(i, 2) - 0.5), float(halton(i, 3) - 0.5)};
}

bool FrameRenderer::make_post_pipelines(gpu::Device& device, const gpu::ShaderBlob& post, std::string* error) {
  const uint32_t us = sizeof(PostUniforms);
  const auto hdr = gpu::Format::RGBA16Float, ldr = gpu::Format::RGBA8Unorm;
  gpu::PipelineDesc up = full_screen(&post, "fs_up", hdr, 1, us);
  up.blend_mode = gpu::Blend::Add;
  const gpu::PipelineHandle p[] = {
      device.create_pipeline(full_screen(&post, "fs_taa", hdr, 2, us)),
      device.create_pipeline(full_screen(&post, "fs_down_karis", hdr, 1, us)),
      device.create_pipeline(full_screen(&post, "fs_down", hdr, 1, us)),
      device.create_pipeline(up),
      device.create_pipeline(full_screen(&post, "fs_lum_first", hdr, 1, us)),
      device.create_pipeline(full_screen(&post, "fs_lum", hdr, 1, us)),
      device.create_pipeline(full_screen(&post, "fs_adapt", hdr, 2, us)),
      device.create_pipeline(full_screen(&post, "fs_composite", ldr, 3, us)),
      device.create_pipeline(full_screen(&post, "fs_fxaa", ldr, 1, us)),
  };
  for (const auto& h : p)
    if (!h.id) {
      if (error) *error = "후처리 파이프라인: " + device.last_error();
      return false;
    }
  taa_ = p[0];
  down_karis_ = p[1];
  down_ = p[2];
  up_ = p[3];
  lum_first_ = p[4];
  lum_pass_ = p[5];
  adapt_ = p[6];
  composite_ = p[7];
  fxaa_ = p[8];
  return true;
}

bool FrameRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader,
                               std::string* error) {
  if (name == "post") return make_post_pipelines(device, shader, error);
  if (name != "sky") {
    if (error) *error = "모르는 셰이더: " + name;
    return false;
  }
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.uniform_size = sizeof(SkyUniforms);
  pd.depth_write = false;
  const gpu::PipelineHandle h = device.create_pipeline(pd);
  if (!h.id) {
    if (error) *error = "하늘 파이프라인: " + device.last_error();
    return false;
  }
  sky_ = h;
  return true;
}

bool FrameRenderer::init(gpu::Device& device, std::string* error) {
  if (!set_shader(device, "sky", shaders::sky, error) || !make_post_pipelines(device, shaders::post, error)) return false;
  uniforms_ = device.create_buffer({uint64_t(kSlots) * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  // DFG LUT (x, y) → half RGBA
  const int n = 32;
  const std::vector<float> lut = gfx::build_dfg_lut(n, 256);
  std::vector<uint16_t> half(size_t(n) * n * 4);
  for (size_t i = 0; i < size_t(n) * n; ++i) {
    half[i * 4] = gpu::to_half(lut[i * 2]);
    half[i * 4 + 1] = gpu::to_half(lut[i * 2 + 1]);
    half[i * 4 + 2] = 0;
    half[i * 4 + 3] = gpu::to_half(1.0f);
  }
  dfg_ = device.create_texture({uint32_t(n), uint32_t(n), gpu::Format::RGBA16Float});
  env_ = device.create_texture({uint32_t(gfx::kEnvSize), uint32_t(gfx::kEnvHeight), gpu::Format::RGBA16Float});
  for (auto& e : expo_) e = device.create_texture({1, 1, gpu::Format::RGBA16Float});
  frame_block_ = device.create_buffer({sizeof(FrameLightBlock), gpu::BufferUsage::Uniform});
  no_shadow_ = device.create_texture({1, 1, gpu::Format::RGBA16Float});
  if (!frame_block_.id || !no_shadow_.id) {
    if (error) *error = "광원 자원: " + device.last_error();
    return false;
  }
  {
    const uint16_t zero[4] = {0, 0, 0, 0};
    device.write_texture(no_shadow_, gpu::as_bytes(std::span<const uint16_t>(zero)));
  }
  if (!uniforms_.id || !dfg_.id || !env_.id || !expo_[0].id || !expo_[1].id ||
      !device.write_texture(dfg_, gpu::as_bytes(std::span<const uint16_t>(half)))) {
    if (error) *error = "후처리 자원: " + device.last_error();
    return false;
  }
  // 노출 텍스처는 0 EV로 시작한다(자동 노출이 첫 프레임에 바로 맞춘다)
  const uint16_t zero[4] = {0, 0, 0, gpu::to_half(1.0f)};
  for (auto& e : expo_) device.write_texture(e, gpu::as_bytes(std::span<const uint16_t>(zero)));
  return true;
}

void FrameRenderer::release(gpu::Device& device) {
  auto drop = [&](gpu::TextureHandle& t) {
    if (t.id) device.destroy_texture(t);
    t = {};
  };
  drop(hdr_);
  drop(depth_);
  drop(ldr_.tex);
  for (auto& h : history_) drop(h.tex);
  for (auto& b : bloom_) drop(b.tex);
  for (auto& l : lum_) drop(l.tex);
  bloom_.clear();
  lum_.clear();
  width_ = height_ = 0;
  bloom_levels_ = -1;
  history_targets_ = false;
}

void FrameRenderer::shutdown(gpu::Device& device) {
  release(device);
  for (auto& e : expo_)
    if (e.id) device.destroy_texture(e);
  expo_ = {};
  if (env_.id) device.destroy_texture(env_);
  if (dfg_.id) device.destroy_texture(dfg_);
  env_ = dfg_ = {};
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  uniforms_ = {};
  if (frame_block_.id) device.destroy_buffer(frame_block_);
  if (no_shadow_.id) device.destroy_texture(no_shadow_);
  frame_block_ = {};
  no_shadow_ = {};
  env_baked_ = false;
}

bool FrameRenderer::ensure(gpu::Device& device, uint32_t w, uint32_t h, int bloom_levels, bool taa) {
  if (w != width_ || h != height_) {
    release(device);
    hdr_ = device.create_texture({w, h, gpu::Format::RGBA16Float});
    depth_ = device.create_texture({w, h, gpu::Format::Depth32Float});
    ldr_ = {device.create_texture({w, h, gpu::Format::RGBA8Unorm}), w, h};
    for (int s = kLumSize; s >= 1; s >>= 1)
      lum_.push_back({device.create_texture({uint32_t(s), uint32_t(s), gpu::Format::RGBA16Float}), uint32_t(s), uint32_t(s)});
    width_ = w;
    height_ = h;
    history_valid_ = false;
    if (!hdr_.id || !depth_.id || !ldr_.tex.id) return false;
  }
  if (bloom_levels != bloom_levels_) {
    for (auto& b : bloom_)
      if (b.tex.id) device.destroy_texture(b.tex);
    bloom_.clear();
    uint32_t bw = w, bh = h;
    for (int i = 0; i < bloom_levels && std::min(bw, bh) > 8; ++i) {
      bw = std::max(1u, bw >> 1);
      bh = std::max(1u, bh >> 1);
      bloom_.push_back({device.create_texture({bw, bh, gpu::Format::RGBA16Float}), bw, bh});
    }
    bloom_levels_ = bloom_levels;
  }
  if (taa && !history_targets_) {
    for (auto& t : history_) t = {device.create_texture({w, h, gpu::Format::RGBA16Float}), w, h};
    history_targets_ = true;
    history_valid_ = false;
  }
  return true;
}

void FrameRenderer::bake_env(gpu::Device& device, const gfx::RenderSettings& s, double uniform_sky) {
  gfx::SkyParams p;
  p.sun_dir = gfx::sun_direction(s.sun_elevation, s.sun_azimuth);
  if (uniform_sky >= 0) {
    p.zenith = p.horizon = p.ground = {uniform_sky, uniform_sky, uniform_sky};
    p.halo = {0, 0, 0};
  }
  if (env_baked_ && p == sky_params_) return;
  const gfx::EnvBake bake = uniform_sky >= 0 ? gfx::bake_uniform_environment(uniform_sky) : gfx::bake_environment(p);
  if (device.write_texture(env_, gpu::as_bytes(std::span<const uint16_t>(bake.half)))) {
    sky_params_ = p;
    env_baked_ = true;
    info_.env_bake_ms = bake.ms;
    ++info_.env_bakes;
  }
}

SceneLighting FrameRenderer::lighting(const gfx::RenderSettings& s) const {
  SceneLighting l;
  if (s.path == gfx::RenderPath::Pbr) {
    const gfx::V3 d = gfx::sun_direction(s.sun_elevation, s.sun_azimuth);
    l.sun_dir = {float(d[0]), float(d[1]), float(d[2]), kCitySun.w};
    const float k = float(s.sun_intensity);
    l.sun_color = {1.0f * k, 0.96f * k, 0.9f * k, float(s.env_intensity)};
  }
  l.env = env_;
  l.dfg = dfg_;
  l.shadow = no_shadow_;
  l.frame = frame_block_;
  return l;
}

void FrameRenderer::fill_lights(const FrameInput& in, bool pbr) {
  block_ = FrameLightBlock{};
  info_.lights = info_.lights_total = 0;
  if (!pbr) return;
  // 하늘 광원: 처음 것만 (색 × 세기를 환경광에 곱한다)
  for (const gfx::Light& l : in.lights)
    if (l.type == gfx::LightType::Sky) {
      for (int i = 0; i < 3; ++i) block_.sky[i] = float(l.color[size_t(i)] * l.candela);
      break;
    }
  const std::array<double, 3> eye{in.camera.eye.x, in.camera.eye.y, in.camera.eye.z};
  const std::vector<size_t> pick = gfx::select_lights(in.lights, eye);
  for (size_t i = 0; i < pick.size(); ++i) block_.lights[i] = gfx::pack_light(in.lights[pick[i]], eye);
  block_.info[0] = float(pick.size());
  info_.lights = int(pick.size());
  info_.lights_total = int(std::count_if(in.lights.begin(), in.lights.end(),
                                         [](const gfx::Light& l) { return l.type != gfx::LightType::Sky; }));
}

void FrameRenderer::render(gpu::Device& device, CityRenderer& city, const FrameInput& in) {
  const gfx::RenderSettings s = gfx::effective(in.look, in.quality);
  const bool pbr = s.path == gfx::RenderPath::Pbr;
  const double scale = std::clamp(in.quality.resolution_scale, 0.25, 2.0);
  const uint32_t w = std::max(1u, uint32_t(std::lround(double(in.view.width) * scale)));
  const uint32_t h = std::max(1u, uint32_t(std::lround(double(in.view.height) * scale)));
  const bool taa = s.taa && !in.camera.ortho;
  const int levels = pbr && (s.bloom > 0 || s.view == 2) ? std::clamp(in.quality.bloom_levels, 0, 8) : 0;
  if (!ensure(device, w, h, levels, taa)) return;
  if (pbr) bake_env(device, s, in.uniform_sky);
  info_.width = w;
  info_.height = h;
  info_.bloom_levels = int(bloom_.size());
  info_.taa = taa;
  info_.pbr = pbr;

  // 카메라: 내부 타깃 전체가 뷰다. TAA면 화소 아래로 흔든다.
  Camera cam = in.camera;
  cam.view_aspect = float(w) / float(h);
  cam.ndc_sx = cam.ndc_sy = 1;
  cam.ndc_tx = cam.ndc_ty = 0;
  const float aspect = cam.view_aspect;
  const Mat4 view_proj = cam.view_proj(aspect);  // 흔들림 뺀 것
  std::array<float, 2> jitter{0, 0};
  if (taa) {
    jitter = taa_jitter(taa_frame_++);
    cam.ndc_tx = 2.0f * jitter[0] / float(w);
    cam.ndc_ty = 2.0f * jitter[1] / float(h);
  } else {
    history_valid_ = false;
  }
  const Mat4 inv_view_proj = inverse(view_proj);

  // 유니폼 칸들을 먼저 채우고 한 번에 올린다
  std::vector<uint8_t> staging(size_t(kSlots) * gpu::kUniformAlign, 0);
  uint32_t next_slot = 0;
  auto slot = [&](const auto& block) {
    const uint32_t off = next_slot * gpu::kUniformAlign;
    if (next_slot < kSlots) {
      std::memcpy(staging.data() + off, &block, sizeof(block));
      ++next_slot;
    }
    return off;
  };
  auto rect_full = [](uint32_t rw, uint32_t rh) { return Vec4{0, 0, float(rw), float(rh)}; };

  // 1. 하늘
  const SceneLighting light = lighting(s);
  fill_lights(in, pbr);
  if (pbr) device.write_buffer(frame_block_, 0, gpu::as_bytes(block_));
  uint32_t sky_slot = 0;
  if (pbr) {
    SkyUniforms su{};
    su.inv_view_proj = inv_view_proj;
    su.sun_dir = v4(sky_params_.sun_dir, s.env_intensity);
    su.zenith = v4(sky_params_.zenith, sky_params_.halo_power);
    su.horizon = v4(sky_params_.horizon, sky_params_.horizon_sharpness);
    su.ground = v4(sky_params_.ground, 0);
    su.halo = v4(sky_params_.halo, 0);
    su.rect = rect_full(w, h);
    sky_slot = slot(su);
  }

  // TAA
  uint32_t taa_slot = 0;
  const DVec3 eye = in.camera.eye;
  if (taa) {
    PostUniforms pu;
    pu.inv_view_proj = inv_view_proj;
    const DVec3 move = eye - prev_eye_;
    pu.prev_view_proj = prev_view_proj_ * Mat4::translation(to_float(move));
    pu.texel = {1.0f / float(w), 1.0f / float(h), cam.ndc_tx, cam.ndc_ty};
    pu.a = {float(s.taa_feedback), 1.0f, history_valid_ ? 0.0f : 1.0f, 0};
    pu.rect = rect_full(w, h);
    taa_slot = slot(pu);
  }

  // 블룸
  std::vector<uint32_t> down_slots, up_slots;
  {
    uint32_t sw = w, sh = h;
    for (const Target& b : bloom_) {
      PostUniforms pu;
      pu.texel = {1.0f / float(sw), 1.0f / float(sh), 0, 0};
      pu.rect = rect_full(b.w, b.h);
      down_slots.push_back(slot(pu));
      sw = b.w;
      sh = b.h;
    }
    for (size_t i = bloom_.size(); i-- > 1;) {
      PostUniforms pu;
      pu.texel = {1.0f / float(bloom_[i].w), 1.0f / float(bloom_[i].h), 0, 0};
      pu.a = {float(0.5 + s.bloom_radius), 0, 0, 0};
      pu.rect = rect_full(bloom_[i - 1].w, bloom_[i - 1].h);
      up_slots.push_back(slot(pu));
    }
  }

  // 자동 노출
  const bool auto_exposure = pbr && s.auto_exposure;
  std::vector<uint32_t> lum_slots;
  uint32_t adapt_slot = 0;
  if (auto_exposure) {
    for (const Target& l : lum_) {
      PostUniforms pu;
      pu.rect = rect_full(l.w, l.h);
      lum_slots.push_back(slot(pu));
    }
    PostUniforms pu;
    pu.a = {std::clamp(in.dt, 0.0f, 0.25f), float(s.auto_key), float(s.auto_min_ev), float(s.auto_max_ev)};
    pu.b = {float(s.adapt_up), float(s.adapt_down), expo_valid_ ? 0.0f : 1.0f, 0};
    pu.rect = {0, 0, 1, 1};
    adapt_slot = slot(pu);
  }

  // 합치기·FXAA: 출력 자리
  const Vec4 out_rect{float(in.view.x), float(in.view.y), float(in.view.width), float(in.view.height)};
  const bool fxaa = s.fxaa;
  uint32_t composite_slot = 0, fxaa_slot = 0;
  {
    PostUniforms pu;
    pu.texel = {1.0f / float(w), 1.0f / float(h), 0, 0};
    pu.a = {bloom_.empty() ? 0.0f : float(s.bloom), float(s.exposure_ev), auto_exposure ? 1.0f : 0.0f, float(int(s.tonemap))};
    pu.b = {float(s.view), fxaa ? 1.0f : 0.0f, pbr ? 0.0f : 1.0f, 0};
    pu.rect = fxaa ? rect_full(w, h) : out_rect;
    composite_slot = slot(pu);
    if (fxaa) {
      PostUniforms fu;
      fu.texel = {1.0f / float(w), 1.0f / float(h), 0, 0};
      fu.rect = out_rect;
      fxaa_slot = slot(fu);
    }
  }
  device.write_buffer(uniforms_, 0, std::span<const uint8_t>(staging.data(), size_t(next_slot) * gpu::kUniformAlign));

  auto full = [&](gpu::TextureHandle target, gpu::PipelineHandle p, uint32_t off, gpu::TextureHandle t1,
                  gpu::TextureHandle t3, gpu::TextureHandle t4, const char* label, bool load = false,
                  const gpu::Rect* clip = nullptr, const float* clear = nullptr) {
    gpu::Draw d;
    d.pipeline = p;
    d.count = 3;
    d.uniforms = uniforms_;
    d.uniform_offset = off;
    d.texture = t1;
    d.more[0] = t3;
    d.more[1] = t4;
    if (clip) {
      d.clip = true;
      d.clip_rect = *clip;
    }
    gpu::PassDesc pass;
    pass.color = target;
    pass.load = load;
    pass.label = label;
    if (clear)
      for (int i = 0; i < 4; ++i) pass.clear[i] = clear[i];
    device.render(pass, std::span<const gpu::Draw>(&d, 1));
  };

  // 1. 하늘 (classic은 예전 하늘색으로 지운다)
  if (pbr) {
    full(hdr_, sky_, sky_slot, {}, {}, {}, "prism.render/sky");
  } else {
    gpu::PassDesc pass;
    pass.color = hdr_;
    pass.label = "prism.render/sky";
    for (int i = 0; i < 3; ++i) pass.clear[i] = kSkyClear[i];
    pass.clear[3] = kSkyDistance;
    device.render(pass, {});
  }
  // 2. 도시
  CityDrawOptions co;
  co.mode = in.mode;
  co.city = in.city;
  co.target = pbr ? DrawTarget::HdrPbr : DrawTarget::HdrClassic;
  co.light = light;
  co.load = true;
  city.draw(device, hdr_, depth_, w, h, cam, co);
  // 3. 노드
  if (in.extra) {
    const std::vector<gpu::Draw> nodes = in.extra(cam, aspect, co.target, light);
    if (!nodes.empty()) {
      gpu::PassDesc pass;
      pass.color = hdr_;
      pass.depth = depth_;
      pass.load = true;
      pass.load_depth = true;
      pass.label = "prism.editor/nodes";
      device.render(pass, nodes);
    }
  }
  // 4. TAA
  gpu::TextureHandle scene = hdr_;
  if (taa) {
    const int next = 1 - history_ping_;
    full(history_[next].tex, taa_, taa_slot, hdr_, history_[history_ping_].tex, {}, "prism.post/taa");
    history_ping_ = next;
    history_valid_ = true;
    scene = history_[next].tex;
  }
  prev_view_proj_ = view_proj;
  prev_eye_ = eye;
  // 5. 블룸
  if (!bloom_.empty()) {
    gpu::TextureHandle src = scene;
    for (size_t i = 0; i < bloom_.size(); ++i) {
      full(bloom_[i].tex, i == 0 ? down_karis_ : down_, down_slots[i], src, {}, {}, "prism.post/bloom");
      src = bloom_[i].tex;
    }
    size_t k = 0;
    for (size_t i = bloom_.size(); i-- > 1; ++k)
      full(bloom_[i - 1].tex, up_, up_slots[k], bloom_[i].tex, {}, {}, "prism.post/bloom", true);
  }
  // 6. 자동 노출
  if (auto_exposure) {
    gpu::TextureHandle src = scene;
    for (size_t i = 0; i < lum_.size(); ++i) {
      full(lum_[i].tex, i == 0 ? lum_first_ : lum_pass_, lum_slots[i], src, {}, {}, "prism.post/exposure");
      src = lum_[i].tex;
    }
    const int next = 1 - expo_ping_;
    full(expo_[size_t(next)], adapt_, adapt_slot, lum_.back().tex, expo_[size_t(expo_ping_)], {}, "prism.post/exposure");
    expo_ping_ = next;
    expo_valid_ = true;
  } else {
    expo_valid_ = false;
  }
  // 7·8. 합치기 → (FXAA) → 화면 그림의 뷰 자리
  const gpu::TextureHandle bloom0 = bloom_.empty() ? scene : bloom_[0].tex;
  const gpu::TextureHandle expo = expo_[size_t(expo_ping_)];
  const float* clear = kSkyClear;
  if (fxaa) {
    full(ldr_.tex, composite_, composite_slot, scene, bloom0, expo, "prism.post/composite");
    full(in.output, fxaa_, fxaa_slot, ldr_.tex, {}, {}, "prism.post/fxaa", !in.clear_output, &in.view, clear);
  } else {
    full(in.output, composite_, composite_slot, scene, bloom0, expo, "prism.post/composite", !in.clear_output, &in.view,
         clear);
  }
}

}  // namespace prism::scene
