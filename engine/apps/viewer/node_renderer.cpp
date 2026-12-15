#include "node_renderer.hpp"

#include <algorithm>
#include <cstring>

#include "prism/editor/geometry.hpp"
#include "prism/editor/mesh.hpp"

namespace prism::viewer {

using editor::Json;
using editor::Node;

namespace {
gpu::PipelineHandle node_pipeline(gpu::Device& device, const gpu::ShaderBlob* shader, scene::DrawTarget target) {
  gpu::PipelineDesc pd = scene::mesh_pipeline_desc(shader, target);
  pd.cull = gpu::CullMode::None;  // 거울 크기(음수)도 보이게
  return device.create_pipeline(pd);
}

Vec4 vec3_of(const Json& j, Vec4 fallback) {
  if (j.is_arr() && j.size() == 3)
    return {float(j[0].as_num()), float(j[1].as_num()), float(j[2].as_num()), fallback.w};
  return fallback;
}
}  // namespace

bool NodeRenderer::init(gpu::Device& device, std::string* error) {
  pipeline_ = node_pipeline(device, nullptr, scene::DrawTarget::Ldr);
  hdr_classic_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrClassic);
  hdr_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr);
  if (!pipeline_.id || !hdr_classic_.id || !hdr_pbr_.id) {
    if (error) *error = "노드 파이프라인: " + device.last_error();
    return false;
  }
  return true;
}

bool NodeRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader,
                              std::string* error) {
  if (name == "pbr") {
    const gpu::PipelineHandle p = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr);
    if (!p.id) {
      if (error) *error = device.last_error();
      return false;
    }
    hdr_pbr_ = p;
    return true;
  }
  const gpu::PipelineHandle a = node_pipeline(device, &shader, scene::DrawTarget::Ldr);
  const gpu::PipelineHandle b = a.id ? node_pipeline(device, &shader, scene::DrawTarget::HdrClassic) : a;
  if (!a.id || !b.id) {
    if (error) *error = device.last_error();
    return false;
  }
  pipeline_ = a;
  hdr_classic_ = b;
  return true;
}

void NodeRenderer::shutdown(gpu::Device& device) {
  for (auto& [name, s] : shapes_)
    if (s.vertices.id) device.destroy_buffer(s.vertices);
  shapes_.clear();
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  uniforms_ = {};
  capacity_ = 0;
  pipeline_ = hdr_classic_ = hdr_pbr_ = {};  // 파이프라인은 장치가 끝날 때 함께 지운다
}

const NodeRenderer::Shape* NodeRenderer::shape(gpu::Device& device, const std::string& name) {
  // 아직 못 읽은 메시 에셋은 상자로 그리고 기억하지 않는다 (나중에 폴더가 열리면 진짜 모양)
  if (name.starts_with("asset:") && !shapes_.count(name) && !editor::mesh_store().resolve(name.substr(6)))
    return shape(device, "box");
  auto it = shapes_.find(name);
  if (it != shapes_.end()) return it->second.vertices.id ? &it->second : nullptr;
  const editor::Primitive& p = editor::primitive(name);
  std::vector<scene::CityVertex> v;
  v.reserve(p.positions.size());
  for (size_t i = 0; i < p.positions.size(); ++i) {
    const DVec3 q = p.positions[i];
    const DVec3 n = i < p.normals.size() ? p.normals[i] : DVec3{0, 1, 0};
    const DVec3 c = i < p.colors.size() ? p.colors[i] : DVec3{1, 1, 1};
    v.push_back({float(q.x), float(q.y), float(q.z), float(n.x), float(n.y), float(n.z), float(c.x), float(c.y), float(c.z)});
  }
  Shape s;
  s.vertex_colors = !p.colors.empty();
  if (!v.empty()) {
    s.vertices = device.create_buffer({v.size() * sizeof(scene::CityVertex), gpu::BufferUsage::Vertex},
                                      gpu::as_bytes(std::span<const scene::CityVertex>(v)));
    s.count = uint32_t(v.size());
  }
  auto& slot = shapes_[name] = s;
  return slot.vertices.id ? &slot : nullptr;
}

std::vector<gpu::Draw> NodeRenderer::prepare(gpu::Device& device, const editor::Scene& scene, const Camera& camera,
                                             float aspect, const NodeDrawOptions& options) {
  std::vector<gpu::Draw> draws;
  const gpu::PipelineHandle pipeline = options.target == scene::DrawTarget::HdrPbr       ? hdr_pbr_
                                       : options.target == scene::DrawTarget::HdrClassic ? hdr_classic_
                                                                                         : pipeline_;
  if (!pipeline.id) return draws;
  struct Item {
    const Shape* shape;
    scene::MeshUniforms u;
  };
  std::vector<Item> items;
  const Mat4 view_proj = camera.view_proj(aspect);
  for (auto& [id, node] : scene.nodes()) {
    if (options.visible && !options.visible(id)) continue;
    const std::string name = editor::node_shape(node);
    if (name.empty()) continue;
    const Shape* s = shape(device, name);
    if (!s) continue;
    const xf::Affine w = editor::node_world(scene, id) * editor::shape_local(node);
    Mat4 local = Mat4::identity();
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) local.at(r, c) = float(w.l.m[r][c]);
    scene::MeshUniforms u{};
    u.view_proj = view_proj;
    u.model = camera.model_relative(options.origin + w.t, local);
    u.sun_dir = options.light.sun_dir;
    u.sun_color = options.light.sun_color;
    // 메시는 그 색, 광원은 빛 색으로 빛 없이, 카메라는 회색으로 빛 없이
    Vec4 tint{0.8f, 0.8f, 0.8f, 0.6f};
    int mode = options.mode;
    const Json* color = nullptr;
    if (node.components["mesh"].is_obj()) {
      const Json& m = node.components["mesh"];
      color = &m["color"];
      // 재질 값 (없으면 거칠기 0.5 비금속). 재질 편집(C2b)이 같은 키를 쓴다.
      u.material = {float(m["roughness"].is_num() ? m["roughness"].as_num() : 0.5),
                    float(m["metallic"].is_num() ? m["metallic"].as_num() : 0.0), 0.5f, 0};
      u.emissive = vec3_of(m["emissive"], {0, 0, 0, 0});
    } else if (node.components["light"].is_obj()) {
      color = &node.components["light"]["color"];
      mode = mode == 2 || mode == 3 ? mode : 1;
    } else {
      tint = {0.55f, 0.6f, 0.7f, 0.6f};
      mode = mode == 2 || mode == 3 ? mode : 1;
    }
    if (color && color->is_arr() && color->size() == 3)
      tint = {float((*color)[0].as_num()), float((*color)[1].as_num()), float((*color)[2].as_num()), 0.6f};
    u.tint = tint;
    u.params = {float(mode), s->vertex_colors ? 0.0f : 1.0f, 0, 0};
    items.push_back({s, u});
  }
  if (items.empty()) return draws;
  if (items.size() > capacity_) {
    if (uniforms_.id) device.destroy_buffer(uniforms_);
    capacity_ = std::max<size_t>(items.size() * 2, 64);
    uniforms_ = device.create_buffer({capacity_ * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
    if (!uniforms_.id) {
      capacity_ = 0;
      return draws;
    }
  }
  staging_.assign(items.size() * gpu::kUniformAlign, 0);
  for (size_t i = 0; i < items.size(); ++i) {
    std::memcpy(staging_.data() + i * gpu::kUniformAlign, &items[i].u, sizeof(scene::MeshUniforms));
    gpu::Draw d;
    d.pipeline = pipeline;
    if (options.target == scene::DrawTarget::HdrPbr) {
      d.texture = options.light.env;
      d.more[0] = options.light.dfg;
    }
    d.vertices = items[i].shape->vertices;
    d.count = items[i].shape->count;
    d.uniforms = uniforms_;
    d.uniform_offset = uint32_t(i * gpu::kUniformAlign);
    d.clip = options.clip;
    d.clip_rect = options.clip_rect;
    draws.push_back(d);
  }
  device.write_buffer(uniforms_, 0, std::span<const uint8_t>(staging_));
  return draws;
}

}  // namespace prism::viewer
