#include "node_renderer.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <unordered_map>

#include "prism/editor/anim.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mirrors.hpp"
#include "prism/editor/mesh.hpp"
#include "prism/editor/simplify.hpp"
#include "prism/gfx/blend_order.hpp"
#include "prism/image/image.hpp"
#include "prism/shaders/prism_shaders.hpp"

namespace prism::viewer {

using editor::Json;
using editor::Node;

namespace {

// 노드 정점: 도시 정점(위치·법선·색) 뒤에 UV
struct NodeVertex {
  float px, py, pz;
  float nx, ny, nz;
  float r, g, b;
  float u, v;
};
static_assert(sizeof(NodeVertex) == 44);

// PBR 노드 유니폼: 메시 유니폼 뒤에 그림 칸
struct NodeUniforms {
  scene::MeshUniforms mesh;
  Vec4 maps{0, 0, 1, 0};  // x 바탕색 그림, y 법선 그림, z 법선 세기, w 오려 내기 문턱 (반투명은 자르는 수면 높이, 카메라 상대)
  Vec4 uv{1, 1, 0, 0};    // xy 되풀이, z 가림(AO) 그림 세기, w 반투명·유리의 비트 (kFogSelf …)
};
static_assert(sizeof(NodeUniforms) == gpu::kUniformAlign);
// uv.w의 비트 (material.wgsl의 blend_bits)
constexpr float kFogSelf = 1;     // 안개 패스 뒤에 그린다: 안개를 스스로 섞는다
constexpr float kAboveWater = 2;  // 수면(maps.w) 위만
constexpr float kBelowWater = 4;  // 수면 아래만

// over: 이미 그린 깊이 위에 겹쳐 그리는 진입점. main: 겹치지 않고 그리는 진입점 (기본 fs_main)
gpu::PipelineHandle node_pipeline(gpu::Device& device, const gpu::ShaderBlob* shader, scene::DrawTarget target,
                                  const char* over = nullptr, bool instanced = false, const char* main = nullptr) {
  const bool pbr = target == scene::DrawTarget::HdrPbr;
  gpu::PipelineDesc pd = scene::mesh_pipeline_desc(shader ? shader : pbr ? &shaders::material : nullptr, target);
  if (main) pd.fragment_entry = main;
  if (over) {
    // 데칼(fs_decal)은 표면 바로 위에 띄운 조각을, 반투명(fs_blend)과 유리(fs_tint·fs_glass·fs_refract)는 그 면을 섞는다. 깊이는 보기만 하고 쓰지 않으며, 대상 알파(거리)는 그대로 둔다.
    pd.fragment_entry = over;
    pd.depth_write = false;
    pd.depth_compare = gpu::CompareOp::GreaterEqual;
    pd.blend_mode = gpu::Blend::Over;
  }
  if (over && !std::strcmp(over, "fs_tint")) {
    pd.blend_mode = gpu::Blend::Multiply;
  } else if (over && (!std::strcmp(over, "fs_glass") || !std::strcmp(over, "fs_glass_snow"))) {
    pd.blend_mode = gpu::Blend::Add;
  } else if (over && (!std::strcmp(over, "fs_refract") || !std::strcmp(over, "fs_refract_snow"))) {
    pd.depth_write = true;  // 덮어 그리니 가장 가까운 유리가 남아야 한다
    pd.depth_compare = gpu::CompareOp::Greater;
  }
  if (over && !std::strcmp(over, "fs_depth")) {
    pd.depth_write = true;
    pd.depth_compare = gpu::CompareOp::Greater;
    pd.blend_mode = gpu::Blend::Off;
  } else if (over && (!std::strcmp(over, "fs_main") || !std::strcmp(over, "fs_snow"))) {
    pd.blend_mode = gpu::Blend::Off;
  }
  pd.cull = gpu::CullMode::None;  // 거울 크기(음수)도 보이게
  pd.vertex.stride = sizeof(NodeVertex);
  if (pbr) {
    pd.vertex.attribute_count = 4;
    pd.vertex.attributes[3] = {3, gpu::VertexFormat::Float32x2, offsetof(NodeVertex, u)};
    pd.textures = 12;  // 17 거칠기·AO·금속도 그림 (굴절하는 유리는 뒤 장면), 1 환경, 3 DFG, 4 바탕색 그림, 5 법선 그림, 6 그림자 아틀라스, 7 프로브, 12 앞 장면, 13 평면 반사, 14 구름 그림자, 15 비 가림, 16 광선 그림 아틀라스
    pd.frame_uniform_size = sizeof(scene::FrameLightBlock);  // 8 광원·그림자 단계
    pd.storage = true;  // 9~11 레이트레이싱 BVH (C6)
    pd.repeat = true;
    pd.uniform_size = sizeof(NodeUniforms);
    if (instanced) {
      pd.vertex_entry = "vs_instanced";
      pd.instance = scene::instance_layout();
    }
  }
  return device.create_pipeline(pd);
}

bool same_mats(const std::vector<xf::Affine>& a, const std::vector<xf::Affine>& b) {
  return a.size() == b.size() && !a.empty() && std::equal(a.begin(), a.end(), b.begin(), [](const xf::Affine& x, const xf::Affine& y) {
    return x.t == y.t && std::memcmp(x.l.m, y.l.m, sizeof x.l.m) == 0;
  });
}

// 뼈 행렬로 구운 꼭짓점 자리 (삼각형 차례, 광선 추적용). skin.wgsl과 같은 셈이다
bool skin_corners(const std::string& asset, const std::vector<xf::Affine>& mats, const std::vector<float>& morph, std::vector<std::array<float, 3>>& out) {
  const editor::MeshAsset* a = editor::mesh_store().resolve(asset);
  if (!a || (!a->data.skinned() && a->data.morphs.empty())) return false;
  const editor::MeshData& d = a->data;
  static std::vector<std::array<float, 3>> faced;
  const std::vector<std::array<float, 3>>* rest = &d.positions;
  if (!morph.empty()) {
    faced = d.positions;
    d.apply_morphs(morph, &faced, nullptr);
    rest = &faced;
  }
  if (!d.skinned()) {
    out.clear();
    out.reserve(d.indices.size());
    for (const auto& s : d.subs)
      for (uint32_t i = 0; i + 2 < s.count; i += 3)
        for (uint32_t k = 0; k < 3; ++k) out.push_back((*rest)[d.indices[s.first + i + k]]);
    return true;
  }
  static std::vector<std::array<float, 12>> rows;
  static std::vector<std::array<float, 3>> at;
  rows.resize(mats.size());
  for (size_t j = 0; j < mats.size(); ++j)
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) rows[j][size_t(r * 4 + c)] = float(mats[j].l.m[r][c]);
      rows[j][size_t(r * 4 + 3)] = float(xf::get(mats[j].t, r));
    }
  at.resize(d.positions.size());
  for (size_t v = 0; v < at.size(); ++v) {
    std::array<float, 12> m{};
    float sum = 0;
    for (size_t k = 0; k < 4; ++k) {
      const float w = d.weights[v][k];
      const size_t j = d.joints[v][k];
      if (w <= 0 || j >= rows.size()) continue;
      for (size_t i = 0; i < 12; ++i) m[i] += rows[j][i] * w;
      sum += w;
    }
    const std::array<float, 3>& p = (*rest)[v];
    if (sum <= 1e-6f) {
      at[v] = p;
      continue;
    }
    const float s = 1 / sum;
    for (size_t r = 0; r < 3; ++r) at[v][r] = (m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3]) * s;
  }
  out.clear();
  out.reserve(d.indices.size());
  for (const auto& s : d.subs)  // mesh_primitive와 같은 차례
    for (uint32_t i = 0; i + 2 < s.count; i += 3)
      for (uint32_t k = 0; k < 3; ++k) out.push_back(at[d.indices[s.first + i + k]]);
  return true;
}

gpu::PipelineHandle skin_pipeline(gpu::Device& device, const gpu::ShaderBlob* shader) {
  gpu::ComputePipelineDesc d;
  d.shader = shader ? shader : &shaders::skin;
  d.uniform_size = 16;
  d.buffers = 4;
  return device.create_compute_pipeline(d);
}

Vec4 vec3_of(const Json& j, Vec4 fallback) {
  if (j.is_arr() && j.size() == 3)
    return {float(j[0].as_num()), float(j[1].as_num()), float(j[2].as_num()), fallback.w};
  return fallback;
}

// 재질의 가림·거칠기·금속도 그림 열쇠 (없으면 빈 글)
std::string material_orm(editor::MaterialStore& mats, const editor::Material& m) {
  const std::string ao = m.ao_strength > 0 ? mats.map_path(m, m.ao_map) : std::string();
  const std::string rough = m.roughness_map == m.ao_map && !ao.empty() ? ao : mats.map_path(m, m.roughness_map);
  const std::string metal = m.metallic_map == m.roughness_map ? rough : mats.map_path(m, m.metallic_map);
  return orm_files(ao, rough, metal);
}

}  // namespace

Vec4 lod_color(int level) {
  static const Vec4 kColors[] = {{0.25f, 0.8f, 0.3f, 0.6f}, {0.95f, 0.85f, 0.2f, 0.6f}, {0.95f, 0.5f, 0.15f, 0.6f},
                                 {0.9f, 0.2f, 0.2f, 0.6f}};
  return kColors[std::clamp(level, 0, 3)];
}

bool NodeRenderer::init(gpu::Device& device, std::string* error) {
  pipeline_ = node_pipeline(device, nullptr, scene::DrawTarget::Ldr);
  hdr_classic_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrClassic);
  hdr_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr);
  if (!pipeline_.id || !hdr_classic_.id || !hdr_pbr_.id) {
    if (error) *error = "노드 파이프라인: " + device.last_error();
    return false;
  }
  decal_ldr_ = node_pipeline(device, nullptr, scene::DrawTarget::Ldr, "fs_decal");
  decal_classic_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrClassic, "fs_decal");
  decal_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_decal");
  glass_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_glass");
  tint_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_tint");
  depth_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_depth");
  visible_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_main");
  inst_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, nullptr, true);
  inst_depth_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_depth", true);
  inst_visible_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_main", true);
  if (!decal_ldr_.id || !decal_classic_.id || !decal_pbr_.id || !glass_pbr_.id || !tint_pbr_.id || !depth_pbr_.id || !visible_pbr_.id ||
      !inst_pbr_.id || !inst_depth_pbr_.id || !inst_visible_pbr_.id) {
    if (error) *error = "데칼·유리 파이프라인: " + device.last_error();
    return false;
  }
  if (!make_raster(device, nullptr)) {
    if (error) *error = "래스터 재질 파이프라인: " + device.last_error();
    return false;
  }
  skin_pipeline_ = skin_pipeline(device, nullptr);
  if (!skin_pipeline_.id) {
    if (error) *error = "뼈대 메시 파이프라인: " + device.last_error();
    return false;
  }
  return true;
}

bool NodeRenderer::set_shader(gpu::Device& device, const std::string& name, const gpu::ShaderBlob& shader,
                              std::string* error) {
  if (name == "skin") {
    const gpu::PipelineHandle p = skin_pipeline(device, &shader);
    if (!p.id) {
      if (error) *error = device.last_error();
      return false;
    }
    skin_pipeline_ = p;
    for (auto& [id, s] : skins_) s.last.clear();
    skins_seen_ = ~0ull;
    return true;
  }
  if (name == "pbr") return true;  // 노드는 material 셰이더를 쓴다
  if (name == "material") {
    const gpu::PipelineHandle p = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr);
    if (!p.id) {
      if (error) *error = device.last_error();
      return false;
    }
    // 고친 셰이더에 vs_instanced가 없으면 묶기를 쓰지 않는다
    inst_pbr_ = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, nullptr, true);
    inst_depth_pbr_ = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_depth", true);
    inst_visible_pbr_ = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_main", true);
    hdr_pbr_ = p;
    // 깊이 먼저는 둘을 같이 바꾼다. 고친 셰이더에 fs_depth가 없으면 깊이 먼저를 쓰지 않는다
    depth_pbr_ = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_depth");
    visible_pbr_ = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_main");
    // 고친 셰이더에 fs_decal이 없으면 데칼은 앞의 것을 그대로 쓴다
    if (const gpu::PipelineHandle d = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_decal"); d.id) decal_pbr_ = d;
    if (const gpu::PipelineHandle g = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_glass"); g.id) glass_pbr_ = g;
    if (const gpu::PipelineHandle g = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_tint"); g.id) tint_pbr_ = g;
    if (refract_pbr_.id)
      if (const gpu::PipelineHandle g = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_refract"); g.id) refract_pbr_ = g;
    if (blend_pbr_.id)
      if (const gpu::PipelineHandle b = node_pipeline(device, &shader, scene::DrawTarget::HdrPbr, "fs_blend"); b.id) blend_pbr_ = b;
    make_snow(device, &shader);
    make_raster(device, &shader);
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
  if (const gpu::PipelineHandle d = node_pipeline(device, &shader, scene::DrawTarget::Ldr, "fs_decal"); d.id) decal_ldr_ = d;
  if (const gpu::PipelineHandle d = node_pipeline(device, &shader, scene::DrawTarget::HdrClassic, "fs_decal"); d.id)
    decal_classic_ = d;
  return true;
}

// shader가 없으면 광선 코드를 뺀 판으로, 있으면(다시 불러온 셰이더) 그 셰이더 그대로 만든다: 광선 비트가 0이라 그림은 같다.
// 고친 셰이더에 fs_opaque가 없으면 fs_main으로 그린다
bool NodeRenderer::make_raster(gpu::Device& device, const gpu::ShaderBlob* shader) {
  const gpu::ShaderBlob* blob = shader ? shader : &shaders::material_raster;
  const auto make = [&](const char* over, bool instanced = false, const char* main = nullptr) {
    return node_pipeline(device, blob, scene::DrawTarget::HdrPbr, over, instanced, main);
  };
  raster_.main = shader ? hdr_pbr_ : make(nullptr);
  raster_.inst = shader ? inst_pbr_ : make(nullptr, true);
  raster_.opaque = make(nullptr, false, "fs_opaque");
  raster_.inst_opaque = make(nullptr, true, "fs_opaque");
  raster_.glass = shader ? glass_pbr_ : make("fs_glass");
  const bool ok = raster_.main.id && raster_.inst.id && raster_.opaque.id && raster_.inst_opaque.id && raster_.glass.id;
  if (!raster_.opaque.id) raster_.opaque = raster_.main;
  if (!raster_.inst_opaque.id) raster_.inst_opaque = raster_.inst;
  if (shader) {
    raster_.refract = refract_pbr_;
    raster_.blend = blend_pbr_;
  }
  return ok;
}

void NodeRenderer::make_snow(gpu::Device& device, const gpu::ShaderBlob* shader) {
  const auto pick = [](gpu::PipelineHandle p, gpu::PipelineHandle plain) { return p.id ? p : plain; };
  // 고친 셰이더에 눈 진입점이 없으면 눈 깊이 없이 그린다
  snow_.main = pick(node_pipeline(device, shader, scene::DrawTarget::HdrPbr, nullptr, false, "fs_snow"), hdr_pbr_);
  snow_.visible = pick(node_pipeline(device, shader, scene::DrawTarget::HdrPbr, "fs_snow"), visible_pbr_);
  snow_.decal = pick(node_pipeline(device, shader, scene::DrawTarget::HdrPbr, "fs_decal_snow"), decal_pbr_);
  snow_.glass = pick(node_pipeline(device, shader, scene::DrawTarget::HdrPbr, "fs_glass_snow"), glass_pbr_);
  snow_.inst = pick(node_pipeline(device, shader, scene::DrawTarget::HdrPbr, nullptr, true, "fs_snow"), inst_pbr_);
  snow_.inst_visible = pick(node_pipeline(device, shader, scene::DrawTarget::HdrPbr, "fs_snow", true), inst_visible_pbr_);
  if (snow_.refract.id) snow_.refract = pick(node_pipeline(device, shader, scene::DrawTarget::HdrPbr, "fs_refract_snow"), refract_pbr_);
  if (snow_.blend.id) snow_.blend = pick(node_pipeline(device, shader, scene::DrawTarget::HdrPbr, "fs_blend_snow"), blend_pbr_);
}

void NodeRenderer::shutdown(gpu::Device& device) {
  for (auto& [name, s] : shapes_) {
    if (s.vertices.id) device.destroy_buffer(s.vertices);
    if (s.indices.id) device.destroy_buffer(s.indices);
  }
  shapes_.clear();
  for (auto& [id, k] : softs_) {
    if (k.shape.vertices.id) device.destroy_buffer(k.shape.vertices);
    if (k.shape.indices.id) device.destroy_buffer(k.shape.indices);
  }
  softs_.clear();
  for (auto& [id, sk] : skins_) {
    if (sk.shape.vertices.id) device.destroy_buffer(sk.shape.vertices);
    if (sk.shape.indices.id && !sk.mesh) device.destroy_buffer(sk.shape.indices);
  }
  skins_.clear();
  for (auto& [asset, m] : skin_meshes_)
    for (gpu::BufferHandle b : {m.rest.vertices, m.rest.indices, m.bones})
      if (b.id) device.destroy_buffer(b);
  skin_meshes_.clear();
  if (skin_palette_.id) device.destroy_buffer(skin_palette_);
  if (skin_uniforms_.id) device.destroy_buffer(skin_uniforms_);
  skin_palette_ = skin_uniforms_ = {};
  skin_palette_size_ = skin_uniform_size_ = 0;
  skins_seen_ = ~0ull;
  skin_pipeline_ = {};
  clear_decals(device);
  clear_batches(device);
  clear_outline(device);
  drop_blend_slots(device, true);
  blend_rest_.clear();
  if (uniforms_.id) device.destroy_buffer(uniforms_);
  uniforms_ = {};
  capacity_ = 0;
  textures_.clear(device);
  pipeline_ = hdr_classic_ = hdr_pbr_ = {};  // 파이프라인은 장치가 끝날 때 함께 지운다
  decal_ldr_ = decal_classic_ = decal_pbr_ = glass_pbr_ = tint_pbr_ = refract_pbr_ = blend_pbr_ = depth_pbr_ = visible_pbr_ = {};
  raster_ = {};
  inst_pbr_ = inst_depth_pbr_ = inst_visible_pbr_ = {};
  snow_ = {};
}

void NodeRenderer::clear_decals(gpu::Device& device) {
  for (auto& [id, d] : decals_)
    if (d.vertices.id) device.destroy_buffer(d.vertices);
  decals_.clear();
  decal_key_[0] = decal_key_[1] = decal_key_[2] = ~0ull;
}

void NodeRenderer::rebuild_decals(gpu::Device& device, const editor::Scene& scene, const NodeDrawOptions& options) {
  const uint64_t key[3] = {scene.revision(), options.decal_world_revision, uint64_t(reinterpret_cast<uintptr_t>(&scene))};
  if (key[0] == decal_key_[0] && key[1] == decal_key_[1] && key[2] == decal_key_[2]) return;
  clear_decals(device);
  std::copy(std::begin(key), std::end(key), decal_key_);
  for (const editor::NodeId id : scene.with("decal")) {
    const editor::Node& node = *scene.get(id);
    if (!node.components["decal"].is_obj()) continue;
    const std::vector<editor::DecalVertex> src = editor::decal_surface(scene, id, options.decal_world);
    Decal d;
    d.origin = editor::node_world(scene, id).t;
    if (!src.empty()) {
      const editor::DecalSettings s = editor::decal_settings(node);
      std::vector<NodeVertex> v;
      v.reserve(src.size());
      for (const editor::DecalVertex& q : src) {
        const DVec3 p = q.position - d.origin;
        v.push_back({float(p.x), float(p.y), float(p.z), float(q.normal.x), float(q.normal.y), float(q.normal.z),
                     float(s.color.x), float(s.color.y), float(s.color.z), q.uv[0], q.uv[1]});
      }
      d.vertices = device.create_buffer({v.size() * sizeof(NodeVertex), gpu::BufferUsage::Vertex},
                                        gpu::as_bytes(std::span<const NodeVertex>(v)));
      d.count = d.vertices.id ? uint32_t(v.size()) : 0;
    }
    decals_[id] = d;
  }
}

const NodeRenderer::Shape* NodeRenderer::shape(gpu::Device& device, const std::string& name) {
  // LOD 단계(428)는 "모양#lod:비율"
  std::string base = name;
  double ratio = 1.0;
  const bool lod = editor::parse_lod_shape(name, &base, &ratio);
  // 아직 못 읽은 메시 에셋은 상자로 그리고 기억하지 않는다 (나중에 폴더가 열리면 진짜 모양)
  if (base.starts_with("asset:") && !shapes_.count(name) && !editor::mesh_store().resolve(base.substr(6)))
    return shape(device, "box");
  auto it = shapes_.find(name);
  if (it != shapes_.end()) return it->second.vertices.id ? &it->second : nullptr;
  auto& slot = shapes_[name] = build_shape(device, lod ? editor::lod_primitive(base, ratio) : editor::primitive(name));
  return slot.vertices.id ? &slot : nullptr;
}

const editor::SoftPose* NodeRenderer::soft_pose(const editor::Node& node) const {
  if (!soft_poses) return nullptr;
  const auto it = soft_poses->find(node.id);
  editor::SoftShape s;
  return it != soft_poses->end() && editor::soft_shape(node, &s) && it->second.shape == s ? &it->second : nullptr;
}

xf::Affine NodeRenderer::place(const editor::Scene& scene, const editor::Node& node) const {
  if (const editor::SoftPose* pose = soft_pose(node)) {
    xf::Affine w;
    w.t = pose->origin;
    return w;
  }
  return editor::node_world(scene, node.id) * editor::shape_local(node);
}

const NodeRenderer::Shape* NodeRenderer::soft_shape(gpu::Device& device, const editor::Node& node, const std::string& name) {
  SoftSlot& s = softs_[node.id];
  const editor::SoftPose* pose = soft_pose(node);
  if (s.name != name || !s.shape.vertices.id || (!pose && s.serial)) {
    if (s.shape.vertices.id) device.destroy_buffer(s.shape.vertices);
    if (s.shape.indices.id) device.destroy_buffer(s.shape.indices);
    editor::SoftShape kind;
    if (!editor::parse_soft_shape(name, &kind)) return nullptr;
    const std::vector<uint32_t> corners = editor::soft_corners(kind);
    s.name = name;
    s.shape = build_shape(device, editor::primitive(name), 0, &corners, &s.from, &s.rows);
    s.serial = 0;
  }
  if (!pose || pose->serial == s.serial || s.from.empty()) return &s.shape;
  s.serial = pose->serial;
  xf::Box box;
  for (size_t i = 0; i < s.from.size(); ++i) {
    const auto& p = pose->skin.position[s.from[i]];
    const auto& n = pose->skin.normal[s.from[i]];
    std::copy(p.begin(), p.end(), &s.rows[i * 11]);
    std::copy(n.begin(), n.end(), &s.rows[i * 11 + 3]);
    box.add({p[0], p[1], p[2]});
  }
  s.shape.center = box.center();
  s.shape.size = box.size();
  s.shape.radius = xf::length(s.shape.size) * 0.5;
  device.write_buffer(s.shape.vertices, 0, gpu::as_bytes(std::span<const float>(s.rows)));
  return &s.shape;
}

// 뼈대 메시(486): 씬이 바뀔 때마다 지금 포즈로 CPU에서 굽는다 (노드마다 하나)
const editor::Primitive* NodeRenderer::skin_pose(const editor::Scene& scene, editor::NodeId id) {
  SkinSlot& slot = skins_[id];
  const uintptr_t who = reinterpret_cast<uintptr_t>(&scene);
  if (slot.pose_revision != scene.revision() || slot.pose_scene != who) {
    slot.pose_revision = scene.revision();
    slot.pose_scene = who;
    editor::MeshData m;
    slot.pose = editor::anim::skinned_mesh(scene, id, &m) ? editor::mesh_primitive(m) : editor::Primitive{};
  }
  return slot.pose.positions.empty() ? nullptr : &slot.pose;
}

const NodeRenderer::Shape* NodeRenderer::skin_shape(gpu::Device& device, const editor::Scene& scene, editor::NodeId id) {
  SkinSlot& slot = skins_[id];
  const uintptr_t who = reinterpret_cast<uintptr_t>(&scene);
  if (skin_pipeline_.id) {
    const editor::Node* n = scene.get(id);
    const SkinMesh* mesh = n ? skin_mesh(device, n->components["mesh"].str("asset")) : nullptr;
    if (!mesh) return nullptr;
    if (slot.mesh != mesh || slot.scene != who) {
      if (slot.shape.vertices.id) device.destroy_buffer(slot.shape.vertices);
      if (slot.shape.indices.id && !slot.mesh) device.destroy_buffer(slot.shape.indices);
      slot.mesh = mesh;
      slot.scene = who;
      slot.shape = mesh->rest;
      slot.shape.vertices = device.create_buffer({uint64_t(mesh->rest.verts) * sizeof(NodeVertex), gpu::BufferUsage::Vertex | gpu::BufferUsage::Storage});
      if (slot.face.id) device.destroy_buffer(slot.face);
      slot.face = {};
      slot.morph_last.clear();
      slot.last.clear();
      slot.revision = ~0ull;
    }
    if (slot.revision != scene.revision()) {  // 처음 그리는 노드 (다음부터는 update_skins가 모아서 한다)
      slot.revision = scene.revision();
      if (!editor::anim::skin_matrices(scene, id, &slot.rig, &slot.mats)) return nullptr;
      if (mesh->asset) editor::anim::morph_amounts(*n, mesh->asset->data, &slot.morph);
      SkinSlot* const one[] = {&slot};
      run_skins(device, one);
    }
    return slot.shape.vertices.id ? &slot.shape : nullptr;
  }
  if (slot.revision != scene.revision() || slot.scene != who) {
    if (slot.shape.vertices.id) device.destroy_buffer(slot.shape.vertices);
    if (slot.shape.indices.id) device.destroy_buffer(slot.shape.indices);
    slot.shape = {};
    slot.revision = scene.revision();
    slot.scene = who;
    if (const editor::Primitive* p = skin_pose(scene, id)) slot.shape = build_shape(device, *p);
  }
  return slot.shape.vertices.id ? &slot.shape : nullptr;
}

const NodeRenderer::SkinMesh* NodeRenderer::skin_mesh(gpu::Device& device, const std::string& asset) {
  if (auto it = skin_meshes_.find(asset); it != skin_meshes_.end()) return &it->second;
  const editor::MeshAsset* a = editor::mesh_store().resolve(asset);
  if (!a || (!a->data.skinned() && a->data.morphs.empty())) return nullptr;  // 아직 못 읽었으면 다음에 다시 본다
  std::vector<uint32_t> from;
  const std::vector<uint32_t> corners = editor::mesh_primitive_vertices(a->data);
  SkinMesh m;
  const bool faces = !a->data.morphs.empty(), skin = a->data.skinned();
  m.rest = build_shape(device, editor::mesh_primitive(a->data), gpu::BufferUsage::Storage, &corners, &from, faces ? &m.base : nullptr);
  if (!m.rest.vertices.id || m.rest.verts != from.size()) return nullptr;
  size_t bones = skin ? 0 : 1;
  for (const auto& j : a->data.joints) bones = std::max<size_t>(bones, *std::max_element(j.begin(), j.end()) + size_t(1));
  m.reach.resize(bones + 1);
  std::vector<uint32_t> rows;
  rows.reserve(from.size() * 6);
  for (uint32_t v : from) {
    const std::array<uint16_t, 4> j = skin ? a->data.joints[v] : std::array<uint16_t, 4>{0, 0, 0, 0};
    const std::array<float, 4> w = skin ? a->data.weights[v] : std::array<float, 4>{1, 0, 0, 0};
    const auto& p = a->data.positions[v];
    rows.push_back(uint32_t(j[0]) | uint32_t(j[1]) << 16);
    rows.push_back(uint32_t(j[2]) | uint32_t(j[3]) << 16);
    bool any = false;
    for (size_t k = 0; k < 4; ++k) {
      const float x = std::max(0.0f, w[k]);
      rows.push_back(std::bit_cast<uint32_t>(x));
      if (x <= 0) continue;
      m.reach[j[k]].add({p[0], p[1], p[2]});
      any = true;
    }
    if (!any) m.reach.back().add({p[0], p[1], p[2]});
  }
  if (faces) {
    m.asset = a;
    m.users.resize(a->data.positions.size());
    for (uint32_t c = 0; c < from.size(); ++c) m.users[from[c]].push_back(c);
    // 컬링 상자: 표정을 다 쓴 자리까지
    for (const editor::MeshData::Morph& mo : a->data.morphs)
      for (size_t k = 0; k < mo.verts.size(); ++k) {
        const uint32_t v = mo.verts[k];
        const auto& p = a->data.positions[v];
        const DVec3 q{p[0] + mo.delta[k][0], p[1] + mo.delta[k][1], p[2] + mo.delta[k][2]};
        if (!skin) m.reach[0].add(q);
        for (size_t i = 0; skin && i < 4; ++i)
          if (a->data.weights[v][i] > 0) m.reach[a->data.joints[v][i]].add(q);
      }
  }
  m.bones = device.create_buffer({rows.size() * 4, gpu::BufferUsage::Storage}, gpu::as_bytes(std::span<const uint32_t>(rows)));
  return &skin_meshes_.emplace(asset, std::move(m)).first->second;
}

void NodeRenderer::update_skins(gpu::Device& device, const editor::Scene& scene) {
  const uintptr_t who = reinterpret_cast<uintptr_t>(&scene);
  if (!skin_pipeline_.id || (skins_seen_ == scene.revision() && skins_scene_ == who)) return;
  skins_seen_ = scene.revision();
  skins_scene_ = who;
  skin_work_.clear();
  for (auto it = skins_.begin(); it != skins_.end();) {
    SkinSlot& s = it->second;
    if (!scene.has(it->first)) {  // 지운 캐릭터의 버퍼
      if (s.shape.vertices.id) device.destroy_buffer(s.shape.vertices);
      if (s.face.id) device.destroy_buffer(s.face);
      if (s.shape.indices.id && !s.mesh) device.destroy_buffer(s.shape.indices);
      it = skins_.erase(it);
      continue;
    }
    if (s.mesh && s.scene == who && editor::anim::skin_matrices(scene, it->first, &s.rig, &s.mats) && s.rig.asset == scene.get(it->first)->components["mesh"].str("asset") &&
        skin_meshes_.count(s.rig.asset) && s.mesh == &skin_meshes_[s.rig.asset]) {
      s.revision = scene.revision();
      if (s.mesh->asset) editor::anim::morph_amounts(*scene.get(it->first), s.mesh->asset->data, &s.morph);
      skin_work_.push_back(&s);
    }
    ++it;
  }
  run_skins(device, skin_work_);
}

// 표정이 바뀐 노드의 기본자세를 다시 쓴다: 표정이 건드리는 정점의 앞뒤 끝 사이만 올린다
void NodeRenderer::write_face(gpu::Device& device, SkinSlot& s) {
  if (!s.mesh->asset || s.morph == s.morph_last) return;
  const editor::MeshData& d = s.mesh->asset->data;
  static std::vector<float> rows;
  static std::vector<std::array<float, 3>> p, n;
  const bool fresh = !s.face.id;
  rows = s.mesh->base;
  p = d.positions;
  n = d.normals;
  d.apply_morphs(s.morph, &p, &n);
  uint32_t lo = ~0u, hi = 0;
  for (size_t i = 0; i < d.morphs.size(); ++i) {
    const bool now = i < s.morph.size() && s.morph[i] != 0, was = i < s.morph_last.size() && s.morph_last[i] != 0;
    if (!now && !was) continue;
    for (uint32_t v : d.morphs[i].verts)
      for (uint32_t c : s.mesh->users[v]) {
        float* r = &rows[size_t(c) * 11];
        for (size_t k = 0; k < 3; ++k) {
          r[k] = p[v][k];
          if (v < n.size()) r[3 + k] = n[v][k];
        }
        lo = std::min(lo, c);
        hi = std::max(hi, c);
      }
  }
  if (fresh) {
    s.face = device.create_buffer({rows.size() * 4, gpu::BufferUsage::Storage}, gpu::as_bytes(std::span<const float>(rows)));
  } else if (lo <= hi) {
    device.write_buffer(s.face, uint64_t(lo) * 44, gpu::as_bytes(std::span<const float>(rows).subspan(size_t(lo) * 11, size_t(hi - lo + 1) * 11)));
  }
  s.morph_last = s.morph;
  s.last.clear();  // 자세가 그대로여도 다시 굽는다
}

void NodeRenderer::run_skins(gpu::Device& device, std::span<SkinSlot* const> slots) {
  skin_rows_.clear();
  skin_blocks_.clear();
  skin_runs_.clear();
  for (SkinSlot* s : slots) {
    const size_t bones = s->mesh->reach.size() - 1;
    write_face(device, *s);
    s->mats.resize(std::max(s->mats.size(), bones));  // 정점이 가리키는 뼈가 노드에 없으면 그대로 둔다
    if (same_mats(s->mats, s->last)) continue;
    s->last = s->mats;
    ++s->bakes;
    // 컬링이 쓸 감싸는 구: 뼈마다의 상자를 옮겨 합친다
    xf::Box box = s->mesh->reach.back();
    for (size_t j = 0; j < bones; ++j)
      if (!s->mesh->reach[j].empty())
        for (const DVec3& c : s->mesh->reach[j].corners()) box.add(s->mats[j].point(c));
    if (!box.empty()) {
      s->shape.center = box.center();
      s->shape.size = box.size();
      s->shape.radius = xf::length(s->shape.size) * 0.5;
    }
    const uint32_t u[4] = {s->shape.verts, uint32_t(skin_rows_.size() / 12), 0, 0};
    for (const xf::Affine& m : s->mats)
      for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) skin_rows_.push_back(float(m.l.m[r][c]));
        skin_rows_.push_back(float(xf::get(m.t, r)));
      }
    gpu::Dispatch d;
    d.pipeline = skin_pipeline_;
    const uint32_t groups = (s->shape.verts + 63) / 64;
    d.x = std::min(groups, 65535u);
    d.y = (groups + d.x - 1) / d.x;
    d.uniform_offset = uint32_t(skin_blocks_.size());
    d.buffers[0] = s->face.id ? s->face : s->mesh->rest.vertices;
    d.buffers[1] = s->mesh->bones;
    d.buffers[3] = s->shape.vertices;
    skin_blocks_.resize(skin_blocks_.size() + gpu::kUniformAlign);
    std::memcpy(skin_blocks_.data() + d.uniform_offset, u, sizeof u);
    skin_runs_.push_back(d);
  }
  if (skin_runs_.empty()) return;
  auto fit = [&](gpu::BufferHandle& b, size_t& have, size_t need, uint32_t usage) {
    if (b.id && have >= need) return;
    if (b.id) device.destroy_buffer(b);
    have = std::max(need, have * 2);
    b = device.create_buffer({have, usage});
  };
  fit(skin_palette_, skin_palette_size_, skin_rows_.size() * 4, gpu::BufferUsage::Storage);
  fit(skin_uniforms_, skin_uniform_size_, skin_blocks_.size(), gpu::BufferUsage::Uniform);
  device.write_buffer(skin_palette_, 0, gpu::as_bytes(std::span<const float>(skin_rows_)));
  device.write_buffer(skin_uniforms_, 0, skin_blocks_);
  for (gpu::Dispatch& d : skin_runs_) {
    d.uniforms = skin_uniforms_;
    d.buffers[2] = skin_palette_;
  }
  device.compute(skin_runs_, "prism.render/skin");
}

NodeRenderer::Shape NodeRenderer::build_shape(gpu::Device& device, const editor::Primitive& p, uint32_t usage,
                                               const std::vector<uint32_t>* corners, std::vector<uint32_t>* kept, std::vector<float>* copy) {
  std::vector<NodeVertex> v;
  v.reserve(p.positions.size());
  for (size_t i = 0; i < p.positions.size(); ++i) {
    const DVec3 q = p.positions[i];
    const DVec3 n = i < p.normals.size() ? p.normals[i] : DVec3{0, 1, 0};
    const DVec3 c = i < p.colors.size() ? p.colors[i] : DVec3{1, 1, 1};
    // UV: 메시에 있으면 그것, 없으면 상자 투영
    const std::array<float, 2> uv = i < p.uvs.size() ? p.uvs[i] : editor::box_uv(q, n);
    v.push_back({float(q.x), float(q.y), float(q.z), float(n.x), float(n.y), float(n.z), float(c.x), float(c.y),
                 float(c.z), uv[0], uv[1]});
  }
  Shape s;
  s.vertex_colors = !p.colors.empty();
  if (!p.positions.empty()) {
    DVec3 lo = p.positions[0], hi = p.positions[0];
    for (const DVec3& q : p.positions) {
      lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)};
      hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)};
    }
    s.center = (lo + hi) * 0.5;
    s.size = hi - lo;
    for (const DVec3& q : p.positions) s.radius = std::max(s.radius, xf::length(q - s.center));
  }
  if (!v.empty()) {
    s.count = uint32_t(v.size());
    std::vector<uint32_t> idx;
    if (corners && corners->size() == v.size()) {
      idx.reserve(v.size());
      kept->clear();
      std::unordered_multimap<uint32_t, uint32_t> seen;  // 메시 정점 번호 → 합친 번호 (재질 색이 다르면 여럿)
      seen.reserve(v.size() / 4);
      for (uint32_t i = 0; i < s.count; ++i) {
        const uint32_t from = (*corners)[i];
        auto [a, b] = seen.equal_range(from);
        while (a != b && std::memcmp(&v[a->second], &v[i], sizeof(NodeVertex)) != 0) ++a;
        if (a != b) {
          idx.push_back(a->second);
          continue;
        }
        const uint32_t at = uint32_t(kept->size());  // at <= i 라서 앞에서부터 덮어써도 된다
        v[at] = v[i];
        kept->push_back(from);
        seen.emplace(from, at);
        idx.push_back(at);
      }
      v.resize(kept->size());
    }
    s.verts = uint32_t(v.size());
    if (copy) {
      copy->resize(v.size() * 11);
      std::memcpy(copy->data(), v.data(), v.size() * sizeof(NodeVertex));
    }
    s.vertices = device.create_buffer({v.size() * sizeof(NodeVertex), gpu::BufferUsage::Vertex | usage},
                                      gpu::as_bytes(std::span<const NodeVertex>(v)));
    for (const editor::Primitive::Slot& sl : p.slots) s.ranges.push_back({sl.first, sl.count, sl.material});
    if (s.ranges.empty()) s.ranges.push_back({0, s.count, 0});
    if (!idx.empty()) s.corners = std::make_shared<const std::vector<uint32_t>>(idx);
    if (s.ranges.size() > 1 || !idx.empty()) {
      if (idx.empty()) {
        idx.resize(v.size());
        for (uint32_t i = 0; i < idx.size(); ++i) idx[i] = i;
      }
      s.indices = device.create_buffer({idx.size() * 4, gpu::BufferUsage::Index}, gpu::as_bytes(std::span<const uint32_t>(idx)));
    }
  }
  return s;
}

size_t NodeRenderer::mesh_count() const {
  size_t n = 0;
  for (const auto& [name, s] : shapes_)
    if (s.vertices.id) ++n;
  return n;
}

uint64_t NodeRenderer::mesh_bytes() const {
  uint64_t b = 0;
  for (const auto& [name, s] : shapes_) {
    if (!s.vertices.id) continue;
    b += uint64_t(s.count) * sizeof(NodeVertex);
    if (s.indices.id) b += uint64_t(s.count) * 4;
  }
  auto add = [&](const Shape& s) {
    if (s.vertices.id) b += uint64_t(s.verts) * sizeof(NodeVertex) + (s.indices.id ? uint64_t(s.count) * 4 : 0);
  };
  for (const auto& [asset, m] : skin_meshes_) {
    add(m.rest);
    b += uint64_t(m.rest.verts) * 24;
  }
  for (const auto& [id, s] : skins_)
    if (s.mesh && s.shape.vertices.id) b += uint64_t(s.shape.verts) * sizeof(NodeVertex) * (s.face.id ? 2 : 1);
  for (const Batch& q : batches_) {
    add(q.merged);
    for (const Shape& s : q.mesh.lod) add(s);
    if (q.instances.id) b += uint64_t(q.pieces.size()) * 48;
  }
  for (const BatchGroup& g : groups_)
    for (const Shape& s : g.mesh.lod) add(s);
  for (const auto& [id, d] : decals_) b += uint64_t(d.count) * sizeof(NodeVertex);
  return b;
}

void NodeRenderer::shadow_casters(gpu::Device& device, const editor::Scene& scene, const Camera& camera,
                                  const NodeDrawOptions& options, std::vector<scene::ShadowCaster>& out) {
  auto set_cutout = [&](const editor::Material* m, scene::ShadowCaster& sc) {
    if (!m || !m->cutout() || m->base_map.empty()) return;
    sc.cutout = textures_.get(device, editor::material_store().map_path(*m, m->base_map), TextureUse::Color);
    sc.cutoff = sc.cutout.id ? m->alpha_cutoff : 0.0f;
    sc.uv_scale[0] = m->uv_scale[0];
    sc.uv_scale[1] = m->uv_scale[1];
  };
  update_skins(device, scene);
  for (auto it = softs_.begin(); it != softs_.end();) {  // 지운 천의 버퍼
    const editor::Node* n = scene.get(it->first);
    if (n && editor::soft_shape(*n)) {
      ++it;
      continue;
    }
    if (it->second.shape.vertices.id) device.destroy_buffer(it->second.shape.vertices);
    if (it->second.shape.indices.id) device.destroy_buffer(it->second.shape.indices);
    it = softs_.erase(it);
  }
  const bool batched = update_batches(device, scene, options);
  if (batched)
    for (Batch& b : batches_) {
      if (!b.nodes || (options.batch_visible && !options.batch_visible(b.probe))) continue;
      const std::vector<Look>& looks = b.group >= 0 ? groups_[size_t(b.group)].looks : std::vector<Look>{b.look};
      if (!looks.empty() && !looks[0].cast) continue;
      int level = 0;
      const Shape* s = batch_shape(device, b, camera, options, 2.0, &level);
      if (!s) continue;
      scene::ShadowCaster sc;
      sc.vertices = s->vertices;
      sc.count = s->count;
      sc.stride = sizeof(NodeVertex);
      sc.model = camera.model_relative(options.origin + b.origin, Mat4::identity());
      sc.center = to_float(options.origin + b.origin + b.center - camera.eye);
      sc.radius = float(b.radius);
      if (b.group >= 0) {
        sc.instance_data = b.instances;
        sc.instances = uint32_t(b.pieces.size());
      }
      out.push_back(sc);
    }
  for (const Node* np : draw_list(scene, batched)) {
    const Node& node = *np;
    const editor::NodeId id = node.id;
    const Json& mesh = node.components["mesh"];
    if (!mesh.is_obj() || (mesh["cast_shadow"].is_bool() && !mesh["cast_shadow"].as_bool())) continue;
    if (options.visible && !options.visible(id)) continue;
    std::string name = editor::node_shape(node);
    if (name.empty()) continue;
    // 슬롯 재질: 맑은 유리는 그림자를 드리우지 않고, 색유리는 빛에 색을 입히고, 오려 낸 재질은 그림의 빈 곳으로 빛이 지나간다.
    // 반투명은 덮은 몫만큼 빛을 줄이고(색유리와 같은 칸), 다 덮은 곳은 불투명한 것처럼 가린다
    const Json* slots = mesh["materials"].is_arr() && mesh["materials"].size() && !editor::mirror_settings(mesh).mirror
                            ? &mesh["materials"]
                            : nullptr;
    auto material_of = [&](size_t slot) -> const editor::Material* {
      if (!slots || slot >= slots->size() || !(*slots)[slot].is_str() || (*slots)[slot].as_str().empty()) return nullptr;
      return editor::material_store().resolve((*slots)[slot].as_str());
    };
    auto glass = [](const editor::Material* m) { return m && m->transmission > 0.5f; };
    auto cutout = [](const editor::Material* m) { return m && m->cutout() && !m->base_map.empty(); };
    auto blended = [](const editor::Material* m) { return m && m->blended(); };
    // 색이 있는 유리는 그림자 자리에 그 색 빛을 남긴다. 맑은 유리는 그리지 않는다
    auto tinted = [&](const editor::Material* m) {
      return glass(m) && (!m->base_map.empty() || std::min({m->base_color[0], m->base_color[1], m->base_color[2]}) * m->transmission < 0.97f);
    };
    auto set_glass = [&](const editor::Material* m, scene::ShadowCaster& sc) {
      sc.cutout = m->base_map.empty() ? gpu::TextureHandle{}
                                      : textures_.get(device, editor::material_store().map_path(*m, m->base_map), TextureUse::Color);
      if (!sc.cutout.id) sc.cutout = textures_.white(device);
      sc.uv_scale[0] = m->uv_scale[0];
      sc.uv_scale[1] = m->uv_scale[1];
      sc.glass = {m->base_color[0] * m->transmission, m->base_color[1] * m->transmission, m->base_color[2] * m->transmission, 1};
    };
    // 반투명한 범위: 비치는 칸 하나와, 거의 다 덮은 곳(0.95 넘게)의 그림자 하나
    auto put_blended = [&](const editor::Material* m, scene::ShadowCaster sc) {
      constexpr float kSolid = 0.95f;
      if (m->opacity < 0.02f) return;
      set_glass(m, sc);
      const bool map = !m->base_map.empty() && sc.cutout.id != textures_.white(device).id;
      if (m->opacity < kSolid || map) {
        sc.opacity = m->opacity;
        out.push_back(sc);
      }
      if (m->opacity < kSolid) return;
      sc.glass = {0, 0, 0, 0};
      sc.opacity = 0;
      if (map) sc.cutoff = std::min(0.999f, kSolid / m->opacity);
      else sc.cutout = {};
      out.push_back(sc);
    };
    bool all_glass = slots != nullptr, split = false;
    for (size_t i = 0; slots && i < slots->size(); ++i) {
      const editor::Material* m = material_of(i);
      all_glass = all_glass && glass(m) && !tinted(m);
      split = split || glass(m) || cutout(m) || blended(m);
    }
    if (all_glass) continue;
    const xf::Affine w = place(scene, node);
    // LOD 단계(428): 노드 자리와 카메라 거리로 고른다
    int level = 0;
    if (node.components["lod"].is_obj() && node.components["mesh"].is_obj() && !editor::soft_shape(node)) {
      double ratio = 1.0;
      level = editor::lod_level(node.components["lod"], xf::length(options.origin + w.t - camera.eye), &ratio);
      if (level > 0) name = editor::lod_shape_name(name, ratio);
    }
    const bool skinned = level == 0 && editor::anim::deforms(node);
    const Shape* s = editor::soft_shape(node) ? soft_shape(device, node, name) : skinned ? skin_shape(device, scene, id) : nullptr;
    if (!s) s = shape(device, name);
    if (!s) continue;
    if (node.components["mesh"].is_obj()) ++lod_draws_[size_t(std::min(level, 4))];
    Mat4 local = Mat4::identity();
    double scale = 0;
    for (int r = 0; r < 3; ++r) {
      double col = 0;
      for (int c = 0; c < 3; ++c) {
        local.at(r, c) = float(w.l.m[r][c]);
        col += w.l.m[c][r] * w.l.m[c][r];
      }
      scale = std::max(scale, std::sqrt(col));
    }
    scene::ShadowCaster sc;
    sc.vertices = s->vertices;
    sc.count = s->count;
    sc.stride = sizeof(NodeVertex);
    sc.model = camera.model_relative(options.origin + w.t, local);
    const DVec3 c = options.origin + w.t + w.l * s->center;
    sc.center = to_float(c - camera.eye);
    sc.radius = float(s->radius * scale * std::sqrt(3.0));
    if (!split || !s->indices.id) {
      sc.indices = s->indices;
      const editor::Material* m = split && !s->ranges.empty() ? material_of(s->ranges[0].slot) : nullptr;
      if (blended(m)) {
        put_blended(m, sc);
        continue;
      }
      if (tinted(m))
        set_glass(m, sc);
      else
        set_cutout(m, sc);
      out.push_back(sc);
      continue;
    }
    // 슬롯 범위마다: 유리는 따로, 이어진 불투명 범위는 하나로 붙인다
    bool open = false;  // 바로 앞 범위가 불투명이고 붙일 수 있음
    sc.indices = s->indices;
    for (const Range& r : s->ranges) {
      const editor::Material* m = material_of(r.slot);
      if (glass(m)) {
        open = false;
        if (tinted(m)) {
          scene::ShadowCaster pane = sc;
          pane.first = r.first;
          pane.count = r.count;
          set_glass(m, pane);
          out.push_back(pane);
        }
        continue;
      }
      if (blended(m)) {
        open = false;
        scene::ShadowCaster part = sc;
        part.first = r.first;
        part.count = r.count;
        put_blended(m, part);
        continue;
      }
      if (open && !cutout(m) && out.back().first + out.back().count == r.first) {
        out.back().count += r.count;
        continue;
      }
      scene::ShadowCaster part = sc;
      part.first = r.first;
      part.count = r.count;
      if (cutout(m)) set_cutout(m, part);
      open = !cutout(m);
      out.push_back(part);
    }
  }
}

const NodeRenderer::RtThumb& NodeRenderer::rt_thumb(const std::string& path, bool orm) {
  auto it = rt_thumbs_.find(path);
  if (it != rt_thumbs_.end()) return it->second;
  RtThumb& t = rt_thumbs_[path];
  image::Image img;
  std::string error;
  if (path.empty() || !(orm ? load_orm(path, &img, &error) : image::load(path, &img, &error))) return t;
  if (img.block != image::Block::None && !image::decompress_blocks(img, &error)) return t;
  if (img.empty() || (img.rgba8.empty() && img.rgbaf.empty())) return t;
  // 64×64 이하로 상자 평균 (선형으로 풀고 섞는다)
  const uint32_t step = std::max(1u, std::max(img.width, img.height) / 64);
  t.w = std::max(1u, img.width / step);
  t.h = std::max(1u, img.height / step);
  t.rgb.assign(size_t(t.w) * t.h * 3, 0.0f);
  t.alpha.assign(size_t(t.w) * t.h, 1.0f);
  auto lin = [&](uint8_t v) {
    const float c = float(v) / 255.0f;
    return img.srgb && !orm ? (c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f)) : c;
  };
  for (uint32_t y = 0; y < t.h; ++y)
    for (uint32_t x = 0; x < t.w; ++x) {
      float sum[3] = {0, 0, 0}, cover = 0;
      uint32_t n = 0;
      for (uint32_t yy = y * step; yy < std::min(img.height, (y + 1) * step); ++yy)
        for (uint32_t xx = x * step; xx < std::min(img.width, (x + 1) * step); ++xx, ++n) {
          const size_t at = (size_t(yy) * img.width + xx) * 4;
          for (int c = 0; c < 3; ++c) sum[c] += img.hdr() ? img.rgbaf[at + size_t(c)] : lin(img.rgba8[at + size_t(c)]);
          cover += img.hdr() ? img.rgbaf[at + 3] : float(img.rgba8[at + 3]) / 255.0f;
        }
      for (int c = 0; c < 3; ++c) t.rgb[(size_t(y) * t.w + x) * 3 + size_t(c)] = sum[c] / float(std::max(n, 1u));
      t.alpha[size_t(y) * t.w + x] = cover / float(std::max(n, 1u));
    }
  for (size_t c = 0; c < 3; ++c) {
    double sum = 0;
    for (size_t i = c; i < t.rgb.size(); i += 3) sum += t.rgb[i];
    t.average[c] = float(sum / double(size_t(t.w) * t.h));
  }
  return t;
}

void NodeRenderer::rt_instances(const editor::Scene& scene, const Camera& camera, const NodeDrawOptions& options,
                                std::vector<gfx::RtInstance>& out) {
  editor::MaterialStore& mats = editor::material_store();
  for (auto& [id, node] : scene.nodes()) {
    const Json& mesh = node.components["mesh"];
    if (!mesh.is_obj() || (mesh["cast_shadow"].is_bool() && !mesh["cast_shadow"].as_bool())) continue;
    if (options.visible && !options.visible(id)) continue;
    const std::string name = editor::node_shape(node);
    if (name.empty()) continue;
    if (name.starts_with("asset:") && !editor::mesh_store().resolve(name.substr(6))) continue;
    // 열쇠: 모양 + 노드 색·재질 값 + 슬롯마다 재질 (값이 바뀌면 다시 짓는다)
    std::array<float, 3> tint{0.8f, 0.8f, 0.8f};
    if (const Json& c = mesh["color"]; c.is_arr() && c.size() == 3)
      for (size_t i = 0; i < 3; ++i) tint[i] = float(c[i].as_num());
    float rough = float(mesh["roughness"].is_num() ? mesh["roughness"].as_num() : 0.5);
    float metal = float(mesh["metallic"].is_num() ? mesh["metallic"].as_num() : 0.0);
    const editor::MirrorSettings ms = editor::mirror_settings(mesh);
    if (ms.mirror) {  // 거울: 매끈한 금속, 색 = 반사율 × 거울 색 (광선이 비칠 때마다 곱한다)
      const DVec3 mc = editor::mirror_color(ms);
      tint = {float(mc.x), float(mc.y), float(mc.z)};
      rough = float(ms.roughness);
      metal = 1.0f;
    }
    std::array<float, 3> glow{0, 0, 0};  // 재질 없는 노드의 빛 (래스터의 u.emissive와 같다)
    if (const Json& c = mesh["emissive"]; c.is_arr() && c.size() == 3)
      for (size_t i = 0; i < 3; ++i) glow[i] = float(c[i].as_num());
    std::string key = name;
    char buf[192];
    std::snprintf(buf, sizeof buf, "|%.3f,%.3f,%.3f,%.3f,%.3f|%.3g,%.3g,%.3g", double(tint[0]), double(tint[1]), double(tint[2]),
                  double(rough), double(metal), double(glow[0]), double(glow[1]), double(glow[2]));
    key += buf;
    std::vector<const editor::Material*> slot_mats;
    if (const Json& list = mesh["materials"]; list.is_arr() && !ms.mirror)
      for (size_t i = 0; i < list.size(); ++i) {
        const editor::Material* m = list[i].is_str() && !list[i].as_str().empty() ? mats.resolve(list[i].as_str()) : nullptr;
        slot_mats.push_back(m);
        key += m ? "|" + m->id + "@" + std::to_string(m->version) : "|-";
      }
    const bool skinned = editor::anim::deforms(node);
    const bool soft = editor::soft_shape(node);
    if (skinned) key += "|skin";
    std::shared_ptr<const gfx::RtMesh>& rm = rt_meshes_[key];
    if (!rm) {
      const editor::Primitive p = editor::primitive(name);
      struct SlotMaps {
        const RtThumb* base = nullptr;
        const RtThumb* orm = nullptr;
        uint32_t base_tile = gfx::kRtNoTile, orm_tile = gfx::kRtNoTile;
      };
      std::vector<SlotMaps> slot_maps(slot_mats.size());
      for (size_t k = 0; k < slot_mats.size(); ++k) {
        const editor::Material* m = slot_mats[k];
        if (!m) continue;
        SlotMaps& s = slot_maps[k];
        if (const std::string map = mats.map_path(*m, m->base_map); !map.empty())
          if (const RtThumb& th = rt_thumb(map); th.w) {
            s.base = &th;
            s.base_tile = rt_atlas_.add(map, th.w, th.h, th.rgb, th.alpha);
          }
        if (m->roughness_map.empty() && m->metallic_map.empty()) continue;
        const std::string map = material_orm(mats, *m);
        if (const RtThumb& th = rt_thumb(map, true); th.w) {
          s.orm = &th;
          if (m->transmission <= 0) s.orm_tile = rt_atlas_.add(map, th.w, th.h, th.rgb);
        }
      }
      std::vector<gfx::RtTriangle> tris;
      tris.reserve(p.positions.size() / 3);
      for (size_t i = 0; i + 2 < p.positions.size(); i += 3) {
        gfx::RtTriangle t;
        for (size_t k = 0; k < 3; ++k) t.v[k] = {float(p.positions[i + k].x), float(p.positions[i + k].y), float(p.positions[i + k].z)};
        const uint32_t slot = p.slot_of(i);
        const editor::Material* m = slot < slot_mats.size() ? slot_mats[slot] : nullptr;
        std::array<float, 3> c{1, 1, 1};
        if (!m && !ms.mirror && i + 2 < p.colors.size()) {  // 재질이 없으면 정점색 × 노드 색 (재질 색은 정점색을 대신한다)
          const DVec3 avg = (p.colors[i] + p.colors[i + 1] + p.colors[i + 2]) * (1.0 / 3.0);
          c = {float(avg.x), float(avg.y), float(avg.z)};
        }
        const std::array<float, 3> base = m ? m->base_color : tint;
        for (size_t k = 0; k < 3; ++k) c[k] *= base[k];
        const SlotMaps maps = slot < slot_maps.size() ? slot_maps[slot] : SlotMaps{};
        std::array<float, 2> uvs[3];
        float cover = m ? m->opacity : 1.0f;  // 반투명의 불투명도 (칸이 모자라면 삼각형 가운데 그림 알파까지)
        if (maps.base || maps.orm) {
          // 그리개와 같은 UV: 메시에 있으면 그것, 없으면 상자 투영
          for (size_t k = 0; k < 3; ++k) {
            uvs[k] = i + k < p.uvs.size() ? p.uvs[i + k]
                                           : editor::box_uv(p.positions[i + k], i + k < p.normals.size() ? p.normals[i + k]
                                                                                                        : DVec3{0, 1, 0});
            uvs[k] = {uvs[k][0] * m->uv_scale[0], uvs[k][1] * m->uv_scale[1]};
          }
          // 되풀이가 큰 UV는 반정밀(half)로 담을 때 잃지 않게 삼각형마다 정수 부분을 뺀다
          const float su = std::floor(std::min({uvs[0][0], uvs[1][0], uvs[2][0]}));
          const float sv = std::floor(std::min({uvs[0][1], uvs[1][1], uvs[2][1]}));
          for (size_t k = 0; k < 3; ++k) t.uv[k] = {uvs[k][0] - su, uvs[k][1] - sv};
        }
        if (maps.base) {
          const RtThumb& th = *maps.base;
          const uint32_t tile = maps.base_tile;
          if (tile != gfx::kRtNoTile) {
            // 광선 아틀라스: 바탕색 × 칸 평균을 두고, 경로 추적·GI가 닿은 곳 그림 ÷ 평균을 곱한다
            const std::array<float, 3> avg = rt_atlas_.average(tile);
            for (size_t k = 0; k < 3; ++k) c[k] *= avg[k];
            t.tile = tile;
            if (m->cutout()) t.alpha_cutoff = uint8_t(std::lround(std::clamp(m->alpha_cutoff, 0.0f, 1.0f) * 255.0f));
          } else {
            float u = (uvs[0][0] + uvs[1][0] + uvs[2][0]) / 3;
            float v = (uvs[0][1] + uvs[1][1] + uvs[2][1]) / 3;
            u -= std::floor(u);
            v -= std::floor(v);
            const uint32_t x = std::min(th.w - 1, uint32_t(u * float(th.w))), y = std::min(th.h - 1, uint32_t(v * float(th.h)));
            for (size_t k = 0; k < 3; ++k) c[k] *= th.rgb[(size_t(y) * th.w + x) * 3 + k];
            cover *= th.alpha[size_t(y) * th.w + x];
          }
        }
        t.albedo = gfx::rt_pack_color(c[0], c[1], c[2]);
        if (m && m->blended()) {
          t.blend = true;
          t.alpha_cutoff = uint8_t(std::lround(std::clamp(cover, 0.0f, 1.0f) * 255.0f));
        }
        // 거칠기·금속도 그림: 삼각형에는 평균을 곱한 값, 칸은 경로 추적·GI가 닿은 곳에서 읽는다 (가림 그림은 광선이 직접 구하므로 쓰지 않는다)
        const std::array<float, 3> orm = maps.orm ? maps.orm->average : std::array<float, 3>{1, 1, 1};
        t.material = m ? gfx::rt_pack_material(m->roughness * orm[1], m->metallic * orm[2]) : gfx::rt_pack_material(rough, metal);
        t.orm = maps.orm_tile;
        if (m && m->transmission > 0) {
          t.transmission = m->transmission;
          t.ior = m->thin ? 0.0f : m->ior;
        }
        if (m && m->emissive_strength > 0)
          t.emission = gfx::rt_pack_emission(m->emissive[0] * m->emissive_strength, m->emissive[1] * m->emissive_strength,
                                             m->emissive[2] * m->emissive_strength);
        else if (!m && !ms.mirror)
          t.emission = gfx::rt_pack_emission(glow[0], glow[1], glow[2]);
        tris.push_back(t);
      }
      rm = gfx::build_rt_mesh(tris, skinned || soft);
      if (!rm) continue;
    }
    const xf::Affine w = place(scene, node);
    const DVec3 o = options.origin + w.t - camera.eye;
    gfx::RtInstance in;
    in.mesh = rm;
    if (const editor::SoftPose* pose = soft ? soft_pose(node) : nullptr) {
      SoftSlot& slot = softs_[id];
      if (slot.rt_now < 0 || slot.rt_serial != pose->serial || slot.rt_rest != rm.get()) {
        const int next = slot.rt_now == 0 ? 1 : 0;
        if (!slot.rt[next] || slot.rt[next].use_count() > 1) slot.rt[next] = std::make_shared<gfx::RtMesh>();
        rt_corners_.clear();
        for (uint32_t c : editor::soft_corners(pose->shape)) rt_corners_.push_back(pose->skin.position[c]);
        slot.rt_now = gfx::refit_rt_mesh(*rm, rt_corners_, *slot.rt[next]) ? next : -1;
        slot.rt_serial = pose->serial;
        slot.rt_rest = rm.get();
      }
      if (slot.rt_now >= 0) in.mesh = slot.rt[slot.rt_now];
    } else if (skinned) {
      SkinSlot& slot = skins_[id];
      if (slot.rt_now < 0 || slot.rt_revision != scene.revision() || slot.rt_rest != rm.get()) {
        if (editor::anim::skin_matrices(scene, id, &slot.rig, &slot.rt_mats)) {
          if (const editor::MeshAsset* face = editor::mesh_store().resolve(slot.rig.asset)) editor::anim::morph_amounts(node, face->data, &slot.rt_morph);
          if (slot.rt_now < 0 || slot.rt_rest != rm.get() || slot.rt_morph != slot.rt_morph_last || !same_mats(slot.rt_mats, slot.rt_last)) {
            const int next = slot.rt_now == 0 ? 1 : 0;
            if (!slot.rt[next] || slot.rt[next].use_count() > 1) slot.rt[next] = std::make_shared<gfx::RtMesh>();
            slot.rt_now = skin_corners(slot.rig.asset, slot.rt_mats, slot.rt_morph, rt_corners_) && gfx::refit_rt_mesh(*rm, rt_corners_, *slot.rt[next]) ? next : -1;
            slot.rt_last = slot.rt_mats;
            slot.rt_morph_last = slot.rt_morph;
          }
          slot.rt_revision = scene.revision();
          slot.rt_rest = rm.get();
        } else {
          slot.rt_now = -1;
        }
      }
      if (slot.rt_now >= 0) in.mesh = slot.rt[slot.rt_now];
    }
    in.m = {float(w.l.m[0][0]), float(w.l.m[0][1]), float(w.l.m[0][2]), float(o.x),
            float(w.l.m[1][0]), float(w.l.m[1][1]), float(w.l.m[1][2]), float(o.y),
            float(w.l.m[2][0]), float(w.l.m[2][1]), float(w.l.m[2][2]), float(o.z)};
    out.push_back(in);
  }
}

double NodeRenderer::max_scale(const xf::Affine& w) {
  double scale = 0;
  for (int k = 0; k < 3; ++k)
    scale = std::max(scale, std::sqrt(w.l.m[0][k] * w.l.m[0][k] + w.l.m[1][k] * w.l.m[1][k] + w.l.m[2][k] * w.l.m[2][k]));
  return scale;
}

bool NodeRenderer::drawn_shape(gpu::Device& device, const editor::Scene& scene, const editor::Node& node, const Camera& camera,
                               const NodeDrawOptions& options, Drawn& out) {
  out.name = editor::node_shape(node);
  if (out.name.empty()) return false;
  out.world = place(scene, node);
  // LOD 단계(428): 노드 자리와 카메라 거리로 고른다
  out.level = 0;
  const bool soft = editor::soft_shape(node);
  if (node.components["lod"].is_obj() && node.components["mesh"].is_obj() && !soft) {
    double ratio = 1.0;
    out.level = editor::lod_level(node.components["lod"], xf::length(options.origin + out.world.t - camera.eye), &ratio);
    if (out.level > 0) out.name = editor::lod_shape_name(out.name, ratio);
  }
  out.skinned = out.level == 0 && editor::anim::deforms(node);
  out.shape = soft ? soft_shape(device, node, out.name) : out.skinned ? skin_shape(device, scene, node.id) : nullptr;
  if (!out.shape) out.shape = shape(device, out.name);
  return out.shape != nullptr;
}

std::vector<gpu::Draw> NodeRenderer::prepare(gpu::Device& device, const editor::Scene& scene, const Camera& camera,
                                             float aspect, const NodeDrawOptions& options) {
  std::vector<gpu::Draw> draws;
  const bool pbr = options.target == scene::DrawTarget::HdrPbr;
  const bool snow = pbr && options.light.snow_relief;
  if (snow && !snow_.main.id) make_snow(device, nullptr);
  // 광선을 쏘지 않는 화면은 광선 코드를 뺀 판으로 (그림은 같다)
  const bool raster = pbr && !snow && !options.light.rays && !options.depth_first && raster_.main.id;
  const gpu::PipelineHandle pipeline = pbr                                                ? (snow ? snow_.main : raster ? raster_.main : hdr_pbr_)
                                       : options.target == scene::DrawTarget::HdrClassic ? hdr_classic_
                                                                                         : pipeline_;
  depth_draws_ = 0;
  if (!pipeline.id) return draws;
  update_skins(device, scene);
  struct Item {
    const Shape* shape;
    NodeUniforms u;
    uint32_t first = 0, count = 0;  // 인덱스 범위 (count 0이면 정점 전체)
    gpu::TextureHandle base, normal;
    const Decal* decal = nullptr;  // 데칼이면 그 조각 (모양 대신)
    bool glass = false;
    bool refract = false;  // 뒤 장면 복사본을 꺾거나 흐려 읽는 유리
    float dist = 0;  // 유리를 먼 것부터 그리는 차례
    gpu::BufferHandle instance_data{};  // 있으면 인스턴스 묶음
    uint32_t instances = 1;
    gpu::TextureHandle orm{};  // 가림·거칠기·금속도를 묶은 그림
    bool blend = false;        // 반투명 (섞기)
    int part = -1;             // 반투명·유리면 parts의 번호
    gpu::BufferHandle sorted{};  // 먼 삼각형부터 늘어놓은 인덱스 (반투명)
  };
  // 반투명과 유리: 어디 있는 무엇인지 (차례를 정할 때 쓴다)
  std::vector<BlendPart> parts;
  size_t blends = 0;
  blend_runs_.clear();
  std::vector<Item> items;
  size_t wants_refract = 0;
  glass_tail_ = 0;
  lod_draws_.fill(0);
  culled_ = {};
  const Mat4 view_proj = camera.view_proj(aspect);
  editor::MaterialStore& mats = editor::material_store();
  batch_draws_ = 0;
  sways_ = false;
  const bool batched = can_batch(options) && update_batches(device, scene, options);
  if (batched) {
    batch_budget_ = 4;  // 프레임마다 새로 줄이는 모양 수
    for (Batch& b : batches_) {
      if (!b.nodes || (options.batch_visible && !options.batch_visible(b.probe))) continue;
      const DVec3 at = options.origin + b.origin;
      if (options.cull) {
        culled_.tested += b.nodes;
        const gfx::Culler::Result r = options.cull->test(at + b.center, b.radius);
        if (r != gfx::Culler::Result::Visible) {
          if (r == gfx::Culler::Result::Frustum) culled_.frustum += b.nodes;
          else culled_.occluded += b.nodes;
          continue;
        }
      }
      int level = 0;
      const Shape* s = batch_shape(device, b, camera, options, 1.0, &level);
      if (!s) continue;
      lod_draws_[size_t(level)] += b.nodes;
      const BatchGroup* g = b.group >= 0 ? &groups_[size_t(b.group)] : nullptr;
      auto put = [&](const Look& look, uint32_t first, uint32_t count) {
        Item it{s, {}, first, count, {}, {}};
        scene::MeshUniforms& u = it.u.mesh;
        u.view_proj = view_proj;
        u.model = camera.model_relative(at, Mat4::identity());
        u.sun_dir = options.light.sun_dir;
        u.sun_color = options.light.sun_color;
        u.tint = look.tint;
        u.material = look.params_material;
        u.emissive = look.emissive;
        u.params = {0, look.vertex_colors ? 0.0f : 1.0f, 0, 0};
        if (const editor::Material* m = look.material.empty() ? nullptr : mats.resolve(look.material)) {
          u.tint = {m->base_color[0], m->base_color[1], m->base_color[2], 0.6f};
          u.params.y = 1.0f;
          u.material = {m->roughness, m->metallic, 0.5f, 0};
          u.emissive = {m->emissive[0] * m->emissive_strength, m->emissive[1] * m->emissive_strength,
                        m->emissive[2] * m->emissive_strength, 0};
          it.base = textures_.get(device, mats.map_path(*m, m->base_map), TextureUse::Color);
          it.normal = textures_.get(device, mats.map_path(*m, m->normal_map), TextureUse::Normal);
          it.u.maps = {it.base.id ? 1.0f : 0.0f, it.normal.id ? 1.0f : 0.0f, m->normal_strength, m->cutout() ? m->alpha_cutoff : 0.0f};
          it.orm = textures_.get(device, material_orm(mats, *m), TextureUse::Orm);
          it.u.uv = {m->uv_scale[0], m->uv_scale[1], m->ao_strength, 0};
        }
        if (g) {
          it.instance_data = b.instances;
          it.instances = uint32_t(b.pieces.size());
        }
        items.push_back(it);
        ++batch_draws_;
      };
      if (!g) put(b.look, 0, 0);
      else if (g->looks.size() == 1 || !s->indices.id) put(g->looks[std::min<size_t>(s->ranges[0].slot, g->looks.size() - 1)], 0, 0);
      else
        for (const Range& r : s->ranges) put(g->looks[std::min<size_t>(r.slot, g->looks.size() - 1)], r.first, r.count);
    }
  }
  for (const Node* np : draw_list(scene, batched)) {
    const Node& node = *np;
    const editor::NodeId id = node.id;
    if (options.visible && !options.visible(id)) continue;
    Drawn drawn;
    if (!drawn_shape(device, scene, node, camera, options, drawn)) continue;
    const Shape* const s = drawn.shape;
    const xf::Affine& w = drawn.world;
    const std::string& name = drawn.name;
    const int level = drawn.level;
    const bool skinned = drawn.skinned;
    // 컬링 (429): 메시 노드만 (광원·카메라 표시는 늘 그린다)
    Vec4 cull_tint{0, 0, 0, 0};
    if (options.cull && node.components["mesh"].is_obj()) {
      ++culled_.tested;
      const gfx::Culler::Result r = options.cull->test(options.origin + w.point(s->center), s->radius * max_scale(w));
      if (r != gfx::Culler::Result::Visible) {
        if (r == gfx::Culler::Result::Frustum) ++culled_.frustum;
        else ++culled_.occluded;
        if (!options.cull_show) continue;
        cull_tint = r == gfx::Culler::Result::Frustum ? scene::kCullFrustumColor : scene::kCullOccludedColor;
      }
    }
    if (node.components["mesh"].is_obj()) ++lod_draws_[size_t(std::min(level, 4))];
    Mat4 local = Mat4::identity();
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) local.at(r, c) = float(w.l.m[r][c]);
    NodeUniforms base{};
    scene::MeshUniforms& u = base.mesh;
    u.view_proj = view_proj;
    u.model = camera.model_relative(options.origin + w.t, local);
    u.sun_dir = options.light.sun_dir;
    u.sun_color = options.light.sun_color;
    // 메시는 그 색, 광원은 빛 색으로 빛 없이, 카메라는 회색으로 빛 없이
    Vec4 tint{0.8f, 0.8f, 0.8f, 0.6f};
    int mode = options.mode;
    const Json* color = nullptr;
    const Json* mesh = nullptr;
    bool mirror_node = false;
    if (node.components["mesh"].is_obj()) {
      mesh = &node.components["mesh"];
      const Json& m = *mesh;
      color = &m["color"];
      // 노드 자체 재질 값 (없으면 거칠기 0.5 비금속). 재질 에셋을 입힌 슬롯은 아래에서 바꾼다.
      u.material = {float(m["roughness"].is_num() ? m["roughness"].as_num() : 0.5),
                    float(m["metallic"].is_num() ? m["metallic"].as_num() : 0.0), 0.5f, 0};
      u.emissive = vec3_of(m["emissive"], {0, 0, 0, 0});
      u.emissive.w = float(std::clamp(m.num("wind_sway", 0.0), 0.0, 1.0));  // 바람에 흔들림 (6단계, emissive.w)
      sways_ = sways_ || u.emissive.w > 0;
      if (const editor::MirrorSettings ms = editor::mirror_settings(m); ms.mirror) {
        // 거울: 매끈한 금속, 색 = 반사율 × 거울 색. 판 거울은 평면 반사 그림을 찾을 수 있게 노드 id + 1을 적는다
        mirror_node = true;
        const DVec3 mc = editor::mirror_color(ms);
        color = nullptr;
        tint = {float(mc.x), float(mc.y), float(mc.z), 0.6f};
        u.material = {float(ms.roughness), 1.0f, 0.5f, editor::node_shape(node) == "plane" ? float(id + 1) : 0.0f};
        u.emissive = {0, 0, 0, 0};
      }
    } else if (node.components["light"].is_obj()) {
      color = &node.components["light"]["color"];
      mode = mode == 2 || mode == 3 ? mode : 1;
    } else if (node.components["sound"].is_obj()) {
      tint = {0.35f, 0.82f, 0.78f, 0.6f};  // 소리: 청록
      mode = mode == 2 || mode == 3 ? mode : 1;
    } else {
      tint = {0.55f, 0.6f, 0.7f, 0.6f};
      mode = mode == 2 || mode == 3 ? mode : 1;
    }
    if (color && color->is_arr() && color->size() == 3)
      tint = {float((*color)[0].as_num()), float((*color)[1].as_num()), float((*color)[2].as_num()), 0.6f};
    u.tint = tint;
    u.params = {float(mode), s->vertex_colors && !mirror_node ? 0.0f : 1.0f, 0,
                mesh ? float(std::clamp(mesh->num("wind_branches", 0.5), 0.0, 1.0)) : 0.0f};  // w: 가지마다 다른 흔들림
    if (cull_tint.w > 0) {
      // 컬링 보기: 뺄 것을 그 색으로 빛 없이
      u.tint = cull_tint;
      u.params = {1.0f, 1.0f, 0, 0};
      items.push_back({s, base, 0, 0, {}, {}});
      continue;
    }
    if (options.lod_colors && mesh) {
      // LOD 보기: 단계 색으로 빛 없이 (재질은 쓰지 않는다)
      u.tint = lod_color(level);
      u.params = {1.0f, 1.0f, 0, 0};
      items.push_back({s, base, 0, 0, {}, {}});
      continue;
    }

    // 슬롯마다 재질 (없으면 노드 값). 모두 노드 값이면 한 번에 그린다.
    // 거울은 슬롯 재질을 쓰지 않는다 (거울 값이 재질을 대신한다)
    const Json* list = !mirror_node && mesh && (*mesh)["materials"].is_arr() && (*mesh)["materials"].size()
                           ? &(*mesh)["materials"]
                           : nullptr;
    auto material_of = [&](uint32_t slot) -> const editor::Material* {
      if (!list || slot >= list->size() || !(*list)[slot].is_str() || (*list)[slot].as_str().empty()) return nullptr;
      return mats.resolve((*list)[slot].as_str());
    };
    auto fill = [&](const editor::Material* m, Item& it) {
      it.u = base;
      if (!m) return;
      scene::MeshUniforms& mu = it.u.mesh;
      mu.tint = {m->base_color[0], m->base_color[1], m->base_color[2], 0.6f};
      mu.params.y = 1.0f;  // 재질 색이 메시에 구운 색을 대신한다
      mu.material = {m->roughness, m->metallic, 0.5f, 0};
      const std::string orm = material_orm(mats, *m);
      // 그림을 화소마다 읽지 못하는 곳(예전 경로, 굴절하는 유리)은 그림 평균을 곱한다
      auto averaged = [&] {
        const std::array<float, 3> avg = orm.empty() ? std::array<float, 3>{1, 1, 1} : rt_thumb(orm, true).average;
        return std::array<float, 2>{m->roughness * avg[1], m->metallic * avg[2]};
      };
      if (!pbr && !orm.empty()) {
        const std::array<float, 2> mean = averaged();
        mu.material.x = mean[0];
        mu.material.y = mean[1];
      }
      if (m->transmission > 0 || (m->blended() && options.mode < 2)) {
        it.part = int(parts.size());
        parts.push_back({np, s, name, w, skinned, it.first, it.count ? it.count : s->count});
      }
      if (m->blended() && options.mode < 2) {  // 선·법선 보기에서는 불투명한 것처럼 그린다
        it.blend = true;
        ++blends;
        mu.params.z = m->opacity;
        it.dist = float(xf::length(options.origin + w.t + w.l * s->center - camera.eye));
      }
      if (m->transmission > 0) {
        const std::array<float, 2> mean = averaged();
        it.glass = true;
        mu.material.z = (m->ior - 1.0f) / (m->ior + 1.0f) / 0.4f;  // f0 = 0.16·반사율²
        mu.params.z = pbr ? m->transmission : 1.0f - 0.8f * m->transmission;  // 빛 없는 보기는 데칼처럼 덮는 정도
        const DVec3 c = options.origin + w.t + w.l * s->center - camera.eye;
        it.dist = float(xf::length(c));
        if (pbr && (!m->thin || mean[0] > 0.1f)) {
          ++wants_refract;
          if (options.light.behind.id) {
            it.refract = true;
            mu.material.x = mean[0];
            mu.material.y = mean[1];
            if (!m->thin) {  // 두께: 감싸는 상자의 가장 짧은 변 (월드)
              double thick = 1e30;
              for (int k = 0; k < 3; ++k) {
                const double side = k == 0 ? s->size.x : k == 1 ? s->size.y : s->size.z;
                thick = std::min(thick, side * std::sqrt(w.l.m[0][k] * w.l.m[0][k] + w.l.m[1][k] * w.l.m[1][k] + w.l.m[2][k] * w.l.m[2][k]));
              }
              mu.params.w = float(std::max(thick, 1e-3));
            }
          }
        }
      }
      mu.emissive = {m->emissive[0] * m->emissive_strength, m->emissive[1] * m->emissive_strength,
                     m->emissive[2] * m->emissive_strength, base.mesh.emissive.w};  // w: 바람에 흔들림은 노드 값
      if (pbr) {
        it.base = textures_.get(device, mats.map_path(*m, m->base_map), TextureUse::Color);
        it.normal = textures_.get(device, mats.map_path(*m, m->normal_map), TextureUse::Normal);
        it.u.maps = {it.base.id ? 1.0f : 0.0f, it.normal.id ? 1.0f : 0.0f, m->normal_strength, m->cutout() ? m->alpha_cutoff : 0.0f};
        if (!it.refract) it.orm = textures_.get(device, orm, TextureUse::Orm);
        it.u.uv = {m->uv_scale[0], m->uv_scale[1], m->ao_strength, 0};
      }
    };
    bool any = false;
    if (list)
      for (const Range& r : s->ranges) any = any || material_of(r.slot);
    if (!any || !s->indices.id) {
      Item it{s, base, 0, 0, {}, {}};
      fill(any ? material_of(s->ranges[0].slot) : nullptr, it);
      items.push_back(it);
      continue;
    }
    for (const Range& r : s->ranges) {
      Item it{s, base, r.first, r.count, {}, {}};
      fill(material_of(r.slot), it);
      items.push_back(it);
    }
  }
  // 데칼: 불투명한 것들 뒤에 그린다 (선·법선 보기에서는 그리지 않는다)
  decal_draws_ = decal_triangles_ = 0;
  rebuild_decals(device, scene, options);
  if ((options.mode == 0 || options.mode == 1) && !options.lod_colors)  // LOD 보기에서는 데칼을 그리지 않는다
    for (auto& [id, d] : decals_) {
      if (!d.count || (options.visible && !options.visible(id))) continue;
      const Node* node = scene.get(id);
      if (!node) continue;
      const editor::DecalSettings ds = editor::decal_settings(*node);
      if (ds.opacity <= 0) continue;
      Item it{nullptr, {}, 0, 0, {}, {}, &d};
      scene::MeshUniforms& u = it.u.mesh;
      u.view_proj = view_proj;
      u.model = camera.model_relative(options.origin + d.origin, Mat4::identity());
      u.sun_dir = options.light.sun_dir;
      u.sun_color = options.light.sun_color;
      u.tint = {1, 1, 1, 0.6f};
      u.material = {0.6f, 0.0f, 0.5f, 0};
      u.params = {float(options.mode), 0.0f, float(ds.opacity), 0};  // y 0: 정점색(데칼 색)을 쓴다
      it.u.uv = {1, 1, 0, 0};
      if (const editor::Material* m = ds.material.empty() ? nullptr : mats.resolve(ds.material)) {
        u.tint = {m->base_color[0], m->base_color[1], m->base_color[2], 0.6f};
        u.material = {m->roughness, m->metallic, 0.5f, 0};
        u.emissive = {m->emissive[0] * m->emissive_strength, m->emissive[1] * m->emissive_strength,
                      m->emissive[2] * m->emissive_strength, 0};
        if (pbr) {
          it.base = textures_.get(device, mats.map_path(*m, m->base_map), TextureUse::Color);
          it.normal = textures_.get(device, mats.map_path(*m, m->normal_map), TextureUse::Normal);
          it.orm = textures_.get(device, material_orm(mats, *m), TextureUse::Orm);
          it.u.uv.z = m->ao_strength;
          it.u.maps = {it.base.id ? 1.0f : 0.0f, it.normal.id ? 1.0f : 0.0f, m->normal_strength, 0};
        }
      }
      items.push_back(it);
      ++decal_draws_;
      decal_triangles_ += d.count / 3;
    }
  // 유리와 반투명: 불투명·데칼 뒤에 먼 것부터
  const bool layered = options.late && pbr && blends > 0;
  size_t first_late = items.size(), under_end = items.size();  // layered면 반투명·유리의 시작, 물 밑 것의 끝
  if (const auto g = std::stable_partition(items.begin(), items.end(), [](const Item& i) { return !i.glass && !i.blend; }); g != items.end() && !layered) {
    std::stable_sort(g, items.end(), [](const Item& a, const Item& b) { return a.dist > b.dist; });
  } else if (layered) {
    ++blend_calls_;
    first_late = size_t(g - items.begin());
    const std::vector<Item> clear(g, items.end());
    items.erase(g, items.end());
    std::vector<gfx::BlendBox> boxes;
    boxes.reserve(clear.size());
    for (const Item& i : clear) {
      const BlendPart& p = parts[size_t(i.part)];
      DVec3 c, size;
      blend_box(p, &c, &size);
      const DVec3 at = options.origin + p.world.point(c) - camera.eye;
      gfx::BlendBox b;
      b.center = {at.x, at.y, at.z};
      for (int k = 0; k < 3; ++k) {
        const DVec3 h = p.world.vector(xf::axis(k) * (xf::get(size, k) * 0.5));
        b.half[size_t(k)] = {h.x, h.y, h.z};
      }
      boxes.push_back(b);
    }
    std::vector<Item> late;
    for (uint32_t k : gfx::blend_order(boxes)) {
      Item it = clear[k];
      const BlendPart& p = parts[size_t(it.part)];
      const gfx::BlendBox& b = boxes[k];
      it.dist = float(std::sqrt(b.center[0] * b.center[0] + b.center[1] * b.center[1] + b.center[2] * b.center[2]));
      if (it.blend) it.sorted = blend_indices(device, p, xf::inverse(p.world).point(camera.eye - options.origin));
      // 물: 상자가 수면 아래면 물보다 먼저, 위면 나중에. 걸쳤으면 수면에서 나눠 둘 다 (유리는 가운데로 정한다)
      bool under = options.under_water, both = false;
      if (!under && options.water_level) {
        double rise = 0;
        for (const auto& h : b.half) rise += std::abs(h[1]);
        const DVec3 mid = camera.eye + DVec3{b.center[0], b.center[1], b.center[2]};
        // 물결 때문에 자리마다 높이가 다르다: 가운데와 네 귀퉁이에서 가장 낮은 것 (더 높은 물마루는 깊이가 가린다)
        std::optional<double> level;
        for (int q = 0; q < 5; ++q) {
          DVec3 at = mid;
          if (q)
            for (size_t i = 0; i < 3; ++i) {
              const double s = i == 1 ? 0.0 : ((q - 1) >> (i ? 1 : 0)) & 1 ? 1.0 : -1.0;
              at.x += b.half[i][0] * s;
              at.z += b.half[i][2] * s;
            }
          if (const std::optional<double> y = options.water_level(at)) level = level ? std::min(*level, *y) : *y;
        }
        if (level) {
          under = it.blend ? mid.y + rise <= *level : mid.y < *level;
          both = it.blend && !under && mid.y - rise < *level;
          if (both) it.u.maps.w = float(*level - camera.eye.y);
        }
      }
      if (under || both) {
        Item low = it;
        if (both) low.u.uv.w = kBelowWater;
        items.push_back(low);
      }
      if (!under) {
        it.u.uv.w = kFogSelf + (both ? kAboveWater : 0.0f);
        late.push_back(it);
      }
    }
    under_end = items.size();
    items.insert(items.end(), late.begin(), late.end());
    drop_blend_slots(device, false);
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
  if (wants_refract && options.light.behind.id && !refract_pbr_.id) {  // 굴절하는 유리가 처음 나올 때 만든다
    refract_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_refract");
  }
  if (snow && wants_refract && options.light.behind.id && !snow_.refract.id) {
    snow_.refract = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_refract_snow");
    if (!snow_.refract.id) snow_.refract = refract_pbr_;
  }
  if (pbr && blends && !blend_pbr_.id) {  // 반투명이 처음 나올 때 만든다
    blend_pbr_ = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_blend");
    if (!blend_pbr_.id) blend_pbr_ = decal_pbr_;
  }
  if (snow && blends && !snow_.blend.id) {
    snow_.blend = node_pipeline(device, nullptr, scene::DrawTarget::HdrPbr, "fs_blend_snow");
    if (!snow_.blend.id) snow_.blend = blend_pbr_;
  }
  if (raster && refract_pbr_.id && !raster_.refract.id) {
    raster_.refract = node_pipeline(device, &shaders::material_raster, scene::DrawTarget::HdrPbr, "fs_refract");
    if (!raster_.refract.id) raster_.refract = refract_pbr_;
  }
  if (raster && blends && !raster_.blend.id) {
    raster_.blend = node_pipeline(device, &shaders::material_raster, scene::DrawTarget::HdrPbr, "fs_blend");
    if (!raster_.blend.id) raster_.blend = blend_pbr_;
  }
  const gpu::PipelineHandle refract = snow && snow_.refract.id ? snow_.refract : raster && raster_.refract.id ? raster_.refract : refract_pbr_;
  const gpu::PipelineHandle glass = snow ? snow_.glass : raster ? raster_.glass : glass_pbr_;
  const gpu::PipelineHandle inst = snow ? snow_.inst : raster ? raster_.inst : inst_pbr_;
  const gpu::PipelineHandle blend = snow ? snow_.blend : raster && raster_.blend.id ? raster_.blend : blend_pbr_;
  size_t first_refract = ~size_t{0};
  staging_.assign(items.size() * gpu::kUniformAlign, 0);
  const gpu::TextureHandle white = pbr ? textures_.white(device) : gpu::TextureHandle{};
  const gpu::TextureHandle flat = pbr ? textures_.flat_normal(device) : gpu::TextureHandle{};
  for (size_t i = 0; i < items.size(); ++i) {
    const Item& it = items[i];
    std::memcpy(staging_.data() + i * gpu::kUniformAlign, &it.u, pbr ? sizeof(NodeUniforms) : sizeof(scene::MeshUniforms));
    gpu::Draw d;
    d.pipeline = !it.decal && !it.glass && !it.blend ? pipeline
                 : pbr     ? (it.blend ? blend : it.refract && refract.id ? refract : it.glass ? glass : snow ? snow_.decal : decal_pbr_)
                 : options.target == scene::DrawTarget::HdrClassic ? decal_classic_
                                                                   : decal_ldr_;
    if (pbr) {
      d.texture = options.light.env;
      d.more[0] = options.light.dfg;
      d.more[1] = it.base.id ? it.base : white;
      d.more[2] = it.normal.id ? it.normal : flat;
      d.more[3] = options.light.shadow;
      d.more[4] = options.light.probes;
      d.more[5] = options.light.prev_scene;
      d.more[6] = options.light.planar;
      d.more[7] = options.light.clouds;
      d.more[8] = options.light.rain;
      d.more[9] = options.light.atlas;
      d.more[10] = it.refract && refract.id && options.light.behind.id ? options.light.behind : it.orm.id ? it.orm : white;
      options.light.bind(d);
    }
    if (it.instance_data.id) {
      d.pipeline = inst;
      d.instance_data = it.instance_data;
      d.instances = it.instances;
    }
    // 오려 낼 것도 자를 것도 없으면 discard가 없는 판으로: 앞 것에 가려질 화소를 GPU가 셰이딩 전에 버린다
    const bool cut = options.light.clip || (it.u.maps.w > 0 && it.u.maps.x > 0.5f);
    if (raster && !cut) {
      if (d.pipeline.id == pipeline.id) d.pipeline = raster_.opaque;
      else if (d.pipeline.id == inst.id) d.pipeline = raster_.inst_opaque;
    }
    if (it.decal) {
      d.vertices = it.decal->vertices;
      d.count = it.decal->count;
    } else if (d.vertices = it.shape->vertices; it.count) {
      d.indices = it.shape->indices;
      d.first_index = it.first;
      d.count = it.count;
    } else {
      d.indices = it.shape->indices;
      d.count = it.shape->count;
    }
    if (it.sorted.id) {
      d.indices = it.sorted;
      d.first_index = 0;
      d.count = parts[size_t(it.part)].count;
    }
    if (i >= first_late) blend_runs_.push_back({uint32_t(draws.size()), 1, it.dist, it.refract && refract.id, i < under_end});
    d.uniforms = uniforms_;
    d.uniform_offset = uint32_t(i * gpu::kUniformAlign);
    d.clip = options.clip;
    d.clip_rect = options.clip_rect;
    if (it.refract) first_refract = std::min(first_refract, draws.size());
    if (d.pipeline.id == glass.id) {  // 얇은 유리: 뒤 그림에 색을 곱하고, 반사를 더한다
      draws.push_back(d);
      draws.back().pipeline = tint_pbr_;
      if (i >= first_late) ++blend_runs_.back().count;
    }
    draws.push_back(d);
  }
  // 굴절하는 유리부터 뒤는 장면을 복사한 다음에 그린다. 복사본이 아직 없으면 있어야 한다는 표시로 1
  glass_tail_ = first_refract != ~size_t{0} ? draws.size() - first_refract : wants_refract ? 1 : 0;
  if (options.depth_first && pbr && options.mode == 0 && depth_pbr_.id && visible_pbr_.id) {
    // 불투명한 것은 깊이만 먼저 그리고, 같은 목록을 그 깊이와 같은 화소에서만 다시 그린다
    std::vector<gpu::Draw> first;
    for (gpu::Draw& d : draws)
      if (d.pipeline.id == pipeline.id) {
        first.push_back(d);
        first.back().pipeline = depth_pbr_;
        d.pipeline = snow ? snow_.visible : visible_pbr_;
      } else if (d.pipeline.id == inst.id) {
        first.push_back(d);
        first.back().pipeline = inst_depth_pbr_;
        d.pipeline = snow ? snow_.inst_visible : inst_visible_pbr_;
      }
    depth_draws_ = first.size();
    draws.insert(draws.begin(), first.begin(), first.end());
    for (scene::BlendRun& r : blend_runs_) r.first += uint32_t(depth_draws_);
  }
  device.write_buffer(uniforms_, 0, std::span<const uint8_t>(staging_));
  return draws;
}

}  // namespace prism::viewer
