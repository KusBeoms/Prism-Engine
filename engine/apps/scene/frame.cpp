#include "frame.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>

#include "prism/gfx/brdf.hpp"
#include "prism/gfx/local_shadows.hpp"
#include "prism/gfx/shadows.hpp"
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
  Vec4 grade{1, 1, 0, 0};  // 채도, 대비, 색온도, 비네트
  Vec4 tint{1, 1, 1, 0};
};
static_assert(sizeof(PostUniforms) == 224 && sizeof(PostUniforms) <= gpu::kUniformAlign);

// shaders/raytrace.wgsl의 RtPass와 같은 배치 (C6)
struct RtPassUniforms {
  Mat4 inv_view_proj;
  Vec4 rect{0, 0, 1, 1};
  Vec4 sun_dir{0, 1, 0, 0};    // xyz 해 쪽, w 해 원반 반각(rad)
  Vec4 sun_color{0, 0, 0, 0};
  Vec4 env{1, 1, 1, 0};        // rgb 하늘 환경광 세기
  Vec4 params{0, 0, 0, 0};     // x 쌓은 표본 수, y 튕김 수(경로) 또는 큐브 면 크기(프로브), z 잡음 씨앗, w 여러 번 튕김
  Vec4 faces[18];
  Vec4 probes[8];
  Vec4 extra{0, 0, 0, 0};      // x 경로 추적 거울 튕김 수 (자연현상 4R), yz 눈 xz (256 m로 접음)
  Vec4 medium{0, 0, 0, 0};     // 카메라가 바다 밑이면 rgb 깊은 물 색, w 보이는 깊이
};
static_assert(sizeof(RtPassUniforms) == 592);
constexpr uint32_t kRtSlot = 3 * gpu::kUniformAlign;  // RtPass 칸 하나 (768바이트)
// 칸: 0 경로 추적, 2 프로브, 3~8 픽셀 GI (G-버퍼·표본·시간·필터 셋)
constexpr uint32_t kRtSlots = 14;  // 0 경로 추적, 2 프로브, 3~8 픽셀 GI, 9~13 경로 추적 거르기 (간격 1·2·4·8·16)

// shaders/sky.wgsl의 Sky와 같은 배치
struct SkyUniforms {
  Mat4 inv_view_proj;
  Vec4 sun_dir, zenith, horizon, ground, halo, rect;
  Vec4 mode, disc, cloud, cloud2, cloud_sun, cloud_amb;
};
static_assert(sizeof(SkyUniforms) == 256 && sizeof(SkyUniforms) <= gpu::kUniformAlign);

// shaders/fog.wgsl의 Fog와 같은 배치
struct FogUniforms {
  Mat4 inv_view_proj;
  Vec4 rect, sun_dir, sun_color, ambient, albedo, dens, aerial, atmo_e;
  Vec4 vol, vol2, vol3;  // 볼륨 안개 (자연현상 4단계): fog.wgsl 머리말
};
static_assert(sizeof(FogUniforms) == 240 && sizeof(FogUniforms) <= gpu::kUniformAlign);

constexpr double kSunRadius = 0.00465;  // 해 원반 반지름 0.2665도 (rad)
constexpr double kSunDiscGain = 30;     // 해 원반 휘도 = 대기를 지난 해빛 × 이것
// shaders/shadow.wgsl의 Uniforms와 같은 배치
struct ShadowUniforms {
  Mat4 clip;
  Vec4 params{0, 0, 0, 0};
  Vec4 cutout{1, 1, 0, 0};  // xy 그림 되풀이, z 알파 문턱, w 반투명 불투명도 (0이면 유리)
  Vec4 tint{1, 1, 1, 0};    // 유리 색 × 투과
};

constexpr int kMaxGlassCopies = 16;         // 반투명과 섞인 굴절 유리가 뒤 장면을 다시 복사하는 횟수
constexpr double kRainCoverExtent = 128;    // 비 가림 지도 한 변 (m)
constexpr float kFogSkyDistance = 20000;    // 안개에서 하늘 화소를 이만큼 먼 것으로 친다 (m)

std::vector<uint16_t> to_half_rgba(const std::vector<float>& rgb, size_t n) {
  std::vector<uint16_t> h(n * 4);
  for (size_t i = 0; i < n; ++i) {
    for (size_t c = 0; c < 3; ++c) h[i * 4 + c] = gpu::to_half(std::min(rgb[i * 3 + c], 65000.0f));
    h[i * 4 + 3] = gpu::to_half(1.0f);
  }
  return h;
}

std::string key_of(std::initializer_list<double> v) {
  std::string k;
  char buf[32];
  for (double x : v) {
    std::snprintf(buf, sizeof(buf), "%.6g,", x);
    k += buf;
  }
  return k;
}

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
      device.create_pipeline(full_screen(&post, "fs_composite", ldr, 4, us)),
      device.create_pipeline(full_screen(&post, "fs_fxaa", ldr, 1, us)),
      device.create_pipeline(full_screen(&post, "fs_copy", hdr, 1, us)),
      device.create_pipeline(full_screen(&post, "fs_lens_wet", hdr, 2, us)),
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
  copy_ = p[9];
  lens_wet_p_ = p[10];
  return true;
}

bool FrameRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader,
                               std::string* error) {
  if (name == "post") return make_post_pipelines(device, shader, error);
  if (name == "fog") {
    // 장면, 하늘 LUT, 해 그림자 아틀라스, 구름 그림자 지도 + 프레임 유니폼 (볼륨 안개의 그림자 단계·광원)
    gpu::PipelineDesc pd = full_screen(&shader, "fs_fog", gpu::Format::RGBA16Float, 4, sizeof(FogUniforms));
    pd.frame_uniform_size = sizeof(FrameLightBlock);
    const gpu::PipelineHandle h = device.create_pipeline(pd);
    if (!h.id) {
      if (error) *error = "안개 파이프라인: " + device.last_error();
      return false;
    }
    fog_ = h;
    return true;
  }
  if (name == "particles" || name == "smoke_shadow") return particles_.set_shader(device, name, shader, error);
  if (name == "clouds" || name == "clouds_noise") return clouds_.set_shader(device, name, shader, error);
  if (name == "lightning") return lightning_.set_shader(device, shader, error);
  if (name == "precip") return precip_.set_shader(device, shader, error);
  if (name == "water" || name == "ocean_fft" || name == "ripples") return water_.set_shader(device, name, shader, error);
  if (name == "night_sky" || name == "stars") return night_.set_shader(device, name, shader, error);
  if (name == "snow_tracks") return make_snow_pipeline(device, shader, error);
  if (name == "fx") return fx_.set_shader(device, shader, error);
  if (name == "outline") return outline_.set_shader(device, shader, error);
  if (name == "raytrace") {
    // 레이트레이싱 패스 셋 (C6): 셋 다 만들어져야 바꾼다
    auto rt_pipe = [&](const char* fs) {
      gpu::PipelineDesc pd = full_screen(&shader, fs, gpu::Format::RGBA16Float, 7, sizeof(RtPassUniforms));
      pd.frame_uniform_size = sizeof(FrameLightBlock);
      pd.storage = true;
      return device.create_pipeline(pd);
    };
    const gpu::PipelineHandle a = rt_pipe("fs_probe"), b = rt_pipe("fs_path"), c = rt_pipe("fs_resolve");
    const gpu::PipelineHandle g0 = rt_pipe("fs_gi_gbuf"), g1 = rt_pipe("fs_gi_trace"), g2 = rt_pipe("fs_gi_temporal"),
                              g3 = rt_pipe("fs_gi_filter");
    std::array<gpu::PipelineHandle, 6> pt{rt_pipe("fs_pt_accum"), rt_pipe("fs_pt_moments"), rt_pipe("fs_pt_gbuf"),
                                          rt_pipe("fs_pt_albedo"), rt_pipe("fs_pt_variance"), rt_pipe("fs_pt_filter")};
    if (!a.id || !b.id || !c.id || !g0.id || !g1.id || !g2.id || !g3.id ||
        std::any_of(pt.begin(), pt.end(), [](gpu::PipelineHandle p) { return !p.id; })) {
      if (error) *error = "레이트레이싱 파이프라인: " + device.last_error();
      return false;
    }
    rt_probe_ = a;
    rt_path_ = b;
    rt_resolve_ = c;
    pt_pipes_ = pt;
    gi_gbuf_p_ = g0;
    gi_trace_p_ = g1;
    gi_temporal_p_ = g2;
    gi_filter_p_ = g3;
    return true;
  }
  if (name != "sky") {
    if (error) *error = "모르는 셰이더: " + name;
    return false;
  }
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.uniform_size = sizeof(SkyUniforms);
  pd.textures = 2;  // 하늘 보기 LUT, HDR 하늘 그림
  pd.depth_write = false;
  const gpu::PipelineHandle h = device.create_pipeline(pd);
  if (!h.id) {
    if (error) *error = "하늘 파이프라인: " + device.last_error();
    return false;
  }
  pd.depth_format = gpu::Format::Depth32Float;
  pd.depth_compare = gpu::CompareOp::Always;
  const gpu::PipelineHandle first = device.create_pipeline(pd);
  if (!first.id) {
    if (error) *error = "장면 패스의 하늘 파이프라인: " + device.last_error();
    return false;
  }
  sky_ = h;
  sky_scene_ = first;
  return true;
}

bool FrameRenderer::init(gpu::Device& device, std::string* error) {
  if (!set_shader(device, "sky", shaders::sky, error) || !set_shader(device, "fog", shaders::fog, error) ||
      !make_post_pipelines(device, shaders::post, error) || !particles_.init(device, error) ||
      !clouds_.init(device, error) || !precip_.init(device, error) || !lightning_.init(device, error) || !water_.init(device, error) ||
      !night_.init(device, error) || !fx_.init(device, error) || !outline_.init(device, error) ||
      !make_snow_pipeline(device, shaders::snow_tracks, error))
    return false;
  atmo_lut_ = device.create_texture({uint32_t(gfx::kSkyViewW), uint32_t(gfx::kSkyViewH), gpu::Format::RGBA16Float});
  if (!atmo_lut_.id) {
    if (error) *error = "하늘 LUT: " + device.last_error();
    return false;
  }
  {
    const std::vector<uint16_t> zero(size_t(gfx::kSkyViewW) * gfx::kSkyViewH * 4, 0);
    device.write_texture(atmo_lut_, gpu::as_bytes(std::span<const uint16_t>(zero)));
  }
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
  for (auto& e : lens_wet_) e = device.create_texture({1, 1, gpu::Format::RGBA16Float});
  frame_block_ = device.create_buffer({sizeof(FrameLightBlock), gpu::BufferUsage::Uniform});
  planar_frame_ = device.create_buffer({sizeof(FrameLightBlock), gpu::BufferUsage::Uniform});
  no_shadow_ = device.create_texture({1, 1, gpu::Format::RGBA16Float});
  if (!frame_block_.id || !planar_frame_.id || !no_shadow_.id) {
    if (error) *error = "광원 자원: " + device.last_error();
    return false;
  }
  {
    const uint16_t zero[4] = {0, 0, 0, 0};
    device.write_texture(no_shadow_, gpu::as_bytes(std::span<const uint16_t>(zero)));
  }
  for (uint32_t stride : {36u, 44u}) {
    gpu::PipelineDesc pd;
    pd.shader = &shaders::shadow;
    pd.color_format = gpu::Format::RGBA16Float;
    pd.vertex.stride = stride;
    pd.vertex.attribute_count = 1;
    pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x3, 0};
    pd.cull = gpu::CullMode::None;  // 얇은 판도 양쪽으로 드리운다
    pd.depth_format = gpu::Format::Depth32Float;
    pd.depth_compare = gpu::CompareOp::Greater;
    pd.uniform_size = sizeof(ShadowUniforms);
    (stride == 36 ? shadow_city_ : shadow_node_) = device.create_pipeline(pd);
    if (stride == 44) {
      pd.vertex_entry = "vs_instanced";
      pd.instance = instance_layout();
      shadow_inst_ = device.create_pipeline(pd);
    }
  }
  {
    gpu::PipelineDesc pd;
    pd.shader = &shaders::shadow;
    pd.vertex_entry = "vs_cutout";
    pd.fragment_entry = "fs_cutout";
    pd.color_format = gpu::Format::RGBA16Float;
    pd.vertex.stride = 44;
    pd.vertex.attribute_count = 2;
    pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x3, 0};
    pd.vertex.attributes[1] = {1, gpu::VertexFormat::Float32x2, 36};
    pd.cull = gpu::CullMode::None;
    pd.depth_format = gpu::Format::Depth32Float;
    pd.depth_compare = gpu::CompareOp::Greater;
    pd.uniform_size = sizeof(ShadowUniforms);
    pd.texture = true;
    pd.repeat = true;
    shadow_cutout_ = device.create_pipeline(pd);
    // 색유리: 불투명한 것보다 빛에 가까운 곳에만, 깊이와 색을 b·a 칸에 쓴다
    pd.fragment_entry = "fs_glass";
    pd.depth_compare = gpu::CompareOp::GreaterEqual;
    pd.depth_write = false;
    pd.write_mask = 4 | 8;
    shadow_glass_ = device.create_pipeline(pd);
  }
  if (!shadow_city_.id || !shadow_node_.id || !shadow_inst_.id || !shadow_cutout_.id || !shadow_glass_.id) {
    if (error) *error = "그림자 파이프라인: " + device.last_error();
    return false;
  }
  // 레이트레이싱 (C6): 빈 BVH로 시작한다 (PBR 파이프라인은 늘 binding 9~11을 읽는다)
  rt_.pack({});
  for (uint32_t i = 0; i < gpu::kStorageBuffers; ++i) {
    const std::vector<float>& src = i == 0 ? rt_.nodes() : i == 1 ? rt_.tris() : rt_.top();
    rt_cap_[i] = std::max<uint64_t>(src.size() * sizeof(float), 256);
    rt_buf_[i] = device.create_buffer({rt_cap_[i], gpu::BufferUsage::Storage}, gpu::as_bytes(std::span<const float>(src)));
  }
  rt_uploaded_ = rt_.geometry_version();
  rt_uniforms_ = device.create_buffer({uint64_t(kRtSlot) * kRtSlots, gpu::BufferUsage::Uniform});
  if (!rt_buf_[0].id || !rt_buf_[1].id || !rt_buf_[2].id || !rt_uniforms_.id ||
      !set_shader(device, "raytrace", shaders::raytrace, error)) {
    if (error) *error = "레이트레이싱 자원: " + device.last_error();
    return false;
  }
  if (!uniforms_.id || !dfg_.id || !env_.id || !expo_[0].id || !expo_[1].id || !lens_wet_[0].id || !lens_wet_[1].id ||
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
  drop(fog_tex_);
  drop(cloud_tex_);
  drop(prev_scene_);
  drop(glass_tex_);
  prev_scene_valid_ = hdr_kept_ = false;
  drop(planar_tex_);
  drop(planar_depth_);
  planar_w_ = planar_h_ = 0;
  drop(ldr_.tex);
  for (auto& h : history_) drop(h.tex);
  for (Target* p : pt_targets()) {
    drop(p->tex);
    p->w = p->h = 0;
  }
  pt_key_.clear();
  for (Target* t : {&gi_gbuf_[0], &gi_gbuf_[1], &gi_raw_, &gi_hist_[0], &gi_hist_[1], &gi_filt_[0], &gi_filt_[1]}) {
    drop(t->tex);
    t->w = t->h = 0;
  }
  gi_valid_ = false;
  for (auto& b : bloom_) drop(b.tex);
  for (auto& l : lum_) drop(l.tex);
  bloom_.clear();
  lum_.clear();
  width_ = height_ = 0;
  bloom_levels_ = -1;
  history_targets_ = false;
}

void FrameRenderer::shutdown(gpu::Device& device) {
  particles_.shutdown(device);
  clouds_.shutdown(device);
  precip_.shutdown(device);
  lightning_.shutdown(device);
  water_.shutdown(device);
  night_.shutdown(device);
  fx_.shutdown(device);
  outline_.shutdown(device);
  release(device);
  release_probes(device);
  for (auto& e : expo_)
    if (e.id) device.destroy_texture(e);
  expo_ = {};
  for (auto& e : lens_wet_)
    if (e.id) device.destroy_texture(e);
  lens_wet_ = {};
  lens_wet_valid_ = false;
  if (env_.id) device.destroy_texture(env_);
  if (dfg_.id) device.destroy_texture(dfg_);
  if (atmo_lut_.id) device.destroy_texture(atmo_lut_);
  if (sky_tex_.id) device.destroy_texture(sky_tex_);
  atmo_lut_ = sky_tex_ = {};
  sky_src_.reset();
  sky_bake_ = {};
  atmo_key_.clear();
  env_key_.clear();
  env_ = dfg_ = {};
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  uniforms_ = {};
  if (frame_block_.id) device.destroy_buffer(frame_block_);
  if (planar_frame_.id) device.destroy_buffer(planar_frame_);
  planar_frame_ = {};
  rt_accel_.release(device);
  for (gpu::BufferHandle& b : rt_buf_) {
    if (b.id) device.destroy_buffer(b);
    b = {};
  }
  if (rt_uniforms_.id) device.destroy_buffer(rt_uniforms_);
  rt_uniforms_ = {};
  if (no_shadow_.id) device.destroy_texture(no_shadow_);
  if (rt_atlas_tex_.id) device.destroy_texture(rt_atlas_tex_);
  rt_atlas_tex_ = {};
  rt_atlas_version_ = 0;
  if (shadow_atlas_.id) device.destroy_texture(shadow_atlas_);
  if (shadow_depth_.id) device.destroy_texture(shadow_depth_);
  if (shadow_uniforms_.id) device.destroy_buffer(shadow_uniforms_);
  shadow_atlas_ = shadow_depth_ = {};
  shadow_uniforms_ = {};
  shadow_w_ = shadow_h_ = shadow_capacity_ = 0;
  release_top_map(device, rain_);
  if (snow_vertices_.id) device.destroy_buffer(snow_vertices_);
  snow_vertices_ = {};
  release_top_map(device, part_map_);
  shadow_active_ = false;
  frame_block_ = {};
  no_shadow_ = {};
  env_baked_ = false;
}

bool FrameRenderer::ensure(gpu::Device& device, uint32_t w, uint32_t h, int bloom_levels, bool taa) {
  if (w != width_ || h != height_) {
    release(device);
    hdr_ = device.create_texture({w, h, gpu::Format::RGBA16Float});
    depth_ = device.create_texture({w, h, gpu::Format::Depth32Float});
    fog_tex_ = device.create_texture({w, h, gpu::Format::RGBA16Float});
    cloud_tex_ = device.create_texture({w, h, gpu::Format::RGBA16Float});
    prev_scene_ = device.create_texture({w, h, gpu::Format::RGBA16Float});
    ldr_ = {device.create_texture({w, h, gpu::Format::RGBA8Unorm}), w, h};
    for (int s = kLumSize; s >= 1; s >>= 1)
      lum_.push_back({device.create_texture({uint32_t(s), uint32_t(s), gpu::Format::RGBA16Float}), uint32_t(s), uint32_t(s)});
    width_ = w;
    height_ = h;
    history_valid_ = false;
    if (!hdr_.id || !depth_.id || !ldr_.tex.id || !fog_tex_.id || !cloud_tex_.id || !prev_scene_.id) return false;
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

void FrameRenderer::upload_sky_image(gpu::Device& device, const std::shared_ptr<const gfx::SkyImage>& img) {
  if (img == sky_src_) return;
  sky_src_ = img;
  if (sky_tex_.id) device.destroy_texture(sky_tex_);
  sky_tex_ = {};
  sky_bake_ = {};
  env_key_.clear();
  if (!img || img->width <= 0 || img->height <= 0) return;
  const gfx::SkyImage gpu_img = gfx::downsample_equirect(*img, 4096);
  sky_tex_ = device.create_texture({uint32_t(gpu_img.width), uint32_t(gpu_img.height), gpu::Format::RGBA16Float});
  const std::vector<uint16_t> half = to_half_rgba(gpu_img.rgb, size_t(gpu_img.width) * size_t(gpu_img.height));
  if (!sky_tex_.id || !device.write_texture(sky_tex_, gpu::as_bytes(std::span<const uint16_t>(half)))) {
    if (sky_tex_.id) device.destroy_texture(sky_tex_);
    sky_tex_ = {};
    return;
  }
  sky_bake_ = gfx::downsample_equirect(gpu_img, 256);
}

void FrameRenderer::bake_env(gpu::Device& device, const gfx::RenderSettings& s, double uniform_sky, bool thick_clouds) {
  gfx::DirectLight dl = gfx::direct_light(s.sun_elevation, s.sun_azimuth);
  // 달빛 (자연현상 8단계): 시간대가 진짜 달 자리를 주면 그쪽에서, 위상(비치는 몫)과 달 높이만큼
  auto moon_scale = [&s]() {
    const double illum = (1 - std::cos(s.moon_phase * 2 * gfx::kPiD)) / 2;
    const double up = std::clamp((s.moon_elevation + 2) / 6, 0.0, 1.0);
    return (0.08 + 0.92 * illum) * up * up * (3 - 2 * up);
  };
  if (dl.moon && s.moon_real) {
    dl.dir = gfx::sun_direction(std::max(s.moon_elevation, 1.0), s.moon_azimuth);
    const double k = moon_scale();
    for (double& c : dl.color) c *= k;
  }
  light_is_moon_ = dl.moon;
  light_dir_ = dl.dir;
  direct_ = {dl.color[0] * s.sun_intensity, dl.color[1] * s.sun_intensity, dl.color[2] * s.sun_intensity};
  int mode = std::clamp(s.sky_mode, 0, 2);
  if (mode == 2 && !sky_tex_.id) mode = 0;  // 그림이 없으면 간단 하늘
  if (uniform_sky >= 0) mode = 0;
  sky_mode_ = mode;
  // 구름이 해를 가린다 (직사광만; 환경광은 그대로)
  cloud_dim_ = s.clouds ? 1 - 0.6 * std::clamp(s.cloud_cover, 0.0, 1.0) * std::clamp(s.cloud_density, 0.0, 1.0) : 1;

  std::string key;
  gfx::RadianceFn radiance;
  gfx::SkyParams p = gfx::sky_for_sun(s.sun_elevation, s.sun_azimuth);
  if (dl.moon && s.moon_real) {  // 달무리도 진짜 달 둘레에, 위상만큼
    p.sun_dir = dl.dir;
    const double k = moon_scale();
    for (double& c : p.halo) c *= k;
  }
  if (mode == 1) {
    gfx::PhysicalLight pl = gfx::physical_light(s.sun_elevation, s.sun_azimuth, s.sun_intensity);
    if (pl.moon && s.moon_real) {
      pl.dir = gfx::sun_direction(std::max(s.moon_elevation, 1.0), s.moon_azimuth);
      const double k = moon_scale();
      for (double& c : pl.E) c *= k;
    }
    light_is_moon_ = pl.moon;
    const gfx::AtmoParams ap{s.atmo_rayleigh, s.atmo_mie, 0.2};
    const std::string ak = key_of({pl.dir[0], pl.dir[1], pl.dir[2], pl.E[0], pl.E[1], pl.E[2], ap.rayleigh, ap.mie});
    if (ak != atmo_key_ || atmo_.lut.empty()) {
      const auto t0 = std::chrono::steady_clock::now();
      atmo_ = gfx::build_atmosphere(pl.dir, pl.E, ap);
      info_.atmo_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      ++info_.atmo_builds;
      const std::vector<uint16_t> half = to_half_rgba(atmo_.lut, size_t(gfx::kSkyViewW) * gfx::kSkyViewH);
      device.write_texture(atmo_lut_, gpu::as_bytes(std::span<const uint16_t>(half)));
      atmo_key_ = ak;
    }
    light_dir_ = atmo_.sun;
    direct_ = atmo_.direct();
    ground_ = atmo_.radiance({0, -1, 0});
    key = "p" + ak;
    radiance = [this](gfx::V3 d) { return atmo_.radiance(d); };
  } else if (mode == 2) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "i%p,", static_cast<const void*>(sky_src_.get()));
    key = buf + key_of({s.sky_image_rotation, s.sky_image_intensity});
    const double rot = s.sky_image_rotation, k = s.sky_image_intensity;
    radiance = [this, rot, k](gfx::V3 d) {
      const gfx::V3 c = gfx::sample_equirect(sky_bake_, d, rot);
      return gfx::V3{c[0] * k, c[1] * k, c[2] * k};
    };
  } else {
    if (uniform_sky >= 0) {
      p.zenith = p.horizon = p.ground = {uniform_sky, uniform_sky, uniform_sky};
      p.halo = {0, 0, 0};
    }
    key = "s" + key_of({p.sun_dir[0], p.sun_dir[1], p.sun_dir[2], p.zenith[0], p.zenith[1], p.zenith[2], p.horizon[0],
                        p.horizon[1], p.horizon[2], p.ground[0], p.ground[1], p.ground[2], p.halo[0], p.halo[1],
                        p.halo[2], p.halo_power, p.horizon_sharpness, uniform_sky});
  }
  // 구름이 덮은 하늘: 보이는 하늘과 같은 식의 고른 구름을 섞어 굽는다. 날씨가 바뀌는 동안 프레임마다 굽지 않게 64단계로 끊는다
  const double haze = uniform_sky < 0 && s.clouds
                          ? std::round(gfx::cloud_haze_alpha(s.cloud_cover, s.cloud_density) * 64) / 64 : 0;
  if (haze > 0) key += "c" + key_of({haze, thick_clouds ? 1.0 : 0.0, direct_[0], direct_[1], direct_[2]});
  if (env_baked_ && key == env_key_) return;
  if (!radiance) radiance = [p](gfx::V3 d) { return gfx::sky_radiance(p, d); };
  if (haze > 0) {
    clear_sh_ = gfx::irradiance_sh(gfx::project_sh(radiance, 2048));
    gfx::CloudHaze h;
    h.alpha = haze;
    if (thick_clouds) {
      h.sun_gain = 0.06;
      h.amb_gain = 0.5;
    }
    h.sun = direct_;
    h.sun_dir = light_dir_;
    const double amb = 0.282095 / gfx::kPiD;
    h.amb = {clear_sh_[0] * amb, clear_sh_[1] * amb, clear_sh_[2] * amb};
    radiance = [h, clear = std::move(radiance)](gfx::V3 d) { return gfx::cloud_haze_over(h, d, clear(d)); };
  }
  const gfx::EnvBake bake = uniform_sky >= 0 ? gfx::bake_uniform_environment(uniform_sky)
                                            : gfx::bake_environment(radiance);
  if (device.write_texture(env_, gpu::as_bytes(std::span<const uint16_t>(bake.half)))) {
    sky_params_ = p;
    env_sh_ = bake.sh;
    if (haze <= 0) clear_sh_ = bake.sh;
    env_key_ = key;
    env_baked_ = true;
    info_.env_bake_ms = bake.ms;
    ++info_.env_bakes;
  }
}

std::vector<uint8_t> FrameRenderer::sky_uniform_bytes(const gfx::RenderSettings& s, const Mat4& inv_view_proj,
                                                      Vec4 rect, const DVec3& eye, bool sun_disc) const {
  SkyUniforms su{};
  su.inv_view_proj = inv_view_proj;
  su.sun_dir = v4(sky_params_.sun_dir, s.env_intensity);
  su.zenith = v4(sky_params_.zenith, sky_params_.halo_power);
  su.horizon = v4(sky_params_.horizon, sky_params_.horizon_sharpness);
  su.ground = v4(sky_params_.ground, 0);
  su.halo = v4(sky_params_.halo, 0);
  su.rect = rect;
  su.mode = {float(sky_mode_), float(s.sky_image_rotation / 360.0), float(s.sky_image_intensity), 0};
  if (sky_mode_ == 1) {
    su.sun_dir = v4(atmo_.sun, s.env_intensity);
    su.zenith = v4(atmo_.E, 0);
    su.ground = v4(ground_, 0);
  } else if (sky_mode_ == 2) {
    su.sun_dir = v4(light_dir_, s.env_intensity);
  }
  // 해 원반: 진짜 해 자리에 (직사광이 달로 넘어간 뒤에도 다 질 때까지). 그림 하늘에는 그림 속 해가 있다.
  // 프로브 굽기는 해 원반을 빼고 하늘만 본다 (해는 직사광으로 따로 들어온다)
  if (sun_disc && sky_mode_ != 2) {
    const double radius = kSunRadius * s.sun_size, el = s.sun_elevation * gfx::kPiD / 180;
    if (el > -radius) {
      const gfx::SkyDisc disc = gfx::sky_disc(el, radius, {s.atmo_rayleigh, s.atmo_mie, 0.2});
      // 지는 해는 맨눈으로 볼 만큼 어둡다: 휘도를 낮춰 원반의 붉은빛과 어두운 가장자리가 하얗게 날아가지 않게
      const double high = std::clamp(s.sun_elevation / 12, 0.0, 1.0);
      const double k = s.sun_intensity * kSunDiscGain * (0.12 + 0.88 * high * high);
      su.disc = v4({disc.transmittance[0] * k, disc.transmittance[1] * k, disc.transmittance[2] * k},
                   std::remainder(s.sun_azimuth, 360.0) * gfx::kPiD / 180);
      su.ground.w = float(disc.slope);
      su.halo.w = float(el);
      su.mode.w = float(radius);
    } else if (sky_mode_ == 1 && light_is_moon_ && !s.stars) {  // 밤하늘이 켜져 있으면 달은 그 패스가 위상과 함께 그린다
      su.disc = v4({direct_[0] * kSunDiscGain, direct_[1] * kSunDiscGain, direct_[2] * kSunDiscGain},
                   std::atan2(light_dir_[0], light_dir_[2]));
      su.halo.w = float(std::asin(std::clamp(light_dir_[1], -1.0, 1.0)));
      su.mode.w = float(kSunRadius * s.moon_size);
    }
  }
  if (s.clouds) {
    const double period = 256 * std::max(100.0, s.cloud_scale * 1000);
    su.cloud = {float(s.cloud_cover), float(s.cloud_height), float(s.cloud_density),
                float(1.0 / std::max(100.0, s.cloud_scale * 1000))};
    su.cloud2 = {float(std::fmod(eye.x + wind_off_[0], period)), float(std::fmod(eye.z + wind_off_[1], period)),
                 float(eye.y), 1};
    su.cloud_sun = v4(direct_, 0);
    const double amb = 0.282095 / gfx::kPiD;  // 조도 SH 0차 → 평균 휘도
    su.cloud_amb = v4({clear_sh_[0] * amb, clear_sh_[1] * amb, clear_sh_[2] * amb}, 0);
  }
  std::vector<uint8_t> out(sizeof su);
  std::memcpy(out.data(), &su, sizeof su);
  return out;
}

SceneLighting FrameRenderer::lighting(const gfx::RenderSettings& s) const {
  SceneLighting l;
  if (s.path == gfx::RenderPath::Pbr) {
    l.sun_dir = {float(light_dir_[0]), float(light_dir_[1]), float(light_dir_[2]), kCitySun.w};
    l.sun_color = {float(direct_[0] * cloud_dim_), float(direct_[1] * cloud_dim_), float(direct_[2] * cloud_dim_),
                   float(s.env_intensity)};
  }
  l.env = env_;
  l.dfg = dfg_;
  l.shadow = shadow_active_ && shadow_atlas_.id ? shadow_atlas_ : no_shadow_;
  l.frame = frame_block_;
  l.probes = probe_ready_ && probe_tex_.id ? probe_tex_ : no_shadow_;
  l.atlas = rt_atlas_tex_.id ? rt_atlas_tex_ : no_shadow_;
  l.prev_scene = l.planar = l.clouds = l.rain = no_shadow_;  // 반사 그림은 render()가 그 프레임에 묶는다
  for (uint32_t i = 0; i < gpu::kStorageBuffers; ++i) l.rt[i] = rt_buf_[i];
  l.accel = rt_accel_.handle();
  return l;
}

void FrameRenderer::write_wet_eye(FrameLightBlock& b, const DVec3& eye, const gfx::RenderSettings& s) const {
  const double size = std::max(0.2, s.puddle_size);
  const double period = 256.0 * size;  // 웅덩이 잡음 되풀이 (m). 물결 칸(0.4 m)도 이 길이에 맞게 접는다
  auto fold = [&](double v) { return float(std::fmod(std::fmod(v, period) + period, period)); };
  b.wet2[0] = fold(eye.x);
  b.wet2[1] = 0;
  b.wet2[2] = fold(eye.z);
  b.wet2[3] = float(std::fmod(precip_time_, 1000.0));
}

CloudFrame FrameRenderer::cloud_frame(const gfx::RenderSettings& s, const DVec3& eye) const {
  CloudFrame cf;
  cf.eye_y = eye.y;
  const double period = 100.0 * std::max(200.0, s.cloud_scale * 2000.0);  // 잡음 되풀이의 정수 배
  cf.noise_x = std::fmod(eye.x + wind_off_[0], period);
  cf.noise_z = std::fmod(eye.z + wind_off_[1], period);
  cf.sun_dir = {float(light_dir_[0]), float(light_dir_[1]), float(light_dir_[2])};
  return cf;
}

void FrameRenderer::repack_lights(FrameLightBlock& b, const FrameInput& in, const DVec3& eye) const {
  const std::array<double, 3> e3{eye.x, eye.y, eye.z};
  for (size_t i = 0; i < pick_.size(); ++i) {
    const float shadow = b.lights[i].shape[3];
    b.lights[i] = gfx::pack_light(in.lights[pick_[i]], e3);
    b.lights[i].shape[3] = shadow;
  }
}

FrameLightBlock FrameRenderer::shifted_block(const FrameInput& in, const DVec3& eye) const {
  FrameLightBlock b = block_;
  write_wet_eye(b, eye, gfx::effective(in.look, in.quality));
  repack_lights(b, in, eye);
  const Vec3 shift = to_float(eye - in.camera.eye);
  // 그림자: 본 카메라의 가장 넓은 단계만 (반사 카메라 거리로 단계를 고르면 본 화면 밖을 짚는다)
  const int cc = std::clamp(int(b.info[1] + 0.5f), 0, 4);
  if (cc > 0) {
    for (int c = 0; c < cc; ++c) b.cascades[c] = b.cascades[c] * Mat4::translation(shift);
    for (int c = 0; c + 1 < cc; ++c) b.splits[c] = -1;
    b.splits[cc - 1] = 1e9f;
  }
  if (b.probe0[3] > 0.5f) {
    b.probe0[0] -= shift.x;
    b.probe0[1] -= shift.y;
    b.probe0[2] -= shift.z;
  }
  // 구름 그림자: 지도는 본 카메라 것이니 자리만 옮긴다
  b.cloud1[0] += shift.x - b.cloud0[0] * shift.y;
  b.cloud1[1] += shift.z - b.cloud0[1] * shift.y;
  b.cloud1[2] -= shift.y;
  b.snow[1] += shift.x - b.cloud0[0] * shift.y;
  b.snow[2] += shift.z - b.cloud0[1] * shift.y;
  b.rain1[0] += shift.x - b.rain0[0] * shift.y;
  b.rain1[1] += shift.z - b.rain0[1] * shift.y;
  b.rain1[2] -= shift.y;
  b.snow2[0] += shift.x;
  b.snow2[1] += shift.z;
  b.rt0[0] = 0;  // BVH는 본 카메라 상대라 반사 그리기에서는 광선을 쓰지 않는다
  b.refl0[0] = 0;
  b.refl1[2] = b.refl1[3] = 0;
  for (float& c : b.clip) c = 0;
  return b;
}

int FrameRenderer::pick_mirror(const FrameInput& in, const gfx::RenderSettings& s, Camera& reflected,
                               Vec4& plane) const {
  if (!s.planar_reflections || in.mirrors.empty() || in.camera.ortho) return -1;
  const DVec3 eye = in.camera.eye;
  // 이쪽을 보는 거울 가운데 화면에 가장 많이 보이는 것: 판 위 7×7 점 가운데 시야 안에 드는 점 수로 고른다
  const float aspect = in.camera.view_aspect > 0 ? in.camera.view_aspect : 16.0f / 9.0f;
  Camera c0 = in.camera;
  c0.ndc_sx = c0.ndc_sy = 1;
  c0.ndc_tx = c0.ndc_ty = 0;
  const Mat4 vp = c0.view_proj(aspect);
  const PlanarMirror* best = nullptr;
  int best_count = 0;
  for (const PlanarMirror& m : in.mirrors) {
    const Vec3 n = normalize(m.normal);
    const Vec3 rel = to_float(m.point - eye);
    if (dot(n, rel) > -0.01f) continue;  // 뒷면을 본다
    Vec3 hu = m.half_u, hv = m.half_v;
    if (dot(hu, hu) < 1e-12f || dot(hv, hv) < 1e-12f) {  // 축이 없으면 법선에 수직인 두 축으로 어림
      const Vec3 a = std::abs(n.y) < 0.9f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
      hu = normalize(cross(a, n)) * (m.radius * 0.7071f);
      hv = normalize(cross(n, hu)) * (m.radius * 0.7071f);
    }
    int count = 0;
    for (int i = 0; i < 7; ++i)
      for (int j = 0; j < 7; ++j) {
        const Vec3 q = rel + hu * (float(i) / 3.0f - 1.0f) + hv * (float(j) / 3.0f - 1.0f);
        const float cx = vp.at(0, 0) * q.x + vp.at(0, 1) * q.y + vp.at(0, 2) * q.z + vp.at(0, 3);
        const float cy = vp.at(1, 0) * q.x + vp.at(1, 1) * q.y + vp.at(1, 2) * q.z + vp.at(1, 3);
        const float cw = vp.at(3, 0) * q.x + vp.at(3, 1) * q.y + vp.at(3, 2) * q.z + vp.at(3, 3);
        if (cw > 1e-3f && std::abs(cx) <= cw && std::abs(cy) <= cw) ++count;
      }
    if (count > best_count) {
      best_count = count;
      best = &m;
    }
  }
  if (!best) return -1;
  const Vec3 nf = normalize(best->normal);
  const DVec3 n{nf.x, nf.y, nf.z};
  auto ddot = [](DVec3 a, DVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
  auto reflect_point = [&](DVec3 x) {
    const double k = 2 * ddot(n, x - best->point);
    return DVec3{x.x - k * n.x, x.y - k * n.y, x.z - k * n.z};
  };
  reflected = in.camera;
  reflected.eye = reflect_point(in.camera.eye);
  reflected.target = reflect_point(in.camera.target);
  const Vec3 u = in.camera.up;
  reflected.up = u - nf * (2 * dot(nf, u));
  reflected.ndc_sx = reflected.ndc_sy = 1;
  reflected.ndc_tx = reflected.ndc_ty = 0;
  // 반사 카메라 상대 p에서 dot(n, p) + w < 0이면 거울 뒤(본 눈 쪽이 아님)라 버린다. 거울 면도 버린다
  plane = {nf.x, nf.y, nf.z, float(ddot(n, reflected.eye - best->point)) - 0.005f};
  return best->id;
}

void FrameRenderer::fill_lights(const FrameInput& in, bool pbr) {
  block_ = FrameLightBlock{};
  pick_.clear();
  info_.lights = info_.lights_total = 0;
  if (!pbr) return;
  // 하늘 광원: 처음 것만 (색 × 세기를 환경광에 곱한다)
  for (const gfx::Light& l : in.lights)
    if (l.type == gfx::LightType::Sky) {
      for (int i = 0; i < 3; ++i) block_.sky[i] = float(l.color[size_t(i)] * l.candela);
      break;
    }
  const std::array<double, 3> eye{in.camera.eye.x, in.camera.eye.y, in.camera.eye.z};
  pick_ = gfx::select_lights(in.lights, eye);
  for (size_t i = 0; i < pick_.size(); ++i) block_.lights[i] = gfx::pack_light(in.lights[pick_[i]], eye);
  block_.info[0] = float(pick_.size());
  info_.lights = int(pick_.size());
  info_.lights_total = int(std::count_if(in.lights.begin(), in.lights.end(),
                                         [](const gfx::Light& l) { return l.type != gfx::LightType::Sky; }));
}

const std::vector<ShadowCaster>& FrameRenderer::frame_casters(CityRenderer& city, const FrameInput& in, const Camera& cam) {
  if (casters_ready_) return casters_;
  casters_ready_ = true;
  casters_.clear();
  if (in.city) city.shadow_casters(cam, casters_);
  if (in.casters) in.casters(cam, casters_);
  return casters_;
}

bool FrameRenderer::caster_draws(gpu::Device& device, std::span<const CasterItem> items, gpu::BufferHandle& uniforms,
                                 uint32_t& capacity, std::vector<gpu::Draw>& draws) {
  const uint32_t need = uint32_t(std::min<size_t>(items.size(), 65536));
  if (need > capacity) {
    if (uniforms.id) device.destroy_buffer(uniforms);
    const uint32_t cap = std::max(256u, need + need / 2);
    uniforms = device.create_buffer({uint64_t(cap) * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
    capacity = uniforms.id ? cap : 0;
  }
  if (need > capacity) return false;
  std::vector<uint8_t> staging(size_t(need) * gpu::kUniformAlign, 0);
  draws.reserve(need);
  for (uint32_t k = 0; k < need; ++k) {
    const CasterItem& it = items[k];
    const ShadowUniforms su{it.clip, {it.inv_range, 0, 0, 0}, {it.caster->uv_scale[0], it.caster->uv_scale[1], it.caster->cutoff, it.caster->opacity}, it.caster->glass};
    std::memcpy(staging.data() + size_t(k) * gpu::kUniformAlign, &su, sizeof su);
    gpu::Draw d;
    d.pipeline = it.caster->glass.w > 0 ? shadow_glass_ : it.caster->cutout.id ? shadow_cutout_ : it.caster->instance_data.id ? shadow_inst_ : it.caster->stride == 36 ? shadow_city_ : shadow_node_;
    d.texture = it.caster->cutout;
    d.vertices = it.caster->vertices;
    d.indices = it.caster->indices;
    d.count = it.caster->count;
    d.first_index = it.caster->first;
    d.instance_data = it.caster->instance_data;
    d.instances = it.caster->instances;
    d.uniforms = uniforms;
    d.uniform_offset = k * gpu::kUniformAlign;
    d.clip = true;
    d.clip_rect = it.rect;
    draws.push_back(d);
  }
  if (need) device.write_buffer(uniforms, 0, staging);
  return true;
}

bool FrameRenderer::render_top_map(gpu::Device& device, CityRenderer& city, const FrameInput& in, const Camera& cam, TopMap& map,
                                   const Vec3& fall, uint32_t n, const char* label) {
  if (n != map.n) {
    if (map.color.id) device.destroy_texture(map.color);
    if (map.depth.id) device.destroy_texture(map.depth);
    map.color = device.create_texture({n, n, gpu::Format::RGBA16Float});
    map.depth = device.create_texture({n, n, gpu::Format::Depth32Float});
    map.n = map.color.id && map.depth.id ? n : 0;
    if (!map.n) return false;
  }
  map.at = gfx::rain_cover({cam.eye.x, cam.eye.y, cam.eye.z}, {fall.x, fall.y, fall.z}, kRainCoverExtent, int(n));
  const Mat4 clip = map.at.clip();
  const gpu::Rect rect{0, 0, n, n};
  std::vector<CasterItem> items;
  std::deque<ShadowCaster> covers;  // 반쯤 넘게 덮는 반투명(천막·커튼)은 비와 입자를 막는다
  for (const ShadowCaster& from : frame_casters(city, in, cam)) {
    if (!from.count || (from.glass.w > 0 && from.opacity < 0.5f)) continue;
    const bool cloth = from.glass.w > 0;
    if (cloth) {
      covers.push_back(from);
      covers.back().glass = {0, 0, 0, 0};
      covers.back().opacity = 0;
      covers.back().cutoff = 0.5f / from.opacity;
    }
    const ShadowCaster& c = cloth ? covers.back() : from;
    const Vec4 q = clip * Vec4{c.center.x, c.center.y, c.center.z, 1.0f};
    const float k = 1.0f + c.radius * (1 + float(std::hypot(map.at.k[0], map.at.k[1]))) * 2 / float(kRainCoverExtent);
    if (std::abs(q.x) > k || std::abs(q.y) > k) continue;
    items.push_back({&c, clip * c.model, rect});
  }
  std::vector<gpu::Draw> draws;
  if (!caster_draws(device, items, map.uniforms, map.capacity, draws)) return false;
  gpu::PassDesc pass;
  pass.color = map.color;
  pass.depth = map.depth;
  for (float& c : pass.clear) c = 0;  // 깊이 0 = 막는 것이 없음
  pass.clear_depth = 0;
  pass.keep_depth = false;  // 높이는 색에 담았다
  pass.label = label;
  device.render(pass, draws);
  return true;
}

namespace {
constexpr size_t kDrawnSnowTracks = 2048;  // 한 프레임에 그리는 자국 (새것부터)
}

bool FrameRenderer::make_snow_pipeline(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.blend_mode = gpu::Blend::Add;
  pd.depth_write = false;
  pd.vertex.stride = sizeof(SnowVertex);
  pd.vertex.attribute_count = 2;
  pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x4, 0};
  pd.vertex.attributes[1] = {1, gpu::VertexFormat::Float32x2, 16};
  const gpu::PipelineHandle h = device.create_pipeline(pd);
  if (!h.id) {
    if (error) *error = "눈 자국 파이프라인: " + device.last_error();
    return false;
  }
  snow_p_ = h;
  return true;
}

uint32_t FrameRenderer::draw_snow_tracks(gpu::Device& device, const FrameInput& in) {
  // 눈 둘레 네모 (칸 하나 4 cm쯤). 칸에 맞춰 끊어 카메라가 움직여도 자국 가장자리가 떨리지 않는다
  const double extent = rain_.n >= 1024 ? 40 : 24, texel = extent / rain_.n;
  const DVec3 eye = in.camera.eye;
  const double off[2] = {eye.x - std::floor(eye.x / texel) * texel, eye.z - std::floor(eye.z / texel) * texel};
  block_.snow2[0] = float(off[0]);
  block_.snow2[1] = float(off[1]);
  snow_v_.clear();
  uint32_t n = 0;
  const float s = float(2 / extent);
  for (auto it = in.snow_tracks->rbegin(); it != in.snow_tracks->rend() && n < kDrawnSnowTracks; ++it) {
    const double x = it->at.x + in.snow_origin.x - eye.x + off[0], z = it->at.z + in.snow_origin.z - eye.z + off[1];
    const double r = it->half_length + it->half_width * 1.4;
    if (std::abs(x) > extent / 2 + r || std::abs(z) > extent / 2 + r) continue;
    // 발은 둘레의 둑까지, 이어지는 자국은 길이를 꼭 맞춘다 (겹치면 두 번 눌린다)
    const float gl = it->kind == gfx::TrackKind::Feet ? 1.4f : 1.0f, gw = 1.4f;
    for (const int c : {0, 1, 2, 2, 1, 3}) {
      const float u = (c & 1 ? gl : -gl), v = (c & 2 ? gw : -gw);
      const float a = u * it->half_length, b = v * it->half_width;
      snow_v_.push_back({{(float(x) + it->dir_x * a - it->dir_z * b) * s, -(float(z) + it->dir_z * a + it->dir_x * b) * s, u, v},
                         {it->press, float(int(it->kind))}});
    }
    ++n;
  }
  if (n == 0) return 0;
  if (!snow_vertices_.id) snow_vertices_ = device.create_buffer({kDrawnSnowTracks * 6 * sizeof(SnowVertex), gpu::BufferUsage::Vertex});
  if (!snow_vertices_.id) return 0;
  device.write_buffer(snow_vertices_, 0, gpu::as_bytes(std::span<const SnowVertex>(snow_v_)));
  gpu::Draw d;
  d.pipeline = snow_p_;
  d.vertices = snow_vertices_;
  d.count = n * 6;
  gpu::PassDesc pass;
  pass.color = rain_.color;
  pass.load = true;
  pass.label = "prism.fx/snow_tracks";
  device.render(pass, std::span<const gpu::Draw>(&d, 1));
  block_.snow2[2] = float(1 / extent);
  return n;
}

void FrameRenderer::release_top_map(gpu::Device& device, TopMap& map) {
  if (map.color.id) device.destroy_texture(map.color);
  if (map.depth.id) device.destroy_texture(map.depth);
  if (map.uniforms.id) device.destroy_buffer(map.uniforms);
  map = {};
}

double FrameRenderer::sky_luminance(const gfx::RenderSettings& s) const {
  return (0.2126 * env_sh_[0] + 0.7152 * env_sh_[1] + 0.0722 * env_sh_[2]) * 0.282095 / gfx::kPiD * s.env_intensity;
}

double FrameRenderer::flash_light(const gfx::RenderSettings& s) const {
  // 낮의 노출로는 2쯤. 어두울수록 눈이 어둠에 맞춰져 있으니 하늘빛의 몇 배로 묶어 화면이 하얗게 날아가지 않게 한다
  return s.lightning * std::min(2.0, 0.01 + 4.0 * sky_luminance(s));
}

namespace {
// 비로 내리는 세기 (물결·렌즈 빗방울): 진눈깨비까지는 그대로, 눈이 많아질수록 준다
double rain_part(const gfx::RenderSettings& s) { return s.rain * std::min(1.0, 2 * (1 - gfx::snow_share(s))); }
}  // namespace

Vec3 FrameRenderer::ground_wind(const gfx::RenderSettings& s) {
  const double wa = s.cloud_wind * gfx::kPiD / 180, ws = s.cloud_speed * 0.5;  // 땅 가까운 바람은 구름 높이의 반
  return {float(std::sin(wa) * ws), 0, float(std::cos(wa) * ws)};
}

void FrameRenderer::render_shadows(gpu::Device& device, CityRenderer& city, const FrameInput& in,
                                   const gfx::RenderSettings& s, const Camera& cam) {
  shadow_active_ = false;
  info_.shadow_cascades = info_.shadow_tile = info_.shadow_draws = 0;
  info_.shadow_from_light = false;
  info_.local_shadows = info_.local_shadow_draws = 0;
  // 빛 보기에서 원근일 때만 (직교 평면도와 선·법선 보기는 그림자 없음)
  if (!in.shadows || in.mode != 0 || in.camera.ortho) return;
  block_.info[2] = float(std::clamp(s.shadow_strength, 0.0, 1.0));

  // ── 해: 그림자를 드리우는 방향 광원 노드가 있으면 가장 센 것, 없으면 해 ──
  int packed = -1;
  double best = 0;
  for (size_t i = 0; i < pick_.size(); ++i) {
    const gfx::Light& l = in.lights[pick_[i]];
    if (l.type == gfx::LightType::Directional && l.cast_shadow && l.candela > best) {
      best = l.candela;
      packed = int(i);
    }
  }
  Vec3 to_light{0, -1, 0};
  int res = s.shadow_resolution;
  double distance = s.shadow_distance;
  if (packed >= 0) {
    const gfx::Light& l = in.lights[pick_[size_t(packed)]];
    to_light = {float(-l.forward[0]), float(-l.forward[1]), float(-l.forward[2])};
    res = std::min(l.shadow_resolution, in.quality.shadow_max);
    distance = l.shadow_distance;
  } else if (s.sun_shadows && s.sun_intensity > 0 && direct_[0] + direct_[1] + direct_[2] > 0) {
    // 해, 밤에는 달이 그림자를 드리운다
    to_light = {float(light_dir_[0]), float(light_dir_[1]), float(light_dir_[2])};
  }
  gfx::CascadeSet set;
  uint32_t tile = 0;
  if (to_light.y >= 0.01f) {  // 빛이 지평선 위
    tile = uint32_t(std::clamp(res, 256, 4096));
    gfx::CascadeInput ci;
    ci.eye = cam.eye;
    ci.forward = normalize(to_float(cam.target - cam.eye));
    ci.up = cam.up;
    ci.fov_y = cam.fov_y;
    ci.aspect = cam.view_aspect > 0 ? cam.view_aspect : 1.0f;
    ci.near_plane = cam.near_plane;
    ci.to_light = to_light;
    ci.distance = distance;
    ci.count = s.shadow_cascades;
    ci.split = s.shadow_split;
    ci.tile = int(tile);
    ci.reach = std::max(400.0, distance);
    set = gfx::compute_cascades(ci);
  }

  // ── 점·스포트·면광: 화면에 빛이 닿는 것 가운데 중요한 것부터 정한 수만큼 ──
  std::vector<int> chosen;  // pick_ 번호
  if (s.local_shadows > 0) {
    gfx::Culler view;
    view.begin(cam, cam.view_aspect > 0 ? cam.view_aspect : 1.0f, false);
    // 광선(반사)과 프로브 굽기는 화면 밖 광원도 본다
    const bool offscreen = gfx::uses_rays(s) || in.probes.on;
    for (size_t i = 0; i < pick_.size() && int(chosen.size()) < s.local_shadows; ++i) {
      const gfx::Light& l = in.lights[pick_[i]];
      if (!l.cast_shadow || l.type == gfx::LightType::Directional) continue;
      const DVec3 at{l.position[0], l.position[1], l.position[2]};
      const DVec3 rel = at - cam.eye;
      if (std::sqrt(rel.x * rel.x + rel.y * rel.y + rel.z * rel.z) - l.range > l.shadow_distance) continue;
      if (!offscreen && !view.frustum_visible(at, l.range)) continue;
      chosen.push_back(int(i));
    }
  }
  std::vector<gfx::Light> locals;
  for (int i : chosen) locals.push_back(in.lights[pick_[size_t(i)]]);
  gfx::LocalShadowPlan plan;
  const uint32_t width = std::max(tile * 2, locals.empty() ? 0u : 2048u);
  const bool rays = gfx::uses_rays(s);
  if (rays) {  // 면은 광선으로 가린다: 켰다는 표시만 (칸 크기 0)
    for (size_t k = 0; k < chosen.size(); ++k) block_.lights[chosen[k]].shape[3] = float(k * gfx::kLocalShadowFaces);
    info_.local_shadows = int(chosen.size());
  }
  // 안개 속 빛은 어느 방식에서나 그림자 지도로 가린다 (걸음마다 광선을 쏘면 너무 무겁다)
  if (!locals.empty() && (!rays || (s.fog && s.fog_volumetric && s.fog_steps > 0 && s.fog_lights))) {
    plan = gfx::plan_local_shadows(locals, width, uint32_t(in.quality.shadow_max) * 2, uint32_t(in.quality.shadow_max));
  }
  if (!set.count && plan.faces.empty()) return;

  // 높이는 512 px씩 늘리고, 크게 남을 때만 줄인다
  const uint32_t need = tile * 2 + (plan.height + 511) / 512 * 512;
  if (width != shadow_w_ || need > shadow_h_ || need + 1024 < shadow_h_ || (plan.faces.empty() && need != shadow_h_)) {
    if (shadow_atlas_.id) device.destroy_texture(shadow_atlas_);
    if (shadow_depth_.id) device.destroy_texture(shadow_depth_);
    shadow_atlas_ = device.create_texture({width, need, gpu::Format::RGBA16Float});
    shadow_depth_ = device.create_texture({width, need, gpu::Format::Depth32Float});
    shadow_w_ = width;
    shadow_h_ = need;
    if (!shadow_atlas_.id || !shadow_depth_.id) {
      shadow_w_ = shadow_h_ = 0;
      return;
    }
  }

  const std::vector<ShadowCaster>& casters = frame_casters(city, in, cam);
  std::vector<CasterItem> items;
  // 해 단계마다: 그 칸 정사영 안에 걸치는 것만. 단계 행렬은 2×2 칸을 아틀라스 전체로 보니 위쪽 자리로 줄인다
  Mat4 fit = Mat4::identity();
  fit.at(0, 0) = float(tile * 2) / float(shadow_w_);
  fit.at(0, 3) = fit.at(0, 0) - 1.0f;
  fit.at(1, 1) = float(tile * 2) / float(shadow_h_);
  fit.at(1, 3) = 1.0f - fit.at(1, 1);
  for (int i = 0; i < set.count; ++i) {
    const Mat4& rm = set.raster[size_t(i)];
    const Mat4 clip = fit * rm;
    const float r = set.radius[size_t(i)];
    const float col = float(i % 2), row = float(i / 2);
    const gpu::Rect rect{int32_t(uint32_t(i % 2) * tile), int32_t(uint32_t(i / 2) * tile), tile, tile};
    for (const ShadowCaster& c : casters) {
      if (!c.count) continue;
      const Vec4 q = rm * Vec4{c.center.x, c.center.y, c.center.z, 1.0f};
      const float lx = (q.x - (col - 0.5f)) * 2.0f, ly = (q.y - (0.5f - row)) * 2.0f;
      const float k = 1.0f + c.radius / r;
      if (std::abs(lx) > k || std::abs(ly) > k) continue;
      items.push_back({&c, clip * c.model, rect});
    }
  }
  const size_t sun_items = items.size();
  for (const gfx::LocalShadowFace& f : plan.faces) {
    const gfx::Light& l = locals[size_t(f.light)];
    const uint32_t y = tile * 2 + f.y;
    const Vec3 at = to_float(DVec3{l.position[0], l.position[1], l.position[2]} - cam.eye);
    const Mat4 clip = gfx::local_shadow_matrix(l, f, f.x, y, shadow_w_, shadow_h_) * Mat4::translation(at * -1.0f);
    const gpu::Rect rect{int32_t(f.x), int32_t(y), f.size, f.size};
    const float inv_range = 1.0f / float(std::max(l.range, 0.01));
    for (const ShadowCaster& c : casters)
      if (c.count && gfx::local_shadow_sees(l, f, c.center - at, c.radius))
        items.push_back({&c, clip * c.model, rect, inv_range});
    const int first = f.light * gfx::kLocalShadowFaces;
    float* t = block_.local_tiles[first + f.face];
    t[0] = float(f.x);
    t[1] = float(y);
    t[2] = float(f.size);
    t[3] = f.cot;
    float& on = block_.lights[chosen[size_t(f.light)]].shape[3];
    if (on < 0) ++info_.local_shadows;
    on = float(first);
  }
  // 유리는 불투명한 것의 깊이가 다 선 뒤에
  const int local_items = int(items.size() - sun_items);
  std::stable_partition(items.begin(), items.end(), [](const CasterItem& i) { return i.caster->glass.w <= 0; });
  std::vector<gpu::Draw> draws;
  if (!caster_draws(device, items, shadow_uniforms_, shadow_capacity_, draws)) {
    if (!rays) {
      for (int i : chosen) block_.lights[i].shape[3] = -1;
      info_.local_shadows = 0;
    }
    return;
  }
  gpu::PassDesc pass;
  pass.color = shadow_atlas_;
  pass.depth = shadow_depth_;
  for (float& c : pass.clear) c = 0;  // 깊이 0 = 아무것도 없음 (다 밝음)
  pass.clear_depth = 0;
  pass.keep_depth = false;  // 그림자는 색(모멘트)만 읽는다
  pass.label = "prism.render/shadow";
  device.render(pass, draws);

  shadow_active_ = true;
  info_.local_shadow_draws = local_items;
  if (!set.count) return;
  block_.info[1] = float(set.count);
  block_.info[3] = float(tile);
  for (int i = 0; i < set.count; ++i) {
    block_.splits[i] = set.splits[size_t(i)];
    block_.texel[i] = set.texel[size_t(i)];
    block_.cascades[i] = set.sample[size_t(i)];
  }
  if (packed >= 0) {
    block_.lights[packed].shape[3] = 0;
  } else {
    block_.sky[3] = 1;
  }
  info_.shadow_cascades = set.count;
  info_.shadow_tile = int(tile);
  info_.shadow_draws = int(sun_items);
  info_.shadow_from_light = packed >= 0;
}

void FrameRenderer::render(gpu::Device& device, CityRenderer& city, const FrameInput& in) {
  const gfx::RenderSettings s = gfx::effective(in.look, in.quality);
  const bool pbr = s.path == gfx::RenderPath::Pbr;
  const double scale = std::clamp(in.quality.resolution_scale, 0.25, 2.0);
  const uint32_t w = std::max(1u, uint32_t(std::lround(double(in.view.width) * scale)));
  const uint32_t h = std::max(1u, uint32_t(std::lround(double(in.view.height) * scale)));
  // 레이트레이싱 (C6): PBR 빛 보기에서만. 경로 추적 레퍼런스는 원근 카메라에서만 (TAA 대신 표본을 쌓는다)
  const bool rt_on = pbr && gfx::uses_rays(s) && in.mode == 0;
  const bool path = rt_on && s.mode == gfx::RenderMode::PathTraced && !in.camera.ortho;
  const bool taa = s.taa && !in.camera.ortho && !path;
  const int levels = pbr && (s.bloom > 0 || s.view == 2) ? std::clamp(in.quality.bloom_levels, 0, 8) : 0;
  if (!ensure(device, w, h, levels, taa)) return;
  // 볼륨 구름 (자연현상 3단계): 원근 빛 보기에서. 그리는 프레임에는 하늘의 판 구름을 끈다
  const bool vclouds = pbr && s.clouds && s.cloud_volumetric && !in.camera.ortho && in.mode == 0 && in.uniform_sky < 0 &&
                       !path && s.cloud_cover > 0.001;
  if (pbr) {
    upload_sky_image(device, s.sky_mode == 2 ? in.sky_image : nullptr);
    bake_env(device, s, in.uniform_sky, vclouds);
    // 구름은 바람을 따라 흐른다. 경로 추적은 표본을 쌓으므로 물결처럼 구름도 멈춘다 (덩어리 256개마다 되풀이되니 그 길이로 접는다)
    const double period = 256 * std::max(100.0, s.cloud_scale * 1000);
    const double wa = s.cloud_wind * gfx::kPiD / 180, step = path ? 0 : s.cloud_speed * std::clamp(double(in.dt), 0.0, 0.25);
    precip_time_ += std::clamp(double(in.dt), 0.0, 0.25);
    wind_off_[0] = std::fmod(wind_off_[0] + std::sin(wa) * step, period);
    wind_off_[1] = std::fmod(wind_off_[1] + std::cos(wa) * step, period);
    // 안개 덩어리는 땅 가까운 바람 (구름 높이 바람의 반)으로 흐른다. 잡음 되풀이 길이로 접는다
    const double fog_period = 256.0 * std::max(1.0, s.fog_noise_size);
    fog_wind_[0] = std::fmod(fog_wind_[0] + std::sin(wa) * step * 0.5, fog_period);
    fog_wind_[1] = std::fmod(fog_wind_[1] + std::cos(wa) * step * 0.5, fog_period);
  }
  const bool fog = pbr && !in.camera.ortho && in.mode == 0 && in.uniform_sky < 0 &&
                   (s.fog || (sky_mode_ == 1 && s.atmo_aerial > 0));
  info_.sky_mode = pbr ? sky_mode_ : 0;
  info_.clouds = pbr && s.clouds;
  info_.clouds_volumetric = vclouds;
  info_.cloud_shadow = false;
  info_.rain_cover = false;
  casters_ready_ = false;
  info_.fog = fog && s.fog;
  info_.fog_volumetric = false;
  info_.aerial = fog && sky_mode_ == 1 && s.atmo_aerial > 0;
  info_.direct = pbr ? std::array<double, 3>{direct_[0] * cloud_dim_, direct_[1] * cloud_dim_, direct_[2] * cloud_dim_}
                     : std::array<double, 3>{0, 0, 0};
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
  fill_lights(in, pbr);
  if (pbr) {
    render_shadows(device, city, in, s, cam);
  } else {
    shadow_active_ = false;
    info_.shadow_cascades = info_.shadow_tile = info_.shadow_draws = 0;
    info_.shadow_from_light = false;
    info_.local_shadows = info_.local_shadow_draws = 0;
  }
  // 레이트레이싱 (C6): BVH를 맞추고 프레임 블록에 켬 비트를 적는다 (프로브 굽기가 BVH를 쓰니 그 앞에)
  update_rt(device, city, in, s, rt_on);
  // 프로브 GI (C4 186): 굽는 중이면 이번 프레임 몫을 그리고, 다 구운 격자를 본 화면 블록에 적는다
  if (pbr) {
    update_probes(device, city, in, s, lighting(s));
    if (probe_ready_) write_probe_fields(block_, in);
  } else {
    info_.probes_total = info_.probes_baked = 0;
    info_.probes_active = false;
  }
  SceneLighting light = lighting(s);
  // 반사 (자연현상 4R): 화면 반사는 앞 프레임 장면을 거슬러 읽고, 평면 반사는 거울 하나를 반사 카메라로 다시 그린다
  const bool refl_ok = pbr && in.mode == 0 && !path && !in.camera.ortho;
  const bool ssr = refl_ok && s.ssr && s.ssr_steps > 0 && prev_scene_valid_;
  Camera rcam;
  Vec4 rplane;
  int mirror = refl_ok ? pick_mirror(in, s, rcam, rplane) : -1;
  if (mirror >= 0) {
    const double rs = std::clamp(s.planar_resolution, 0.25, 1.0);
    const uint32_t pw = std::max(1u, uint32_t(std::lround(double(w) * rs)));
    const uint32_t ph = std::max(1u, uint32_t(std::lround(double(h) * rs)));
    if (pw != planar_w_ || ph != planar_h_) {
      if (planar_tex_.id) device.destroy_texture(planar_tex_);
      if (planar_depth_.id) device.destroy_texture(planar_depth_);
      planar_tex_ = device.create_texture({pw, ph, gpu::Format::RGBA16Float});
      planar_depth_ = device.create_texture({pw, ph, gpu::Format::Depth32Float});
      planar_w_ = pw;
      planar_h_ = ph;
    }
    if (!planar_tex_.id || !planar_depth_.id) mirror = -1;
  }
  if (pbr) {
    block_.refl_view_proj = prev_view_proj_ * Mat4::translation(to_float(in.camera.eye - prev_eye_));
    const float rough = float(s.ssr_roughness);
    block_.refl0[0] = ssr ? 1.0f : 0.0f;
    block_.refl0[1] = float(s.ssr_steps);
    block_.refl0[2] = rough;
    block_.refl0[3] = 0.5f;
    block_.refl3[0] = float(taa_frame_ % 64);
    // 젖음 (자연현상 5단계): 웅덩이 잡음 자리는 눈 자리를 되풀이 길이로 접어 넘긴다 (먼 곳에서도 떨리지 않게)
    block_.wet[0] = float(s.surface_wetness);
    block_.wet[1] = float(s.puddles);
    block_.wet[2] = float(1.0 / std::max(0.2, s.puddle_size));
    block_.wet[3] = float(rain_part(s));  // 눈은 물결이 없다
    write_wet_eye(block_, in.camera.eye, s);
    // 눈 덮임·바람 (자연현상 6단계): 바람은 눈 자리의 날씨 바람 (돌풍 포함)
    block_.snow[0] = float(s.snow_cover);
    if (s.vegetation_wind) {
      const std::array<double, 3> wv = gfx::wind_at(in.particles.weather, {in.camera.eye.x, in.camera.eye.y, in.camera.eye.z},
                                                    in.particles.time, in.particles.wind_seed);
      block_.wind[0] = float(wv[0]);
      block_.wind[1] = float(wv[1]);
      block_.wind[2] = float(wv[2]);
    } else {
      block_.wind[0] = block_.wind[1] = block_.wind[2] = 0;
    }
    block_.wind[3] = float(std::fmod(precip_time_, 1000.0));
    // 비 가림: 내리거나 젖었거나 눈이 쌓였을 때 위에서 본 깊이 지도를 만든다
    block_.rain0[2] = 0;
    for (float& v : block_.snow2) v = 0;
    info_.snow_tracks = 0;
    if (s.rain_cover && in.mode == 0 && (s.rain > 0.001 || s.surface_wetness > 0 || s.puddles > 0 || s.snow_cover > 0) &&
        render_top_map(device, city, in, in.camera, rain_, precip_slant(gfx::PrecipKind(s.precip_kind), gfx::snow_share(s), ground_wind(s)),
                       in.quality.precip_max >= 9000 ? 1024 : 512, "prism.render/rain_cover")) {
      light.rain = rain_.color;
      info_.rain_cover = true;
      block_.rain0[0] = float(rain_.at.k[0]);
      block_.rain0[1] = float(rain_.at.k[1]);
      block_.rain0[2] = float(1.0 / rain_.at.extent);
      block_.rain0[3] = float(rain_.at.height);
      block_.rain1[0] = float(rain_.at.off[0]);
      block_.rain1[1] = float(rain_.at.off[1]);
      block_.rain1[2] = float(rain_.at.floor);
      if (s.snow_cover > 0 && s.snow_depth > 0) {
        block_.snow2[3] = float(s.snow_depth);
        light.snow_relief = true;
        if (in.snow_tracks && !in.snow_tracks->empty()) info_.snow_tracks = draw_snow_tracks(device, in);
      }
    }
    // 구름 그림자: 보이는 구름(볼륨, 아니면 판)과 같은 구름으로 해빛 비율 지도를 만든다. 없으면 구름 양만큼 고르게 줄인 해빛 그대로
    block_.cloud0[2] = 0;
    const double shade = s.cloud_shadow * gfx::cloud_shadow_fade(light_dir_[1]);
    const bool plate = !vclouds && s.clouds && !in.camera.ortho && in.mode == 0 && in.uniform_sky < 0 && s.cloud_cover > 0.001;
    if ((vclouds || plate) && shade > 0) {
      gfx::CloudShadowMap map;
      CloudFrame cf = cloud_frame(s, in.camera.eye);
      if (plate) {  // 판 구름의 되풀이 길이로 접는다 (sky_uniform_bytes와 같다)
        const double period = 256 * std::max(100.0, s.cloud_scale * 1000);
        cf.noise_x = std::fmod(in.camera.eye.x + wind_off_[0], period);
        cf.noise_z = std::fmod(in.camera.eye.z + wind_off_[1], period);
      }
      const gpu::TextureHandle t = clouds_.render_shadow(device, s, cf, cloud_dim_, shade, map, plate);
      if (t.id) {
        light.clouds = t;
        info_.cloud_shadow = true;
        block_.cloud0[0] = float(map.k[0]);
        block_.cloud0[1] = float(map.k[1]);
        block_.cloud0[2] = float(1.0 / map.extent);
        block_.cloud0[3] = float((cloud_dim_ + (1 - cloud_dim_) * shade) / cloud_dim_);
        block_.cloud1[0] = float(map.off[0]);
        block_.cloud1[1] = float(map.off[1]);
        block_.cloud1[2] = float(map.base);
        block_.cloud1[3] = float(1.0 / (plate ? 50.0 : std::max(50.0, s.cloud_thickness)));
      }
    }
    // 연기 그림자: 연기 두께를 구름 그림자 지도의 빈 채널에 얹는다 (바인딩을 더 쓰지 않는다)
    block_.snow[1] = block_.snow[2] = block_.snow[3] = 0;
    if (s.smoke_shadows && in.mode == 0 && !particles_.empty() && light_dir_[1] > 0) {
      const double sy = std::max(double(light_dir_[1]), gfx::kCloudShadowMinSun);
      const std::array<double, 2> k{light_dir_[0] / sy, light_dir_[2] / sy};
      std::array<double, 2> off{};
      double extent = 0;
      const gpu::TextureHandle t = particles_.render_smoke_shadow(device, in.camera.eye, k, gfx::cloud_shadow_fade(light_dir_[1]),
                                                                  info_.cloud_shadow ? light.clouds : gpu::TextureHandle{}, s.cloud_steps >= 64 ? 512 : 256, off, extent);
      if (t.id) {
        light.clouds = t;
        block_.cloud0[0] = float(k[0]);
        block_.cloud0[1] = float(k[1]);
        block_.snow[1] = float(off[0]);
        block_.snow[2] = float(off[1]);
        block_.snow[3] = float(1 / extent);
      }
    }
    // 물빛 무늬 (자연현상 7단계): 바다가 있으면 그 수면 아래 면에
    block_.water[0] = block_.water[1] = block_.water[2] = block_.water[3] = 0;
    if (s.water)
      for (const WaterBodyInput& b : in.water.bodies)
        if (b.params.kind == gfx::WaterKind::Ocean) {
          block_.water[0] = float(b.position[1] - in.camera.eye.y);
          block_.water[1] = 1;
          block_.water[2] = float(std::fmod(in.water.time, 3600.0));
          block_.water[3] = s.water_caustics ? 1.0f : 0.0f;
          auto fold = [](double v) { return float(v - 1024.0 * std::floor(v / 1024.0)); };
          block_.water2[0] = fold(in.camera.eye.x);
          block_.water2[1] = fold(in.camera.eye.z);
          block_.water2[2] = float(1.5 / std::max(0.2, b.params.clarity));
          break;
        }
    block_.refl1[0] = float(w);
    block_.refl1[1] = float(h);
    block_.refl1[2] = mirror >= 0 ? 1.0f : 0.0f;
    block_.refl1[3] = mirror >= 0 ? float(mirror + 1) : 0.0f;
    const Vec3 mv = to_float(in.camera.eye - prev_eye_);
    block_.refl2[0] = mv.x;
    block_.refl2[1] = mv.y;
    block_.refl2[2] = mv.z;
    block_.refl2[3] = float(std::clamp(s.rt_reflection_bounces, 1, 16));
    if (ssr) light.prev_scene = prev_scene_;
  }
  info_.ssr = ssr;

  info_.planar_mirror = mirror;
  info_.planar_width = mirror >= 0 ? planar_w_ : 0;
  info_.planar_height = mirror >= 0 ? planar_h_ : 0;
  // 안개 값: 안개 패스와, 그 뒤에 그리는 반투명·유리가 같이 쓴다
  FogUniforms fog_u{};
  if (fog) {
    fog_u.sun_dir = v4(light_dir_, s.fog_sun_scatter);
    fog_u.sun_color = v4({direct_[0] * cloud_dim_, direct_[1] * cloud_dim_, direct_[2] * cloud_dim_}, s.fog_max);
    const double amb = 0.282095 / gfx::kPiD * s.env_intensity;
    const double fl = flash_light(s) * 1.0;  // 번개가 안개를 비춘다 (5단계)
    fog_u.ambient = v4({env_sh_[0] * amb + fl * 0.8, env_sh_[1] * amb + fl * 0.85, env_sh_[2] * amb + fl}, s.fog_start);
    fog_u.albedo = v4({s.fog_color[0], s.fog_color[1], s.fog_color[2]}, s.fog ? 1 : 0);
    fog_u.dens = {float(s.fog_distance_density / 1000), float(s.fog_height_density / 1000),
               float(in.camera.eye.y - s.fog_height), float(s.fog_height_falloff)};
    if (info_.aerial) {
      const gfx::V3 ext = gfx::ground_extinction(atmo_.params);
      const double k = s.atmo_aerial / 1000;
      fog_u.aerial = v4({ext[0] * k, ext[1] * k, ext[2] * k}, 1);
    }
  } else {
    fog_u.dens.w = 1;
  }
  const auto put4 = [](float (&to)[4], const Vec4& v, float last) {
    to[0] = v.x;
    to[1] = v.y;
    to[2] = v.z;
    to[3] = last;
  };
  put4(block_.fog_sun, fog_u.sun_color, fog_u.sun_color.w);
  put4(block_.fog_ambient, fog_u.ambient, fog_u.ambient.w);
  put4(block_.fog_albedo, fog_u.albedo, fog_u.albedo.w);
  put4(block_.fog_dens, fog_u.dens, fog_u.dens.w);
  put4(block_.fog_aerial, fog_u.aerial, fog_u.sun_dir.w);
  if (pbr) device.write_buffer(frame_block_, 0, gpu::as_bytes(block_));
  // 픽셀 GI (C6b): 장면을 그리기 전에 광선으로 간접광을 구하고 걸러, 그림자 칸에 묶는다 (해 그림자는 광선으로)
  info_.pixel_gi = false;
  info_.gi_width = info_.gi_height = 0;
  if (rt_on && !path && (uint32_t(block_.rt0[0]) & 8u)) {
    const gpu::TextureHandle gi = render_gi(device, s, light, view_proj, in.camera.eye, w, h);
    if (gi.id) {
      light.shadow = gi;
      info_.pixel_gi = true;
    } else {
      block_.rt0[0] = float(uint32_t(block_.rt0[0]) & ~8u);
      device.write_buffer(frame_block_, 0, gpu::as_bytes(block_));
    }
  } else {
    gi_valid_ = false;
  }
  uint32_t sky_slot = 0;
  if (pbr) {
    SkyUniforms su{};
    gfx::RenderSettings sky_look = s;
    if (vclouds) sky_look.clouds = false;
    const std::vector<uint8_t> sb = sky_uniform_bytes(sky_look, inv_view_proj, rect_full(w, h), in.camera.eye);
    std::memcpy(&su, sb.data(), sizeof su);
    sky_slot = slot(su);
  }
  uint32_t planar_sky_slot = 0, copy_slot = 0;
  if (mirror >= 0) {
    gfx::RenderSettings sky_look = s;
    if (vclouds) sky_look.clouds = false;  // 반사에는 볼륨 구름 대신 하늘만 (판 구름도 끈다: 볼륨과 모양이 달라 튄다)
    const std::vector<uint8_t> sb =
        sky_uniform_bytes(sky_look, inverse(rcam.view_proj(aspect)), rect_full(planar_w_, planar_h_), rcam.eye);
    SkyUniforms su{};
    std::memcpy(&su, sb.data(), sizeof su);
    planar_sky_slot = slot(su);
  }
  const bool keep_scene = refl_ok && s.ssr && s.ssr_steps > 0;
  const bool water_on = !path && pbr && s.water && !in.water.bodies.empty() && in.mode == 0 && !in.camera.ortho;
  const bool decals_on = !path && pbr && !in.fx.decals.empty() && in.mode == 0;
  const bool haze_on = !path && pbr && FxRenderer::haze_wanted(in.fx) && in.mode == 0 && !in.camera.ortho;
  if (keep_scene || water_on || decals_on || haze_on || (in.extra && !path)) {  // 유리 뒤 장면도 이 칸으로 복사한다
    PostUniforms pu;
    pu.rect = rect_full(w, h);
    copy_slot = slot(pu);
  }

  // 안개·공기 원근
  uint32_t fog_slot = 0;
  if (fog) {
    fog_u.inv_view_proj = inv_view_proj;
    fog_u.rect = rect_full(w, h);
    fog_u.atmo_e = v4({atmo_.E[0] * s.env_intensity, atmo_.E[1] * s.env_intensity, atmo_.E[2] * s.env_intensity},
                   kFogSkyDistance);
    // 볼륨 안개: 해 그림자 지도를 읽어 빛줄기, 앞쪽 광원 빛, 바람에 흐르는 덩어리
    if (s.fog && s.fog_volumetric && s.fog_steps > 0) {
      const int nl = s.fog_lights ? std::min(info_.lights, 32) : 0;
      fog_u.vol = {1, float(s.fog_steps), float(s.fog_vol_distance), float(nl)};
      const double size = std::max(1.0, s.fog_noise_size);
      fog_u.vol2 = {float(taa_frame_ % 64), float(s.fog_noise), float(1.0 / size), shadow_active_ ? 1.0f : 0.0f};
      const double period = 256.0 * size;  // 잡음이 되풀이되는 길이 (m)
      auto fold = [&](double v) { return float(std::fmod(std::fmod(v, period) + period, period) / size); };
      fog_u.vol3 = {fold(in.camera.eye.x + fog_wind_[0]), fold(in.camera.eye.y), fold(in.camera.eye.z + fog_wind_[1]),
                 float(s.fog_light_scatter)};
      info_.fog_volumetric = true;
    }
    fog_slot = slot(fog_u);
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
    pu.b = {float(s.adapt_up), float(s.adapt_down), expo_valid_ ? 0.0f : 1.0f, float(s.night_key)};
    pu.rect = {0, 0, 1, 1};
    adapt_slot = slot(pu);
  }

  // 합치기·FXAA: 출력 자리
  const Vec4 out_rect{float(in.view.x), float(in.view.y), float(in.view.width), float(in.view.height)};
  const bool fxaa = s.fxaa;
  uint32_t composite_slot = 0, fxaa_slot = 0, lens_wet_slot = 0;
  bool lens_wet = false;  // 렌즈 빗방울이 있어 젖음을 잰다
  {
    PostUniforms pu;
    pu.texel = {1.0f / float(w), 1.0f / float(h), 0, 0};
    pu.a = {bloom_.empty() ? 0.0f : float(s.bloom), float(s.exposure_ev), auto_exposure ? 1.0f : 0.0f, float(int(s.tonemap))};
    pu.b = {float(s.view), fxaa ? 1.0f : 0.0f, pbr ? 0.0f : 1.0f, 0};
    pu.rect = fxaa ? rect_full(w, h) : out_rect;
    pu.grade = {float(s.grade_saturation), float(s.grade_contrast), float(s.grade_temperature), float(s.vignette)};
    pu.tint = {float(s.grade_tint[0]), float(s.grade_tint[1]), float(s.grade_tint[2]), 0};
    // 렌즈 (자연현상 9단계): 합치기는 투영을 안 쓰므로 inv_view_proj 칸에 싣는다 (shaders/post.wgsl의 Post 주석)
    pu.inv_view_proj = Mat4{};
    for (float& v : pu.inv_view_proj.m) v = 0;
    if (pbr && in.mode == 0) {
      const bool lens = !in.camera.ortho;
      // 해 화면 자리: 카메라 상대 방향 (w = 0)을 투영한다
      const float dx = float(light_dir_[0]), dy = float(light_dir_[1]), dz = float(light_dir_[2]);
      float clip[4];
      for (int r = 0; r < 4; ++r)
        clip[r] = view_proj.at(r, 0) * dx + view_proj.at(r, 1) * dy + view_proj.at(r, 2) * dz;
      const double sun_lum = 0.2126 * direct_[0] + 0.7152 * direct_[1] + 0.0722 * direct_[2];
      if (lens && !light_is_moon_ && clip[3] > 1e-4 && sun_lum > 1e-6 && (s.lens_flare > 0 || s.lens_starburst > 0)) {
        const float sx = clip[0] / clip[3], sy = clip[1] / clip[3];
        pu.inv_view_proj.m[0] = sx * 0.5f + 0.5f;
        pu.inv_view_proj.m[1] = 0.5f - sy * 0.5f;
        pu.inv_view_proj.m[2] = (std::abs(sx) < 1.3f && std::abs(sy) < 1.3f) ? 1.0f : 0.0f;
        pu.inv_view_proj.m[3] = float(std::clamp(s.lens_flare, 0.0, 2.0) * cloud_dim_);
        pu.inv_view_proj.m[12] = float(std::clamp(s.lens_starburst, 0.0, 2.0) * cloud_dim_);
        pu.inv_view_proj.m[13] = float(std::clamp(s.lens_blades, 5, 9));
        pu.inv_view_proj.m[14] = float(kSunRadius * s.sun_size / (2 * std::tan(double(in.camera.fov_y) * 0.5)));
      }
      for (int c = 0; c < 3; ++c) pu.inv_view_proj.m[4 + c] = sun_lum > 1e-6 ? float(direct_[size_t(c)] / sun_lum) : 1.0f;
      pu.inv_view_proj.m[7] = lens ? float(std::clamp(s.lens_dirt, 0.0, 2.0)) : 0.0f;
      pu.inv_view_proj.m[8] = lens ? float(std::clamp(s.chromatic_aberration, 0.0, 1.0)) : 0.0f;
      const bool raining = s.lens_rain && rain_part(s) > 0.01;  // 눈은 렌즈에 맺히지 않는다
      pu.inv_view_proj.m[9] = lens && raining ? float(std::clamp(rain_part(s) * 0.3, 0.0, 0.3)) : 0.0f;
      lens_wet = lens && raining;
      pu.inv_view_proj.m[10] = float(std::fmod(precip_time_, 3600.0));
      pu.inv_view_proj.m[11] = float(w) / float(std::max(1u, h));
    }
    composite_slot = slot(pu);
    if (lens_wet) {
      PostUniforms wu;
      wu.rect = {0, 0, 1, 1};
      const Vec3 jump = to_float(in.camera.eye - prev_eye_);
      const bool same = lens_wet_valid_ && dot(jump, jump) < 25.0f;  // 카메라가 딴 데로 튀면 처음부터
      wu.a = {std::clamp(in.dt, 0.0f, 0.25f), same ? 0.0f : 1.0f, info_.rain_cover ? 1.0f : 0.0f, block_.rain0[2]};
      wu.b = {block_.rain1[0], block_.rain1[1], block_.rain1[2], block_.rain0[3]};
      lens_wet_slot = slot(wu);
    }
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
                  const gpu::Rect* clip = nullptr, const float* clear = nullptr, gpu::TextureHandle t5 = {}) {
    gpu::Draw d;
    d.pipeline = p;
    d.count = 3;
    d.uniforms = uniforms_;
    d.uniform_offset = off;
    d.texture = t1;
    d.more[0] = t3;
    d.more[1] = t4;
    d.more[2] = t5;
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

  hdr_kept_ = false;
  light.rays = block_.rt0[0] > 0;
  // 장면 패스에서 맨 먼저 그릴 하늘
  auto sky_draw = [&](gpu::BufferHandle uniforms, uint32_t off) {
    gpu::Draw d;
    d.pipeline = sky_scene_;
    d.count = 3;
    d.uniforms = uniforms;
    d.uniform_offset = off;
    d.texture = atmo_lut_;
    d.more[0] = sky_tex_.id ? sky_tex_ : no_shadow_;
    return d;
  };
  // 1. 하늘: 보통은 장면 패스(3)가 도시·노드와 함께 그린다. 경로 추적과 밤하늘은 그 위에 더할 것이 있어 따로
  bool sky_first = !path;
  if (path && pbr) full(hdr_, sky_, sky_slot, atmo_lut_, sky_tex_.id ? sky_tex_ : no_shadow_, {}, "prism.render/sky");
  // 1½. 밤하늘·무지개·오로라 (자연현상 8단계): 하늘 위에 더한다. 장면이 그 뒤에 덮는다
  info_.night = {};
  if (pbr && !path && in.mode == 0 && !in.camera.ortho) {
    NightSkyFrame nf;
    nf.inv_view_proj = inv_view_proj;
    nf.view_proj = cam.view_proj(aspect);
    nf.pixel = 2.0f * std::tan(cam.fov_y * 0.5f) / float(h);
    nf.rect = rect_full(w, h);
    nf.sun_dir = gfx::sun_direction(s.sun_elevation, s.sun_azimuth);
    nf.moon_dir = s.moon_real ? gfx::sun_direction(s.moon_elevation, s.moon_azimuth)
                              : gfx::sun_direction(-s.sun_elevation, s.sun_azimuth + 180);
    nf.moon_phase = s.moon_real ? s.moon_phase : 0.5;
    // 보름달의 가장 밝은 땅 휘도 (평균은 이것의 0.36배). 밤에는 눈이 어둠에 맞춰지는 만큼 낮춰
    // 바다와 분화구가 하얗게 날아가지 않게 한다 (낮달은 하늘빛에 묻히지 않을 만큼)
    const double dusk = std::clamp(-s.sun_elevation / 12, 0.0, 1.0);
    const double mk = (0.12 - 0.085 * dusk) * s.sun_intensity;
    nf.moon_color = {mk * 1.0, mk * 0.97, mk * 0.9};
    const double rk = 0.035 * cloud_dim_;
    nf.rainbow_light = {direct_[0] * rk, direct_[1] * rk, direct_[2] * rk};
    nf.clear_sky = s.clouds ? 1 - 0.95 * std::clamp(s.cloud_cover, 0.0, 1.0) * std::clamp(s.cloud_density, 0.0, 1.0) : 1.0;
    nf.time = precip_time_;
    if (night_.shown(s, nf)) {
      sky_first = false;
      full(hdr_, sky_, sky_slot, atmo_lut_, sky_tex_.id ? sky_tex_ : no_shadow_, {}, "prism.render/sky");
      info_.night = night_.draw(device, hdr_, s, nf);
    }
  }
  // 2. 도시 (경로 추적 레퍼런스면 도시·노드를 래스터 대신 광선으로)
  if (path) {
    const bool denoise = s.path_denoise;
    // 거르기를 끄면 모멘트·길잡이·거르기 그림 일곱 장은 만들지 않는다
    const std::array<Target*, 10> targets = pt_targets();
    for (size_t i = 0; i < (denoise ? targets.size() : 3); ++i) {
      Target& p = *targets[i];
      if (p.w == w && p.h == h) continue;
      if (p.tex.id) device.destroy_texture(p.tex);
      p.tex = device.create_texture({w, h, gpu::Format::RGBA16Float});
      p.w = w;
      p.h = h;
      pt_key_.clear();
    }
    // 카메라·빛·장면·설정이 그대로면 표본을 쌓는다
    std::string key;
    key.reserve(512);
    char buf[64];
    for (float f : inv_view_proj.m) {
      std::snprintf(buf, sizeof buf, "%.6g,", double(f));
      key += buf;
    }
    std::snprintf(buf, sizeof buf, "|%.4f,%.4f,%.4f", eye.x, eye.y, eye.z);
    key += buf;
    for (double v : {light_dir_[0], light_dir_[1], light_dir_[2], direct_[0] * cloud_dim_, s.env_intensity,
                     s.rt_sun_angle, double(s.path_bounces), double(s.path_mirror_bounces), double(rt_.geometry_version()),
                     double(rt_.stats().instances), double(info_.env_bakes), double(block_.cloud0[2] > 0),
                     s.cloud_cover, s.cloud_height, s.cloud_density, s.cloud_scale, s.cloud_shadow, wind_off_[0], wind_off_[1]}) {
      std::snprintf(buf, sizeof buf, "|%.5g", v);
      key += buf;
    }
    // 전구·면광 (바로 잇기에 쓴다): 하나라도 바뀌면 새로 쌓는다
    uint64_t lh = 1469598103934665603ull;
    const auto light_bytes = std::as_bytes(std::span(block_.lights)).first(
        std::min(size_t(block_.info[0] + 0.5f), std::size(block_.lights)) * sizeof(block_.lights[0]));
    for (std::byte b : light_bytes) lh = (lh ^ uint64_t(b)) * 1099511628211ull;
    std::snprintf(buf, sizeof buf, "|%016llx", static_cast<unsigned long long>(lh));
    key += buf;
    if (rt_accel_.handle().id) key += "|hw";
    if (key != pt_key_) {
      pt_key_ = key;
      pt_samples_ = 0;
    }
    RtPassUniforms pu;
    pu.inv_view_proj = inv_view_proj;
    pu.rect = rect_full(w, h);
    pu.sun_dir = v4(light_dir_, s.rt_sun_angle * gfx::kPiD / 360.0);
    pu.sun_color = {light.sun_color.x, light.sun_color.y, light.sun_color.z, 0};
    pu.env = {float(s.env_intensity * block_.sky[0]), float(s.env_intensity * block_.sky[1]),
              float(s.env_intensity * block_.sky[2]), 0};
    pu.params = {float(pt_samples_), float(s.path_bounces), float(rt_frame_), denoise ? 1.0f : 0.0f};
    auto fold = [](double v) { return float(v - 256.0 * std::floor(v / 256.0)); };
    pu.extra = {float(std::clamp(s.path_mirror_bounces, 0, 32)), fold(eye.x), fold(eye.z), 0};
    if (s.water)
      for (const WaterBodyInput& b : in.water.bodies)
        if (b.params.kind == gfx::WaterKind::Ocean && eye.y < b.position[1])
          pu.medium = {float(b.params.color[0]), float(b.params.color[1]), float(b.params.color[2]), float(b.params.clarity)};
    device.write_buffer(rt_uniforms_, 0, gpu::as_bytes(pu));
    if (denoise) {
      std::vector<uint8_t> steps(5 * size_t(kRtSlot), 0);
      for (size_t i = 0; i < 5; ++i) {
        RtPassUniforms f = pu;
        f.params.y = float(1 << i);
        std::memcpy(steps.data() + i * kRtSlot, &f, sizeof f);
      }
      device.write_buffer(rt_uniforms_, 9 * uint64_t(kRtSlot), steps);
    }
    const int next = 1 - pt_ping_;
    auto rt_draw = [&](gpu::PipelineHandle p, gpu::TextureHandle target, std::array<gpu::TextureHandle, 3> in_tex,
                       const char* label, uint32_t at = 0, bool load = false) {
      gpu::Draw d;
      d.pipeline = p;
      d.count = 3;
      d.uniforms = rt_uniforms_;
      d.uniform_offset = at * kRtSlot;
      d.texture = env_;
      d.more[0] = light.probes;
      for (size_t i = 0; i < 3; ++i) d.more[1 + i] = in_tex[i].id ? in_tex[i] : no_shadow_;
      d.more[4] = rt_atlas_tex_.id ? rt_atlas_tex_ : no_shadow_;
      d.more[5] = light.clouds;
      light.bind(d);
      gpu::PassDesc pass;
      pass.color = target;
      pass.load = load;
      pass.label = label;
      device.render(pass, std::span<const gpu::Draw>(&d, 1));
    };
    constexpr const char* kPath = "prism.render/pathtrace";
    constexpr const char* kDenoise = "prism.render/pathtrace_denoise";
    const auto& [p_accum, p_moments, p_gbuf, p_albedo, p_variance, p_filter] = pt_pipes_;
    const gpu::TextureHandle mean = pt_[size_t(next)].tex, old = pt_[size_t(pt_ping_)].tex;
    rt_draw(rt_path_, pt_raw_.tex, {}, kPath);
    rt_draw(p_accum, mean, {old, pt_raw_.tex}, kPath);
    gpu::TextureHandle lit, albedo;
    if (denoise) {
      rt_draw(p_moments, pt_mom_[size_t(next)].tex, {pt_mom_[size_t(pt_ping_)].tex, pt_raw_.tex}, kDenoise);
      if (pt_samples_ == 0) rt_draw(p_gbuf, pt_gbuf_.tex, {}, kDenoise);  // 카메라가 멈춰 있는 동안 그대로다
      albedo = pt_albedo_[size_t(next)].tex;
      rt_draw(p_albedo, albedo, {pt_albedo_[size_t(pt_ping_)].tex}, kDenoise);
      rt_draw(p_variance, pt_filt_[0].tex, {mean, pt_mom_[size_t(next)].tex, albedo}, kDenoise);
      for (uint32_t i = 0; i < 5; ++i)
        rt_draw(p_filter, pt_filt_[1 - i % 2].tex, {pt_filt_[i % 2].tex, {}, pt_gbuf_.tex}, kDenoise, 9 + i);
      lit = pt_filt_[1].tex;
    }
    rt_draw(rt_resolve_, hdr_, {mean, lit, albedo}, kPath, 0, true);
    pt_ping_ = next;
    ++pt_samples_;
    info_.path_samples = pt_samples_;
  }
  info_.path_trace = path;
  if (!path) pt_key_.clear();
  // 2½. 평면 반사: 반사 카메라로 하늘·도시·노드를 거울 그림에 그린다 (본 도시보다 먼저: 본 그리기가 이 그림을 읽는다)
  if (mirror >= 0) {
    FrameLightBlock pb = shifted_block(in, rcam.eye);
    pb.clip[0] = rplane.x;
    pb.clip[1] = rplane.y;
    pb.clip[2] = rplane.z;
    pb.clip[3] = rplane.w;
    device.write_buffer(planar_frame_, 0, gpu::as_bytes(pb));
    SceneLighting pl = light;
    pl.frame = planar_frame_;
    pl.shadow = shadow_active_ && shadow_atlas_.id ? shadow_atlas_ : no_shadow_;
    pl.prev_scene = pl.planar = no_shadow_;
    pl.rays = false;
    pl.clip = true;
    CityDrawOptions ro;
    ro.mode = 0;
    ro.city = in.city;
    ro.lod = in.city_lod;
    ro.target = DrawTarget::HdrPbr;
    ro.light = pl;
    ro.keep_depth = false;
    ro.label = "prism.render/reflections";
    std::vector<gpu::Draw> mirrored;
    if (in.reflect_extra) mirrored = in.reflect_extra(rcam, aspect, DrawTarget::HdrPbr, pl);
    const gpu::Draw sky = sky_draw(uniforms_, planar_sky_slot);
    city.draw(device, planar_tex_, planar_depth_, planar_w_, planar_h_, rcam, ro, mirrored, std::span<const gpu::Draw>(&sky, 1));
    light.planar = planar_tex_;
  }
  CityDrawOptions co;
  co.mode = in.mode;
  co.city = in.city;
  co.lod = in.city_lod;
  co.cull = in.city_cull;
  co.target = pbr ? DrawTarget::HdrPbr : DrawTarget::HdrClassic;
  co.light = light;
  co.load = !sky_first;
  co.clear_alpha = kSkyDistance;
  co.label = "prism.render/scene";
  // 3. 노드
  std::vector<gpu::Draw> nodes;
  std::vector<BlendRun> blend;     // 반투명이 있는 프레임: 반투명과 유리를 먼 것부터
  int glass_copies = 0;
  auto draw_blend = [&](gpu::TextureHandle target, size_t from, size_t to, bool& stale) {
    // 뒤 장면을 읽는 유리는, 앞의 복사 뒤에 다른 것이 섞였으면 장면을 다시 복사한다 (한 프레임에 kMaxGlassCopies번까지)
    for (size_t i = from; i < to;) {
      if (blend[i].copy && stale && glass_copies < kMaxGlassCopies) {
        full(glass_tex_, copy_, copy_slot, target, {}, {}, "prism.render/glass");
        ++glass_copies;
      }
      if (blend[i].copy) stale = false;
      size_t j = i;
      do {
        if (!blend[j].copy) stale = true;
        ++j;
      } while (j < to && !(blend[j].copy && stale) && blend[j].first == blend[j - 1].first + blend[j - 1].count);
      gpu::PassDesc pass;
      pass.color = target;
      pass.depth = depth_;
      pass.load = true;
      pass.load_depth = true;
      pass.label = "prism.render/blend";
      device.render(pass, std::span<const gpu::Draw>(nodes).subspan(blend[i].first, blend[j - 1].first + blend[j - 1].count - blend[i].first));
      i = j;
    }
  };
  info_.blend_draws = 0;
  size_t glass = 0;  // 맨 뒤의 굴절하는 유리 수 (뒤 장면을 복사한 다음에 그린다)
  if (in.extra && !path) {
    light.behind = glass_tex_;
    nodes = in.extra(cam, aspect, co.target, light);
    size_t tail = in.glass_tail ? std::min(in.glass_tail(), nodes.size()) : 0;
    if (tail && !glass_tex_.id) {  // 굴절하는 유리가 처음 보인다: 뒤 장면 자리를 만들고 다시 모은다
      glass_tex_ = device.create_texture({w, h, gpu::Format::RGBA16Float});
      light.behind = glass_tex_;
      nodes = in.extra(cam, aspect, co.target, light);
      tail = glass_tex_.id ? std::min(in.glass_tail(), nodes.size()) : 0;
    }
    if (in.blend_runs) {
      const std::span<const BlendRun> runs = in.blend_runs();
      blend.assign(runs.begin(), runs.end());
      if (!blend.empty()) tail = 0;
      // 차례는 겹침까지 보고 정하므로 거리가 들쭉날쭉할 수 있다. 입자가 두 번 나오거나 빠지지 않게 줄어들기만 하게 한다
      for (size_t i = 1; i < blend.size(); ++i)
        if (blend[i].under == blend[i - 1].under) blend[i].dist = std::min(blend[i].dist, blend[i - 1].dist);
      info_.blend_draws = int(blend.size());
    }
    glass = tail;
  }
  // 하늘·도시·불투명한 노드를 한 패스로: 타일로 그리는 GPU가 장면을 메모리에 여러 번 내렸다 올리지 않는다
  if (!path) {
    const std::span<const gpu::Draw> all(nodes);
    const gpu::Draw sky = sky_first && pbr ? sky_draw(uniforms_, sky_slot) : gpu::Draw{};
    city.draw(device, hdr_, depth_, w, h, cam, co, all.first(blend.empty() ? nodes.size() - glass : blend.front().first),
              std::span<const gpu::Draw>(&sky, sky_first && pbr ? 1 : 0));
    if (glass) {
      full(glass_tex_, copy_, copy_slot, hdr_, {}, {}, "prism.render/glass");
      gpu::PassDesc pass;
      pass.color = hdr_;
      pass.depth = depth_;
      pass.load = true;
      pass.load_depth = true;
      pass.label = "prism.render/glass";
      device.render(pass, all.last(glass));
    }
  }
  // 3⅑. 선택 테두리의 가면: 불투명한 것까지의 거리(알파)로 가린다. 물·반투명 뒤에 있는 것은 보이므로 그 앞에서 한다
  outline_.mask(device, in.outline, in.camera, aspect, in.view.width, in.view.height, hdr_, pbr, w, h, block_.wind, block_.wet2);
  // 3⅙. 자국 (자연현상 9단계): 불투명한 것까지 그린 장면을 복사하고 자국 상자마다 장면 면에 무늬를 곱한다
  info_.fx_decals = 0;
  if (decals_on) {
    full(prev_scene_, copy_, copy_slot, hdr_, {}, {}, "prism.fx/decals");
    info_.fx_decals = fx_.draw_decals(device, hdr_, prev_scene_, w, h, in.camera, cam.view_proj(aspect), in.fx);
  }
  const size_t blend_under = size_t(std::find_if(blend.begin(), blend.end(), [](const BlendRun& r) { return !r.under; }) - blend.begin());
  if (blend_under) {  // 물 밑의 반투명: 물이 굴절해 읽을 장면에 먼저 넣는다
    bool stale = true;
    draw_blend(hdr_, 0, blend_under, stale);
  }
  // 3⅛. 물 (자연현상 7단계): 지금 장면(불투명까지)을 복사해 굴절·물 두께·화면 반사로 읽고 수면을 그린다.
  // 카메라가 바다 밑이면 물 밑 안개가 먼저 장면을 물빛으로 덮는다. 복사본은 아래 3⅕가 다음 프레임 반사용으로 다시 채운다
  info_.water = {};
  if (water_on) {
    full(prev_scene_, copy_, copy_slot, hdr_, {}, {}, "prism.render/water");
    WaterLook wl;
    wl.sun_dir = light.sun_dir;
    wl.sun_color = light.sun_color;
    wl.env = {float(s.env_intensity * block_.sky[0]), float(s.env_intensity * block_.sky[1]),
              float(s.env_intensity * block_.sky[2])};
    wl.rain = rain_part(s);
    wl.ssr_steps = s.ssr ? std::min(s.ssr_steps, 32) : 0;
    wl.rings = in.quality.water_rings;
    wl.underwater = s.underwater;
    wl.ripples = s.water_ripples ? in.quality.water_ripple_size : 0;
    wl.fft = s.water_fft ? in.quality.water_fft_size : 0;
    // 픽셀 GI가 켜지면 light.shadow는 GI 그림이니 그림자 지도를 바로 준다
    wl.light = &block_;
    wl.shadow = shadow_active_ && shadow_atlas_.id ? shadow_atlas_ : no_shadow_;
    wl.clouds = light.clouds;
    wl.rain_cover = light.rain;
    info_.water = water_.draw(device, hdr_, depth_, prev_scene_, env_, w, h, in.camera, cam.view_proj(aspect), in.water, wl);
  }
  // 3¼. 입자: 계산 셰이더로 움직이고 (경로 추적 중에도 시간은 흐른다) 장면 깊이로 가려 그린다
  // 부딪히는 방출기가 있으면 이번 프레임 장면(물 포함, 알파 = 거리)과 위에서 본 지도를 준다
  ParticleScene pscene;
  const bool collide = s.particle_collision && in.mode == 0 && !in.camera.ortho &&
                       std::any_of(in.particles.emitters.begin(), in.particles.emitters.end(),
                                   [](const ParticleEmitterInput& e) { return e.params.collide; });
  if (collide) {
    if (!path) pscene.color = hdr_;
    pscene.view_proj = cam.view_proj(aspect);
    pscene.eye = in.camera.eye;
    if (render_top_map(device, city, in, in.camera, part_map_, {0, -1, 0}, in.quality.precip_max >= 9000 ? 512 : 256,
                       "prism.fx/particle_ground")) {
      pscene.ground_map = part_map_.color;
      pscene.ground = &part_map_.at;
    }
  }
  particles_.simulate(device, in.particles, in.dt, pscene);
  info_.particles = particles_.stats();
  // 가장 먼 반투명보다 가까운 방출기는 뒤로 미뤄 반투명과 차례대로 섞는다
  const double blend_far = blend_under < blend.size() ? double(blend[blend_under].dist) : 0.0;
  auto draw_particles = [&](gpu::TextureHandle target, double nearest, double farthest) {
    const double amb = pbr ? 0.282095 / gfx::kPiD * s.env_intensity : 0.0;
    const Vec3 ambient = pbr ? Vec3{float(env_sh_[0] * amb), float(env_sh_[1] * amb), float(env_sh_[2] * amb)}
                             : Vec3{0.6f, 0.6f, 0.6f};
    const Vec4 sun_color = pbr ? light.sun_color : Vec4{0.6f, 0.6f, 0.6f, 1};
    particles_.draw(device, target, depth_, in.camera, cam.view_proj(aspect), light.sun_dir, sun_color, ambient,
                    light.clouds, block_.cloud0, block_.cloud1, nearest, farthest);
  };
  if (!path && !particles_.empty()) draw_particles(hdr_, blend_far, 1e300);
  // 3⅕. 다음 프레임의 화면 반사가 읽을 장면 (구름·안개 앞, 알파 = 거리)
  // 이 뒤로 hdr_에 아무것도 더 그리지 않으면 복사하지 않고 끝에서 그림 둘을 맞바꾼다.
  // 안개 패스는 새 그림에 그리므로 번개·반투명도 거기에 얹힌다
  const bool drops_on = !path && pbr && (s.rain_streaks || s.rain_splashes) && s.rain > 0.001 && in.mode == 0 && !in.camera.ortho;
  const bool bolts_on = !path && pbr && s.lightning_bolts && s.lightning > 0.001 && s.lightning_started >= 0 && in.mode == 0 && !in.camera.ortho;
  const bool keep_by_swap = keep_scene && !haze_on && !drops_on && (fog || (!bolts_on && blend_under >= blend.size()));
  if ((keep_scene || haze_on) && !keep_by_swap) full(prev_scene_, copy_, copy_slot, hdr_, {}, {}, "prism.render/reflections");
  prev_scene_valid_ = keep_scene;
  // 3¼". 열 아지랑이 (자연현상 9단계): 방금 복사한 장면을 뜨거운 공·먼 땅 위 공기만큼 비틀어 다시 쓴다
  info_.heat_haze = haze_on && fx_.draw_haze(device, hdr_, prev_scene_, w, h, in.camera, inv_view_proj, in.fx);
  // 3¼'. 비·진눈깨비·눈: 카메라 둘레 상자 안 방울. 하늘빛·해빛·번개를 받는다
  info_.precip_drops = info_.rain_splashes = 0;
  info_.lightning = pbr ? s.lightning : 0.0;
  if (drops_on) {
    PrecipFrame pf;
    pf.intensity = s.rain;
    pf.kind = gfx::PrecipKind(s.precip_kind);
    pf.snow = gfx::snow_share(s);
    pf.wind = ground_wind(s);
    pf.cover_map = light.rain;
    pf.cover = info_.rain_cover ? &rain_.at : nullptr;
    pf.streaks = s.rain_streaks;
    pf.splashes = s.rain_splashes;
    const double amb = 0.282095 / gfx::kPiD * s.env_intensity;
    const double flash = flash_light(s) * 2.0;
    pf.light = {float(env_sh_[0] * amb + direct_[0] * cloud_dim_ * 0.15 + flash * 0.8),
                float(env_sh_[1] * amb + direct_[1] * cloud_dim_ * 0.15 + flash * 0.85),
                float(env_sh_[2] * amb + direct_[2] * cloud_dim_ * 0.15 + flash)};
    pf.time = precip_time_;
    pf.max_drops = uint32_t(std::max(0, in.quality.precip_max));
    const PrecipStats ps = precip_.draw(device, hdr_, depth_, in.camera, cam.view_proj(aspect), pf);
    info_.precip_drops = ps.drops;
    info_.rain_splashes = ps.splashes;
  }
  // 3⅓. 볼륨 구름: 반 해상도로 진행하고 장면에 합친다
  gpu::TextureHandle scene = hdr_;
  if (vclouds) {
    CloudFrame cf = cloud_frame(s, eye);
    cf.inv_view_proj = inv_view_proj;
    cf.prev_view_proj = prev_view_proj_ * Mat4::translation(to_float(eye - prev_eye_));
    cf.sun_color = {float(direct_[0]), float(direct_[1]), float(direct_[2])};
    const double amb = 0.282095 / gfx::kPiD * s.env_intensity;
    // 번개 (5단계): 구름 속에서 번쩍여 구름 전체가 밝아진다
    const double fl = flash_light(s) * 3.0;
    cf.amb_top = {float(clear_sh_[0] * amb + fl * 0.8), float(clear_sh_[1] * amb + fl * 0.85), float(clear_sh_[2] * amb + fl)};
    const double g = 0.35;  // 밑은 땅에서 튄 빛 (하늘빛의 일부)
    cf.amb_bottom = {float(clear_sh_[0] * amb * g + fl * 0.5), float(clear_sh_[1] * amb * g + fl * 0.5),
                     float(clear_sh_[2] * amb * g + fl * 0.6)};
    cf.reset = !clouds_prev_;
    if (clouds_.render(device, s, cf, hdr_, cloud_tex_, w, h)) scene = cloud_tex_;
  }
  clouds_prev_ = vclouds;
  // 3½. 안개·공기 원근
  if (fog) {
    gpu::Draw d;
    d.pipeline = fog_;
    d.count = 3;
    d.uniforms = uniforms_;
    d.uniform_offset = fog_slot;
    d.texture = scene;
    d.more[0] = atmo_lut_;
    d.more[1] = shadow_active_ && shadow_atlas_.id ? shadow_atlas_ : no_shadow_;
    d.more[2] = light.clouds;
    d.frame_uniforms = frame_block_;
    gpu::PassDesc pass;
    pass.color = fog_tex_;
    pass.label = "prism.render/fog";
    device.render(pass, std::span<const gpu::Draw>(&d, 1));
    scene = fog_tex_;
  }
  // 3¾. 번개 줄기: 구름·안개 위에 더하고 장면 깊이로 가린다
  info_.bolt_segments = 0;
  if (bolts_on) {
    BoltFrame bf;
    bf.flash.intensity = s.lightning;
    bf.flash.azimuth = s.lightning_azimuth;
    bf.flash.elevation = s.lightning_elevation;
    bf.flash.distance = s.lightning_distance;
    bf.flash.started = s.lightning_started;
    bf.flash.seed = in.particles.wind_seed;
    bf.cloud_base = s.cloud_height;
    bf.detail = in.quality.bolt_detail;
    bf.fog_density = fog && s.fog ? (s.fog_distance_density + s.fog_height_density * 0.1) / 1000 : 0.0;
    bf.height = h;
    bf.luminance = std::clamp(sky_luminance(s) * 300, 3.0, 90.0);
    info_.bolt_segments = lightning_.draw(device, scene, depth_, in.camera, cam.view_proj(aspect), bf);
  }
  // 3¾'. 반투명과 유리: 구름·안개까지 그린 장면에 먼 것부터 섞는다 (깊이는 보기만). 사이에 있는 입자도 제 차례에
  if (blend_under < blend.size()) {
    bool stale = true;
    size_t from = blend_under;
    for (size_t i = blend_under; i < blend.size(); ++i) {
      const double nearest = i + 1 < blend.size() ? double(blend[i + 1].dist) : 0.0;
      const double farthest = double(blend[i].dist);
      if (particles_.empty() || nearest >= farthest || !particles_.any_between(in.camera.eye, nearest, farthest)) continue;
      draw_blend(scene, from, i + 1, stale);
      draw_particles(scene, nearest, farthest);
      stale = true;
      from = i + 1;
    }
    draw_blend(scene, from, blend.size(), stale);
  }
  // 4. TAA
  if (taa) {
    const int next = 1 - history_ping_;
    full(history_[next].tex, taa_, taa_slot, scene, history_[history_ping_].tex, {}, "prism.post/taa");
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
  // 6½. 렌즈 젖음: 눈 위가 트였는지 비 가림 지도에서 재고 천천히 따라간다
  if (lens_wet) {
    const int next = 1 - lens_wet_ping_;
    full(lens_wet_[size_t(next)], lens_wet_p_, lens_wet_slot, light.rain, lens_wet_[size_t(lens_wet_ping_)], {}, "prism.post/lens");
    lens_wet_ping_ = next;
  }
  lens_wet_valid_ = lens_wet;
  const gpu::TextureHandle wet = lens_wet_[size_t(lens_wet_ping_)];
  // 7·8. 합치기 → (FXAA) → 화면 그림의 뷰 자리
  const gpu::TextureHandle bloom0 = bloom_.empty() ? scene : bloom_[0].tex;
  const gpu::TextureHandle expo = expo_[size_t(expo_ping_)];
  const float* clear = kSkyClear;
  if (fxaa) {
    full(ldr_.tex, composite_, composite_slot, scene, bloom0, expo, "prism.post/composite", false, nullptr, nullptr, wet);
    full(in.output, fxaa_, fxaa_slot, ldr_.tex, {}, {}, "prism.post/fxaa", !in.clear_output, &in.view, clear);
  } else {
    full(in.output, composite_, composite_slot, scene, bloom0, expo, "prism.post/composite", !in.clear_output, &in.view,
         clear, wet);
  }
  // 9. 선택 테두리: 톤매핑·블룸을 받지 않게 다 그린 그림 위에
  outline_.compose(device, in.outline, in.output, in.view);
  if (keep_by_swap) {  // 3⅕: 다음 프레임의 화면 반사가 이 장면을 읽는다
    std::swap(hdr_, prev_scene_);
    hdr_kept_ = true;
  }
}

// ── 프로브 GI 굽기 (C4 186) ──
namespace {
constexpr int kProbeBatch = 8;  // 한 프레임에 굽는 프로브 상한 (아틀라스 세로 칸 수)

std::string probe_key(const gfx::ProbeGrid& g, uint64_t request) {
  char buf[256];
  std::snprintf(buf, sizeof(buf), "%.17g,%.17g,%.17g|%d,%d,%d|%.17g,%.17g,%.17g|%llu", g.origin[0], g.origin[1],
                g.origin[2], g.counts[0], g.counts[1], g.counts[2], g.spacing[0], g.spacing[1], g.spacing[2],
                static_cast<unsigned long long>(request));
  return buf;
}
}  // namespace

void FrameRenderer::release_probes(gpu::Device& device) {
  for (gpu::TextureHandle* t : {&probe_tex_, &probe_face_, &probe_face_depth_, &probe_atlas_}) {
    if (t->id) device.destroy_texture(*t);
    *t = {};
  }
  for (gpu::BufferHandle* b : {&probe_uniforms_, &probe_frame_}) {
    if (b->id) device.destroy_buffer(*b);
    *b = {};
  }
  probe_bake_ = std::make_shared<ProbeBake>();
  probe_key_.clear();
  probe_next_ = 0;
  probe_ready_ = false;
  probe_tex_w_ = probe_tex_h_ = 0;
}

void FrameRenderer::update_probes(gpu::Device& device, CityRenderer& city, const FrameInput& in,
                                  const gfx::RenderSettings& s, const SceneLighting& light) {
  const ProbeVolumeInput& p = in.probes;
  info_.probes_rt = rt_gi_ && p.on;
  info_.probes_total = info_.probes_baked = 0;
  info_.probes_active = false;
  if (!p.on) {
    probe_key_.clear();
    probe_ready_ = false;
    return;
  }
  gfx::ProbeGrid g;
  g.origin = {p.origin.x, p.origin.y, p.origin.z};
  g.counts = gfx::clamp_probe_counts(p.counts);
  for (size_t i = 0; i < 3; ++i) g.spacing[i] = std::max(p.spacing[i], 0.01);
  std::string key = probe_key(g, p.request);
  // 광선으로 구우면 (C6) 해·장면이 바뀌어도 다시 굽고, 다 구우면 앞 결과를 읽어 두 번 더 구워 여러 번 튕긴 빛을 모은다
  if (rt_gi_) {
    char buf[200];
    std::snprintf(buf, sizeof buf, "|rt %.4f %.4f %.4f %.4g %.4g %llu", light_dir_[0], light_dir_[1], light_dir_[2],
                  direct_[0] * cloud_dim_, s.env_intensity, static_cast<unsigned long long>(rt_.still_version()));
    key += buf;
  }
  if (key != probe_base_key_) {
    probe_base_key_ = key;
    rt_bounce_ = 0;
  }
  if (rt_gi_) key += "|b" + std::to_string(rt_bounce_);
  if (key != probe_key_) {
    probe_key_ = key;
    probe_grid_ = g;
    probe_next_ = 0;
    auto b = std::make_shared<ProbeBake>();
    b->gen = probe_bake_->gen + 1;
    b->sh.assign(size_t(gfx::probe_total(g)), gfx::SH9{});
    probe_bake_ = std::move(b);  // 앞 굽기의 읽기 콜백은 이제 아무것도 안 한다
    probe_start_ = std::chrono::steady_clock::now();
  }
  const int total = gfx::probe_total(probe_grid_);
  ProbeBake& bake = *probe_bake_;
  info_.probes_total = total;
  info_.probes_baked = std::min(bake.received, total);
  // 다 받았으면 프로브 텍스처를 (다시) 올린다
  if (probe_next_ >= total && bake.received >= total && !bake.uploaded) {
    bake.uploaded = true;
    const uint32_t tw = uint32_t(9 * probe_grid_.counts[0]), th = uint32_t(probe_grid_.counts[1] * probe_grid_.counts[2]);
    if (probe_tex_.id && (tw != probe_tex_w_ || th != probe_tex_h_)) {
      device.destroy_texture(probe_tex_);
      probe_tex_ = {};
    }
    if (!probe_tex_.id) {
      probe_tex_ = device.create_texture({tw, th, gpu::Format::RGBA16Float});
      probe_tex_w_ = tw;
      probe_tex_h_ = th;
    }
    const std::vector<uint16_t> half = gfx::pack_probe_texture(probe_grid_, bake.sh);
    if (probe_tex_.id && device.write_texture(probe_tex_, gpu::as_bytes(std::span<const uint16_t>(half)))) {
      probe_tex_grid_ = probe_grid_;
      probe_ready_ = true;
      if (rt_gi_ && rt_bounce_ < 2) ++rt_bounce_;
      ++info_.probe_bakes;
      info_.probe_bake_ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - probe_start_).count();
    }
  }
  info_.probes_active = probe_ready_;
  if (probe_next_ >= total) return;

  // 굽기 자원 (처음 한 번)
  const uint32_t F = uint32_t(gfx::kProbeFaceSize);
  if (!probe_face_.id) {
    probe_face_ = device.create_texture({F, F, gpu::Format::RGBA16Float});
    probe_face_depth_ = device.create_texture({F, F, gpu::Format::Depth32Float});
    probe_atlas_ = device.create_texture({6 * F, kProbeBatch * F, gpu::Format::RGBA16Float});
    probe_uniforms_ = device.create_buffer({uint64_t(kProbeBatch) * 12 * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
    probe_frame_ = device.create_buffer({sizeof(FrameLightBlock), gpu::BufferUsage::Uniform});
  }
  if (!probe_face_.id || !probe_face_depth_.id || !probe_atlas_.id || !probe_uniforms_.id || !probe_frame_.id) return;

  const int k = std::min({rt_gi_ ? kProbeBatch : std::clamp(p.per_frame, 1, kProbeBatch), total - probe_next_});
  if (rt_gi_) {
    trace_probes(device, in, s, k);
  } else {
  const auto& faces = gfx::cube_faces();
  auto face_camera = [&](const DVec3& eye, size_t f) {
    Camera c;
    c.eye = eye;
    c.target = eye + DVec3{faces[f].dir[0], faces[f].dir[1], faces[f].dir[2]};
    c.up = {float(faces[f].up[0]), float(faces[f].up[1]), float(faces[f].up[2])};
    c.fov_y = kPi / 2;
    c.near_plane = 0.05f;
    c.view_aspect = 1;
    return c;
  };
  // 유니폼: 프로브 j, 면 f마다 하늘 칸 하나 + 옮기기 칸 하나
  std::vector<uint8_t> staging(size_t(k) * 12 * gpu::kUniformAlign, 0);
  for (int j = 0; j < k; ++j) {
    const gfx::V3 pp = gfx::probe_position(probe_grid_, probe_next_ + j);
    const DVec3 eye{pp[0], pp[1], pp[2]};
    for (size_t f = 0; f < 6; ++f) {
      const Camera c = face_camera(eye, f);
      const std::vector<uint8_t> sb = sky_uniform_bytes(s, inverse(c.view_proj(1)), {0, 0, float(F), float(F)}, eye, false);
      const size_t at = (size_t(j) * 6 + f) * 2 * gpu::kUniformAlign;
      std::memcpy(staging.data() + at, sb.data(), sb.size());
      PostUniforms pu;
      pu.rect = {float(f * F), float(uint32_t(j) * F), float(F), float(F)};
      std::memcpy(staging.data() + at + gpu::kUniformAlign, &pu, sizeof pu);
    }
  }
  device.write_buffer(probe_uniforms_, 0, staging);

  auto pass1 = [&](gpu::TextureHandle target, gpu::PipelineHandle pipe, uint32_t off, gpu::TextureHandle t1,
                   gpu::TextureHandle t3, bool load, const gpu::Rect* clip, const char* label) {
    gpu::Draw d;
    d.pipeline = pipe;
    d.count = 3;
    d.uniforms = probe_uniforms_;
    d.uniform_offset = off;
    d.texture = t1;
    d.more[0] = t3;
    if (clip) {
      d.clip = true;
      d.clip_rect = *clip;
    }
    gpu::PassDesc pass;
    pass.color = target;
    pass.load = load;
    pass.label = label;
    device.render(pass, std::span<const gpu::Draw>(&d, 1));
  };
  const ExtraDraws& extra = in.probe_extra ? in.probe_extra : in.extra;
  for (int j = 0; j < k; ++j) {
    const gfx::V3 pp = gfx::probe_position(probe_grid_, probe_next_ + j);
    const DVec3 eye{pp[0], pp[1], pp[2]};
    // 이 프로브에서 본 광원·그림자 블록: 광원은 프로브 상대로, 그림자는 본 카메라의 가장 넓은 단계만 쓴다
    FrameLightBlock pb = block_;
    repack_lights(pb, in, eye);
    pb.probe0[3] = 0;  // 굽는 동안에는 프로브를 읽지 않는다 (한 번 튕긴 빛)
    pb.rt0[0] = 0;     // 래스터 굽기는 프로브 자리에서 보니 본 카메라 상대 BVH를 쓰지 않는다
    pb.refl0[0] = 0;   // 화면·평면 반사도 본 카메라 것이라 굽기에서는 끈다
    pb.refl1[2] = 0;
    pb.clip[0] = pb.clip[1] = pb.clip[2] = pb.clip[3] = 0;
    pb.rain0[2] = 0;   // 비 가림 지도는 본 카메라 둘레뿐이다
    pb.snow[3] = 0;
    pb.cloud0[2] = 0;  // 프로브는 오래 남으니 흐르는 그림자 대신 고른 어두움
    pb.wet[0] = pb.wet[1] = 0;  // 프로브 굽기는 젖음 없이 (눈 자리가 달라 웅덩이가 어긋난다)
    const int cc = std::clamp(int(pb.info[1] + 0.5f), 0, 4);
    if (cc > 0) {
      const Mat4 shift = Mat4::translation(to_float(eye - in.camera.eye));
      for (int c = 0; c < cc; ++c) pb.cascades[c] = pb.cascades[c] * shift;
      for (int c = 0; c + 1 < cc; ++c) pb.splits[c] = -1;
      pb.splits[cc - 1] = 1e9f;
    }
    device.write_buffer(probe_frame_, 0, gpu::as_bytes(pb));
    SceneLighting pl = light;
    pl.frame = probe_frame_;
    pl.probes = no_shadow_;
    pl.prev_scene = pl.planar = no_shadow_;
    pl.rays = false;
    for (size_t f = 0; f < 6; ++f) {
      const Camera c = face_camera(eye, f);
      const uint32_t off = uint32_t((size_t(j) * 6 + f) * 2) * gpu::kUniformAlign;
      CityDrawOptions co;
      co.mode = 0;
      co.city = in.city;
      co.lod = in.city_lod;
      co.target = DrawTarget::HdrPbr;
      co.light = pl;
      co.keep_depth = false;
      co.label = "prism.render/probes";
      // 면마다 90도 밖의 칸은 뺀다 (절두체만, 가리개 없이)
      probe_cull_.begin(c, 1.0f, false, 8, 8);
      co.cull = {&probe_cull_};
      std::vector<gpu::Draw> nodes;
      if (extra) nodes = extra(c, 1.0f, DrawTarget::HdrPbr, pl);
      gpu::Draw sky;
      sky.pipeline = sky_scene_;
      sky.count = 3;
      sky.uniforms = probe_uniforms_;
      sky.uniform_offset = off;
      sky.texture = atmo_lut_;
      sky.more[0] = sky_tex_.id ? sky_tex_ : no_shadow_;
      city.draw(device, probe_face_, probe_face_depth_, F, F, c, co, nodes, std::span<const gpu::Draw>(&sky, 1));
      const gpu::Rect clip{int32_t(f * F), int32_t(uint32_t(j) * F), F, F};
      pass1(probe_atlas_, copy_, off + gpu::kUniformAlign, probe_face_, {}, true, &clip, "prism.render/probes");
    }
  }
  }
  // 아틀라스를 읽어 SH로 줄인다 (웹은 나중에 부른다: 앞 굽기가 바뀌었으면 버린다)
  const std::weak_ptr<ProbeBake> weak = probe_bake_;
  const int first = probe_next_;
  device.read_texture(probe_atlas_, [weak, first, k](bool ok, std::span<const uint8_t> px) {
    const std::shared_ptr<ProbeBake> b = weak.lock();
    if (!b) return;
    const size_t fs = size_t(gfx::kProbeFaceSize), aw = 6 * fs;
    if (!ok || px.size() < aw * size_t(kProbeBatch) * fs * 8) {
      b->failed = true;
      b->received += k;
      return;
    }
    std::vector<float> rgb(6 * fs * fs * 3);
    for (int j = 0; j < k; ++j) {
      for (size_t f = 0; f < 6; ++f)
        for (size_t y = 0; y < fs; ++y)
          for (size_t x = 0; x < fs; ++x) {
            const size_t src = ((size_t(j) * fs + y) * aw + f * fs + x) * 8;
            for (size_t ch = 0; ch < 3; ++ch) {
              uint16_t h;
              std::memcpy(&h, px.data() + src + ch * 2, 2);
              const float v = gpu::from_half(h);
              rgb[((f * fs + y) * fs + x) * 3 + ch] = std::isfinite(v) ? std::max(v, 0.0f) : 0.0f;
            }
          }
      const size_t at = size_t(first + j);
      if (at < b->sh.size()) b->sh[at] = gfx::cube_irradiance_sh(rgb, int(fs));
    }
    b->received += k;
  });
  probe_next_ += k;
  info_.probes_baked = std::min(probe_bake_->received, total);
}

// ── 레이트레이싱 (C6) ──
void FrameRenderer::write_probe_fields(FrameLightBlock& b, const FrameInput& in) const {
  const gfx::ProbeGrid& g = probe_tex_grid_;
  const DVec3 o{g.origin[0], g.origin[1], g.origin[2]};
  const Vec3 rel = to_float(o - in.camera.eye);
  b.probe0[0] = rel.x;
  b.probe0[1] = rel.y;
  b.probe0[2] = rel.z;
  b.probe0[3] = 1;
  for (size_t i = 0; i < 3; ++i) {
    b.probe1[i] = float(g.counts[i]);
    b.probe2[i] = float(g.spacing[i]);
  }
  b.probe1[3] = float(in.probes.intensity);
  b.probe2[3] = float(in.probes.normal_bias);
}

void FrameRenderer::update_rt(gpu::Device& device, CityRenderer& city, const FrameInput& in,
                              const gfx::RenderSettings& s, bool on) {
  rt_on_ = on;
  rt_gi_ = on && s.rt_gi;
  info_.rt = on;
  info_.probes_rt = false;
  info_.rt_triangles = info_.rt_instances = info_.rt_meshes = info_.rt_bytes = 0;
  info_.rt_build_ms = 0;
  info_.rt_hardware = false;
  info_.rt_hardware_supported = device.ray_query();
  rt_accel_.skip_frame();
  if (!s.rt_hardware) rt_accel_.release(device);
  if (!on) {
    info_.path_samples = 0;
    return;
  }
  const auto t0 = std::chrono::steady_clock::now();
  std::vector<gfx::RtInstance> insts;
  if (in.city) city.rt_instances(in.camera, in.city_cells, insts);
  if (in.rt_instances) in.rt_instances(in.camera, insts);
  if (s.water) water_.rt_instances(in.water, in.camera, insts);
  rt_.pack(insts);
  // 아래층(마디·삼각형)은 묶음이 바뀔 때만, 위층은 프레임마다 올린다. 모자라면 1.5배로 다시 만든다.
  const bool geometry = rt_.geometry_version() != rt_uploaded_;
  for (uint32_t i = 0; i < gpu::kStorageBuffers; ++i) {
    if (i < 2 && !geometry) continue;
    const std::vector<float>& src = i == 0 ? rt_.nodes() : i == 1 ? rt_.tris() : rt_.top();
    const uint64_t bytes = src.size() * sizeof(float);
    if (bytes > rt_cap_[i] || !rt_buf_[i].id) {
      if (rt_buf_[i].id) device.destroy_buffer(rt_buf_[i]);
      rt_cap_[i] = std::max<uint64_t>(bytes + bytes / 2, 256);
      rt_buf_[i] = device.create_buffer({rt_cap_[i], gpu::BufferUsage::Storage}, gpu::as_bytes(std::span<const float>(src)));
    } else {
      const size_t from = i == 0 ? rt_.nodes_from() : i == 1 ? rt_.tris_from() : 0;  // 움직이는 메시만 바뀌었으면 뒤쪽만
      if (from < src.size())
        device.write_buffer(rt_buf_[i], from * sizeof(float), gpu::as_bytes(std::span<const float>(src).subspan(from)));
    }
  }
  rt_uploaded_ = rt_.geometry_version();
  if (s.rt_hardware) info_.rt_hardware = rt_accel_.update(device, rt_, insts);
  // 그림 아틀라스: 칸이 늘면 통째로 다시 올린다 (2048² RGBA8 밉 7단, 약 22 MB)
  if (in.rt_atlas && in.rt_atlas->version() != rt_atlas_version_ && !in.rt_atlas->levels().empty()) {
    const auto& lv = in.rt_atlas->levels();
    if (!rt_atlas_tex_.id)
      rt_atlas_tex_ = device.create_texture({gfx::RtAtlas::kSize, gfx::RtAtlas::kSize, gpu::Format::RGBA8Unorm,
                                             uint32_t(lv.size())});
    std::vector<std::span<const uint8_t>> spans;
    for (const auto& l : lv) spans.emplace_back(l);
    if (rt_atlas_tex_.id && device.upload_texture(rt_atlas_tex_, spans)) rt_atlas_version_ = in.rt_atlas->version();
  }
  const gfx::RtStats& st = rt_.stats();
  info_.rt_triangles = st.triangles;
  info_.rt_instances = st.instances;
  info_.rt_meshes = st.meshes;
  info_.rt_bytes = st.bytes;
  info_.rt_build_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  uint32_t flags = 0;
  // 레이트레이싱은 픽셀 GI를 쓴다. 픽셀 GI는 그림자 지도 칸에 GI 그림을 묶으니 해 그림자도 광선으로 한다
  if (s.sun_shadows) flags |= 1;
  if (!in.camera.ortho) flags |= 8;
  if (s.rt_reflections) flags |= 2;
  if (s.rt_ao) flags |= 4;
  if (info_.local_shadows > 0) flags |= 16;  // 점·스포트·면광 그림자 광선
  block_.rt0[0] = float(flags);
  block_.rt0[1] = float(s.rt_reflection_distance);
  block_.rt0[2] = float(s.rt_sun_angle * gfx::kPiD / 360.0);  // 지름(도) → 반각(rad)
  block_.rt0[3] = float(rt_frame_ % 64);
  block_.rt1[0] = float(s.rt_ao_radius);
  block_.rt1[1] = float(s.rt_ao_rays);
  block_.rt1[2] = float(s.rt_reflection_roughness);
  block_.rt1[3] = float(s.rt_gi_resolution);
  ++rt_frame_;
}

void FrameRenderer::trace_probes(gpu::Device& device, const FrameInput& in, const gfx::RenderSettings& s, int k) {
  const uint32_t F = uint32_t(gfx::kProbeFaceSize);
  RtPassUniforms pu;
  pu.rect = {0, 0, float(6 * F), float(kProbeBatch * F)};
  pu.sun_dir = v4(light_dir_, 0);
  pu.sun_color = v4({direct_[0] * cloud_dim_, direct_[1] * cloud_dim_, direct_[2] * cloud_dim_}, 0);
  pu.env = {float(s.env_intensity * block_.sky[0]), float(s.env_intensity * block_.sky[1]),
            float(s.env_intensity * block_.sky[2]), 0};
  // 첫 바퀴는 앞 결과를 읽지 않는다: 래스터로 구운 값이나 해가 바뀌기 전 값이 섞여 남는다
  pu.params = {0, float(F), float(rt_frame_), probe_ready_ && rt_bounce_ > 0 ? 1.0f : 0.0f};
  const auto& faces = gfx::cube_faces();
  for (size_t f = 0; f < 6; ++f) {
    pu.faces[f * 3] = v4(faces[f].dir, 0);
    pu.faces[f * 3 + 1] = v4(faces[f].right, 0);
    pu.faces[f * 3 + 2] = v4(faces[f].up, 0);
  }
  for (int j = 0; j < k; ++j) {
    const gfx::V3 pp = gfx::probe_position(probe_grid_, probe_next_ + j);
    const Vec3 rel = to_float(DVec3{pp[0], pp[1], pp[2]} - in.camera.eye);
    pu.probes[j] = {rel.x, rel.y, rel.z, 0};
  }
  device.write_buffer(rt_uniforms_, 2 * kRtSlot, gpu::as_bytes(pu));
  // 여러 번 튕김: 닿은 곳에서 앞서 구운 프로브 조도를 읽는다 (본 카메라 상대 격자)
  FrameLightBlock pb = block_;
  pb.cloud0[2] = 0;  // 프로브는 오래 남으니 흐르는 그림자 대신 고른 어두움
  if (probe_ready_) write_probe_fields(pb, in);
  device.write_buffer(probe_frame_, 0, gpu::as_bytes(pb));
  gpu::Draw d;
  d.pipeline = rt_probe_;
  d.count = 3;
  d.uniforms = rt_uniforms_;
  d.uniform_offset = 2 * kRtSlot;
  d.texture = env_;
  d.more[0] = probe_ready_ && probe_tex_.id ? probe_tex_ : no_shadow_;
  d.more[1] = d.more[2] = d.more[3] = no_shadow_;
  d.more[4] = rt_atlas_tex_.id ? rt_atlas_tex_ : no_shadow_;
  d.more[5] = no_shadow_;
  d.frame_uniforms = probe_frame_;
  for (uint32_t i = 0; i < gpu::kStorageBuffers; ++i) d.storage[i] = rt_buf_[i];
  d.accel = rt_accel_.handle();
  gpu::PassDesc pass;
  pass.color = probe_atlas_;
  pass.label = "prism.render/probes";
  device.render(pass, std::span<const gpu::Draw>(&d, 1));
}

gpu::TextureHandle FrameRenderer::render_gi(gpu::Device& device, const gfx::RenderSettings& s, const SceneLighting& light,
                                            const Mat4& view_proj, const DVec3& eye, uint32_t w, uint32_t h) {
  const uint32_t gw = std::max(1u, uint32_t(std::lround(double(w) * s.rt_gi_resolution)));
  const uint32_t gh = std::max(1u, uint32_t(std::lround(double(h) * s.rt_gi_resolution)));
  for (Target* t : {&gi_gbuf_[0], &gi_gbuf_[1], &gi_raw_, &gi_hist_[0], &gi_hist_[1], &gi_filt_[0], &gi_filt_[1]})
    if (t->w != gw || t->h != gh || !t->tex.id) {
      if (t->tex.id) device.destroy_texture(t->tex);
      t->tex = device.create_texture({gw, gh, gpu::Format::RGBA16Float});
      t->w = gw;
      t->h = gh;
      gi_valid_ = false;
      if (!t->tex.id) return {};
    }
  const int cur = gi_ping_, prev = 1 - gi_ping_;
  // 칸: 3 G-버퍼, 4 표본, 5 시간, 6·7·8 필터 (간격 1, 2, 4)
  RtPassUniforms base;
  base.inv_view_proj = inverse(view_proj);
  base.rect = {0, 0, float(gw), float(gh)};
  base.sun_dir = v4(light_dir_, 0);
  base.sun_color = v4({direct_[0] * cloud_dim_, direct_[1] * cloud_dim_, direct_[2] * cloud_dim_}, 0);
  base.env = {float(s.env_intensity * block_.sky[0]), float(s.env_intensity * block_.sky[1]),
              float(s.env_intensity * block_.sky[2]), 0};
  std::vector<uint8_t> staging(size_t(kRtSlots) * kRtSlot, 0);
  auto put = [&](uint32_t slot, const RtPassUniforms& u) { std::memcpy(staging.data() + size_t(slot) * kRtSlot, &u, sizeof u); };
  RtPassUniforms ug = base;
  put(3, ug);
  RtPassUniforms ut = base;
  ut.params = {0, 0, float(rt_frame_), probe_ready_ ? 1.0f : 0.0f};
  put(4, ut);
  RtPassUniforms um = base;
  um.params = {float(s.rt_gi_history), 0, 0, gi_valid_ ? 1.0f : 0.0f};
  for (int c = 0; c < 4; ++c)
    um.faces[c] = {gi_prev_view_proj_.m[c * 4], gi_prev_view_proj_.m[c * 4 + 1], gi_prev_view_proj_.m[c * 4 + 2],
                   gi_prev_view_proj_.m[c * 4 + 3]};
  const Vec3 move = to_float(eye - gi_prev_eye_);
  um.faces[4] = {move.x, move.y, move.z, 0};
  put(5, um);
  for (int i = 0; i < 3; ++i) {
    RtPassUniforms uf = base;
    uf.params = {0, float(1 << i), 0, 0};
    put(uint32_t(6 + i), uf);
  }
  device.write_buffer(rt_uniforms_, 3 * uint64_t(kRtSlot),
                     std::span<const uint8_t>(staging.data() + 3 * size_t(kRtSlot), 6 * size_t(kRtSlot)));
  auto pass = [&](gpu::PipelineHandle p, uint32_t slot, gpu::TextureHandle target, gpu::TextureHandle a,
                  gpu::TextureHandle b, gpu::TextureHandle c) {
    gpu::Draw d;
    d.pipeline = p;
    d.count = 3;
    d.uniforms = rt_uniforms_;
    d.uniform_offset = slot * kRtSlot;
    d.texture = env_;
    d.more[0] = light.probes;
    d.more[1] = a.id ? a : no_shadow_;
    d.more[2] = b.id ? b : no_shadow_;
    d.more[3] = c.id ? c : no_shadow_;
    d.more[4] = rt_atlas_tex_.id ? rt_atlas_tex_ : no_shadow_;
    d.more[5] = light.clouds;
    light.bind(d);
    gpu::PassDesc pd;
    pd.color = target;
    pd.label = "prism.render/rtgi";
    device.render(pd, std::span<const gpu::Draw>(&d, 1));
  };
  const gpu::TextureHandle gbuf = gi_gbuf_[cur].tex;
  pass(gi_gbuf_p_, 3, gbuf, {}, {}, {});
  pass(gi_trace_p_, 4, gi_raw_.tex, gbuf, {}, {});
  pass(gi_temporal_p_, 5, gi_hist_[cur].tex, gi_raw_.tex, gi_hist_[prev].tex, gi_gbuf_[prev].tex);
  pass(gi_filter_p_, 6, gi_filt_[0].tex, gi_hist_[cur].tex, {}, gbuf);
  pass(gi_filter_p_, 7, gi_filt_[1].tex, gi_filt_[0].tex, {}, gbuf);
  pass(gi_filter_p_, 8, gi_filt_[0].tex, gi_filt_[1].tex, {}, gbuf);
  gi_prev_view_proj_ = view_proj;
  gi_prev_eye_ = eye;
  gi_valid_ = true;
  gi_ping_ = prev;
  info_.gi_width = gw;
  info_.gi_height = gh;
  return gi_filt_[0].tex;
}

}  // namespace prism::scene
