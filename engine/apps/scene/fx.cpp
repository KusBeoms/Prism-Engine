#include "fx.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct FxUniformBlock {
  Mat4 inv_view_proj;
  Vec4 haze;
  Vec4 spheres[kMaxHotSpheres];
  Vec4 screen;
};
static_assert(sizeof(FxUniformBlock) <= gpu::kUniformAlign);

struct FxFrameBlock {
  Mat4 view_proj;
  Vec4 info;
  Vec4 decals[kMaxDrawnFxDecals * 3];
};
static_assert(sizeof(FxFrameBlock) <= gpu::kMaxFrameUniform);

using D3 = std::array<double, 3>;
D3 norm3(D3 a) {
  const double l = std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
  return l > 1e-12 ? D3{a[0] / l, a[1] / l, a[2] / l} : D3{0, 1, 0};
}
D3 cross3(D3 a, D3 b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }

}  // namespace

bool FxRenderer::init(gpu::Device& device, std::string* error) {
  uniforms_ = device.create_buffer({gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  frame_ = device.create_buffer({sizeof(FxFrameBlock), gpu::BufferUsage::Uniform});
  if (!uniforms_.id || !frame_.id) {
    if (error) *error = "효과 유니폼: " + device.last_error();
    return false;
  }
  return set_shader(device, shaders::fx, error);
}

void FxRenderer::shutdown(gpu::Device& device) {
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  if (frame_.id) device.destroy_buffer(frame_);
  uniforms_ = frame_ = {};
}

bool FxRenderer::set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.color_format = gpu::Format::RGBA16Float;
  pd.uniform_size = sizeof(FxUniformBlock);
  pd.textures = 1;
  pd.frame_uniform_size = sizeof(FxFrameBlock);
  pd.depth_write = false;
  pd.cull = gpu::CullMode::Back;  // 상자를 안쪽으로 감아 먼 면만 남는다
  pd.blend_mode = gpu::Blend::Over;
  const gpu::PipelineHandle decal = device.create_pipeline(pd);
  pd.vertex_entry = "vs_full";
  pd.fragment_entry = "fs_haze";
  pd.cull = gpu::CullMode::None;
  pd.blend_mode = gpu::Blend::Off;
  const gpu::PipelineHandle haze = decal.id ? device.create_pipeline(pd) : gpu::PipelineHandle{};
  if (!decal.id || !haze.id) {
    if (error) *error = "효과 파이프라인: " + device.last_error();
    return false;
  }
  decal_ = decal;
  haze_ = haze;
  return true;
}

int FxRenderer::draw_decals(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle scene_copy, uint32_t w,
                            uint32_t h, const Camera& cam, const Mat4& view_proj, const FxFrameInput& in) {
  if (!decal_.id || in.decals.empty()) return 0;
  // 가까운 것부터 (300 m 넘으면 뺀다)
  std::vector<std::pair<double, const FxDecalDraw*>> order;
  order.reserve(in.decals.size());
  for (const FxDecalDraw& d : in.decals) {
    const double dx = d.position[0] - cam.eye.x, dy = d.position[1] - cam.eye.y, dz = d.position[2] - cam.eye.z;
    const double dist = std::sqrt(dx * dx + dy * dy + dz * dz) - d.size;
    if (dist < 300 && d.alpha > 0.002) order.push_back({dist, &d});
  }
  if (order.empty()) return 0;
  const size_t n = std::min<size_t>(order.size(), kMaxDrawnFxDecals);
  std::partial_sort(order.begin(), order.begin() + ptrdiff_t(n), order.end(),
                    [](const auto& a, const auto& b) { return a.first < b.first; });
  FxFrameBlock fb{};
  fb.view_proj = view_proj;
  fb.info = {float(n), 0, float(w), float(h)};
  for (size_t i = 0; i < n; ++i) {
    const FxDecalDraw& d = *order[i].second;
    const D3 nn = norm3(d.normal);
    D3 t = norm3(cross3(nn, std::abs(nn[1]) < 0.9 ? D3{0, 1, 0} : D3{1, 0, 0}));
    const D3 b = cross3(nn, t);
    const double a = d.angle * 3.14159265358979 / 180, ca = std::cos(a), sa = std::sin(a);
    t = {t[0] * ca + b[0] * sa, t[1] * ca + b[1] * sa, t[2] * ca + b[2] * sa};
    fb.decals[i * 3] = {float(d.position[0] - cam.eye.x), float(d.position[1] - cam.eye.y), float(d.position[2] - cam.eye.z),
                        float(d.size * 0.5)};
    fb.decals[i * 3 + 1] = {float(t[0]), float(t[1]), float(t[2]), float(std::clamp(d.kind, 0, 5))};
    fb.decals[i * 3 + 2] = {float(nn[0]), float(nn[1]), float(nn[2]), float(std::clamp(d.alpha, 0.0, 1.0))};
  }
  device.write_buffer(frame_, 0, gpu::as_bytes(fb));
  gpu::Draw dr;
  dr.pipeline = decal_;
  dr.count = uint32_t(n * 36);
  dr.uniforms = uniforms_;
  dr.uniform_offset = 0;
  dr.texture = scene_copy;
  dr.frame_uniforms = frame_;
  gpu::PassDesc pass;
  pass.color = color;
  pass.load = true;
  pass.label = "prism.fx/decals";
  device.render(pass, std::span<const gpu::Draw>(&dr, 1));
  return int(n);
}

bool FxRenderer::draw_haze(gpu::Device& device, gpu::TextureHandle color, gpu::TextureHandle scene_copy, uint32_t w,
                           uint32_t h, const Camera& cam, const Mat4& inv_view_proj, const FxFrameInput& in) {
  if (!haze_.id || !haze_wanted(in)) return false;
  FxUniformBlock ub{};
  ub.inv_view_proj = inv_view_proj;
  int count = 0;
  for (const auto& s : in.hot) {
    if (count >= kMaxHotSpheres) break;
    ub.spheres[count++] = {float(s[0] - cam.eye.x), float(s[1] - cam.eye.y), float(s[2] - cam.eye.z), float(s[3])};
  }
  ub.haze = {float(std::clamp(in.ground_haze, 0.0, 1.0)), float(std::fmod(in.time, 3600.0)), float(count),
             float(std::max(2.0, double(h) / 270.0))};
  ub.screen = {float(w), float(h), 0, 0};
  device.write_buffer(uniforms_, 0, gpu::as_bytes(ub));
  // 프레임 블록은 읽지 않지만 묶여 있어야 한다 (지난 자국 값 그대로)
  gpu::Draw dr;
  dr.pipeline = haze_;
  dr.count = 3;
  dr.uniforms = uniforms_;
  dr.uniform_offset = 0;
  dr.texture = scene_copy;
  dr.frame_uniforms = frame_;
  gpu::PassDesc pass;
  pass.color = color;
  pass.label = "prism.fx/haze";
  device.render(pass, std::span<const gpu::Draw>(&dr, 1));
  return true;
}

}  // namespace prism::scene
