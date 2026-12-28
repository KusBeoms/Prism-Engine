#include "outline.hpp"

#include <algorithm>
#include <cmath>
#include <span>

#include "city_renderer.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::scene {
namespace {

struct FrameBlock {
  Mat4 view_proj;
  Vec4 screen, wind, eye;
};

struct EdgeBlock {
  Vec4 hover, picked, active;
  Vec4 rect;
  Vec4 look;
};
static_assert(sizeof(EdgeBlock) <= gpu::kUniformAlign);

constexpr float kOutside = 2.0f;   // 바깥 선 두께 (논리 픽셀)
constexpr float kBetween = 0.5f;    // 맞닿은 부품 사이 선의 반 두께
constexpr float kRing = 7.0f;       // 빽빽함을 재는 고리 반지름
constexpr float kCrowded = 0.22f;   // 빽빽한 곳에 남기는 진하기
constexpr float kDistSlack = 0.0015f;  // half float 거리의 오차 (2^-11)보다 조금 넉넉하게

}  // namespace

bool OutlineRenderer::init(gpu::Device& device, std::string* error) {
  frame_ = device.create_buffer({sizeof(FrameBlock), gpu::BufferUsage::Uniform});
  edge_block_ = device.create_buffer({gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  if (!frame_.id || !edge_block_.id) {
    if (error) *error = "테두리 유니폼: " + device.last_error();
    return false;
  }
  return set_shader(device, shaders::outline, error);
}

void OutlineRenderer::shutdown(gpu::Device& device) {
  for (gpu::BufferHandle* b : {&frame_, &edge_block_}) {
    if (b->id) device.destroy_buffer(*b);
    *b = {};
  }
  for (gpu::TextureHandle* t : {&ids_, &depth_}) {
    if (t->id) device.destroy_texture(*t);
    *t = {};
  }
  w_ = h_ = 0;
  valid_ = false;
}

bool OutlineRenderer::set_shader(gpu::Device& device, const gpu::ShaderBlob& shader, std::string* error) {
  gpu::PipelineDesc pd;
  pd.shader = &shader;
  pd.fragment_entry = "fs_id";
  pd.color_format = gpu::Format::RGBA8Unorm;
  pd.depth_format = gpu::Format::Depth32Float;
  pd.vertex.stride = 44;  // node_renderer.cpp의 NodeVertex
  pd.vertex.attribute_count = 2;
  pd.vertex.attributes[0] = {0, gpu::VertexFormat::Float32x3, 0};
  pd.vertex.attributes[1] = {1, gpu::VertexFormat::Float32x2, 36};
  pd.uniform_size = sizeof(OutlinePart);
  pd.textures = 2;
  pd.repeat = true;
  pd.frame_uniform_size = sizeof(FrameBlock);
  pd.storage = true;
  const gpu::PipelineHandle part = device.create_pipeline(pd);
  pd.vertex_entry = "vs_instanced";
  pd.instance = instance_layout();
  const gpu::PipelineHandle instanced = part.id ? device.create_pipeline(pd) : part;
  gpu::PipelineDesc ed;
  ed.shader = &shader;
  ed.vertex_entry = "vs_full";
  ed.fragment_entry = "fs_edge";
  ed.color_format = gpu::Format::RGBA8Unorm;
  ed.uniform_size = sizeof(EdgeBlock);
  ed.textures = 1;
  ed.depth_write = false;
  ed.blend_mode = gpu::Blend::Alpha;
  const gpu::PipelineHandle edge = instanced.id ? device.create_pipeline(ed) : instanced;
  if (!edge.id) {
    if (error) *error = "테두리 파이프라인: " + device.last_error();
    return false;
  }
  part_ = part;
  instanced_ = instanced;
  edge_ = edge;
  valid_ = false;
  return true;
}

void OutlineRenderer::mask(gpu::Device& device, const OutlineInput& in, const Camera& camera, float aspect, uint32_t w, uint32_t h,
                           gpu::TextureHandle scene, bool pbr, uint32_t scene_w, uint32_t scene_h, const float wind[4], const float eye[4]) {
  if (!in.parts || !part_.id || !w || !h || !scene.id) {
    valid_ = false;
    draws_ = 0;
    return;
  }
  Camera flat = camera;  // 뷰 크기 그림에 그리므로 NDC 옮기기는 뺀다 (frame.cpp와 같이)
  flat.view_aspect = aspect;
  flat.ndc_sx = flat.ndc_sy = 1;
  flat.ndc_tx = flat.ndc_ty = 0;
  const Mat4 view_proj = flat.view_proj(aspect);
  if (valid_ && !in.moving && w == w_ && h == h_ && in.key == seen_key_ && scene.id == seen_scene_ && camera.eye == seen_eye_ &&
      std::equal(seen_view_.begin(), seen_view_.end(), std::begin(view_proj.m)))
    return;
  OutlineView v;
  v.camera = flat;
  v.aspect = aspect;
  v.pbr = pbr;
  v.part = part_;
  v.instanced = instanced_;
  v.scene = scene;
  v.frame = frame_;
  const OutlineDraws parts = in.parts(v);
  draws_ = int(parts.draws.size());
  bounds_ = parts.bounds;
  if (parts.draws.empty()) {  // 고른 것이 화면에 없다: 그림 자리도 만들지 않는다
    valid_ = false;
    return;
  }
  if (w != w_ || h != h_ || !ids_.id || !depth_.id) {
    if (ids_.id) device.destroy_texture(ids_);
    if (depth_.id) device.destroy_texture(depth_);
    ids_ = device.create_texture({w, h, gpu::Format::RGBA8Unorm});
    depth_ = device.create_texture({w, h, gpu::Format::Depth32Float});
    w_ = w;
    h_ = h;
    if (!ids_.id || !depth_.id) {
      draws_ = 0;
      valid_ = false;
      return;
    }
  }
  FrameBlock fb;
  fb.view_proj = view_proj;
  fb.screen = {float(scene_w) / float(w), float(scene_h) / float(h), kDistSlack, 0};
  fb.wind = {wind[0], wind[1], wind[2], wind[3]};
  fb.eye = {eye[0], eye[1], eye[2], 0};
  device.write_buffer(frame_, 0, gpu::as_bytes(fb));
  gpu::PassDesc pass;
  pass.color = ids_;
  pass.depth = depth_;
  pass.clear[3] = 0;
  pass.label = "prism.editor/outline";
  device.render(pass, parts.draws);
  ++masks_;
  valid_ = parts.still;
  seen_key_ = in.key;
  seen_scene_ = scene.id;
  seen_eye_ = camera.eye;
  std::copy(std::begin(view_proj.m), std::end(view_proj.m), seen_view_.begin());
}

void OutlineRenderer::compose(gpu::Device& device, const OutlineInput& in, gpu::TextureHandle output, const gpu::Rect& view) {
  if (!in.parts || draws_ == 0 || view.width != w_ || view.height != h_) return;
  const float k = std::clamp(in.scale, 0.5f, 4.0f);
  EdgeBlock e;
  e.hover = in.colors[0];
  e.picked = in.colors[1];
  e.active = in.colors[2];
  e.rect = {float(view.x), float(view.y), float(view.width), float(view.height)};
  e.look = {kOutside * k, kBetween * k, kRing * k, kCrowded};
  device.write_buffer(edge_block_, 0, gpu::as_bytes(e));
  // 고른 것이 있는 자리에 선 두께만큼 더한 사각형 안에서만 (작은 것 하나를 골랐을 때 화면 전체를 훑지 않는다)
  const int pad = int(std::ceil(kOutside * k)) + 1, vw = int(view.width), vh = int(view.height);
  const auto px = [](float ndc, int size) { return int((std::clamp(ndc, -1.0f, 1.0f) * 0.5f + 0.5f) * float(size)); };
  const int x0 = std::max(0, px(bounds_.x, vw) - pad), x1 = std::min(vw, px(bounds_.z, vw) + 1 + pad);
  const int y0 = std::max(0, px(-bounds_.w, vh) - pad), y1 = std::min(vh, px(-bounds_.y, vh) + 1 + pad);
  if (x1 <= x0 || y1 <= y0) return;
  gpu::Draw d;
  d.pipeline = edge_;
  d.count = 3;
  d.uniforms = edge_block_;
  d.texture = ids_;
  d.clip = true;
  d.clip_rect = {view.x + x0, view.y + y0, uint32_t(x1 - x0), uint32_t(y1 - y0)};
  gpu::PassDesc pass;
  pass.color = output;
  pass.load = true;
  pass.label = "prism.editor/outline";
  device.render(pass, std::span<const gpu::Draw>(&d, 1));
}

}  // namespace prism::scene
