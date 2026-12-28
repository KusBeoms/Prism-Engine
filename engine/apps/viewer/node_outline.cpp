// 선택 테두리의 부품 목록 (scene::OutlineRenderer가 부른다): 고른 노드를 번호로 다시 그릴 그리기를 만든다.
// 묶어 그리는 노드(node_batches.cpp)는 이미 올린 묶음의 정점을 그대로 쓰고, 삼각형(합친 묶음)이나 인스턴스마다의 번호만 따로 올린다.
// 그래서 부품 수천 개를 골라도 그리기 수는 묶음 수만큼이고 정점을 또 올리지 않는다. 묶이지 않은 노드는 하나씩 그린다.
// 번호 목록은 선택·씬·묶음이 바뀔 때만 다시 만든다. 카메라만 움직이면 묶음마다 유니폼 하나를 고친다.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "node_renderer.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mirrors.hpp"
#include "prism/editor/simplify.hpp"

namespace prism::viewer {

using editor::Json;
using editor::Node;
using editor::NodeId;

void NodeRenderer::clear_outline(gpu::Device& device) {
  for (gpu::BufferHandle* b : {&outline_ids_, &outline_uniforms_}) {
    if (b->id) device.destroy_buffer(*b);
    *b = {};
  }
  outline_ids_size_ = outline_capacity_ = 0;
  outline_loose_.clear();
  outline_batches_.clear();
  outline_codes_.clear();
  outline_key_.reset();
}

uint32_t NodeRenderer::outline_codes(const OutlineBatch& o, int level) {
  const Batch& b = batches_[o.batch];
  const uint32_t base = uint32_t(outline_codes_.size());
  if (b.group >= 0) {
    outline_codes_.resize(base + b.pieces.size(), 0);
    for (const auto& [piece, code] : o.pieces) outline_codes_[base + b.pieces[piece].at] = code;
    return base;
  }
  const size_t whole = b.merged.count / 3;
  const std::vector<uint32_t>* from = level > 0 ? &b.mesh.from[level - 1] : nullptr;
  outline_scratch_.assign(whole, 0);
  for (const auto& [piece, code] : o.pieces) {
    const BatchPiece& q = b.pieces[piece];
    std::fill_n(outline_scratch_.begin() + std::ptrdiff_t(q.at / 3), q.count / 3, code);
  }
  if (!from) {
    outline_codes_.insert(outline_codes_.end(), outline_scratch_.begin(), outline_scratch_.end());
  } else {
    outline_codes_.reserve(base + from->size());
    for (uint32_t t : *from) outline_codes_.push_back(t < whole ? outline_scratch_[t] : 0);
  }
  return base;
}

scene::OutlineDraws NodeRenderer::outline_draws(gpu::Device& device, const editor::Scene& scene, const scene::OutlineView& view,
                                                uint64_t key, const std::function<void(std::vector<OutlinePick>&)>& collect,
                                                const NodeDrawOptions& options) {
  scene::OutlineDraws out;
  out.still = !sways_;
  const bool pbr = options.target == scene::DrawTarget::HdrPbr;
  update_skins(device, scene);
  const bool batched = can_batch(options) && update_batches(device, scene, options);
  batch_budget_ = 0;  // 방금 그린 장면과 같은 LOD를 쓴다 (여기서 새로 줄이지 않는다)

  const std::array<uint64_t, 3> now{key, batched ? batch_builds_ : ~0ull, scene.revision()};
  if (!outline_key_ || *outline_key_ != now) {
    outline_key_ = now;
    outline_loose_.clear();
    outline_batches_.clear();
    outline_codes_.clear();
    outline_dirty_ = true;
    outline_picks_.clear();
    collect(outline_picks_);
    std::unordered_map<uint32_t, uint32_t> slot;  // 묶음 → outline_batches_ 자리
    uint32_t index = 0;
    for (const OutlinePick& p : outline_picks_) {
      const Node* n = scene.get(p.id);
      if (!n || (options.visible && !options.visible(p.id)) || editor::node_shape(*n).empty()) continue;
      const uint32_t code = scene::outline_code(++index, p.kind);
      bool in_batch = false;
      if (batched) {
        auto it = std::lower_bound(batch_refs_.begin(), batch_refs_.end(), p.id, [](const BatchRef& r, NodeId v) { return r.id < v; });
        for (; it != batch_refs_.end() && it->id == p.id; ++it) {
          if (it->batch == ~0u) continue;
          in_batch = true;
          const auto [at, fresh] = slot.emplace(it->batch, uint32_t(outline_batches_.size()));
          if (fresh) outline_batches_.emplace_back().batch = it->batch;
          OutlineBatch& o = outline_batches_[at->second];
          o.pieces.push_back({it->piece, code});
          const BatchPiece& q = batches_[it->batch].pieces[it->piece];
          for (const DVec3& c : q.src->bounds.corners()) o.box.add(q.rel.point(c));
        }
      }
      if (!in_batch) outline_loose_.push_back({p.id, code});
    }
  }

  struct Item {
    scene::OutlinePart part;
    gpu::Draw draw;
  };
  std::vector<Item> items;
  items.reserve(outline_batches_.size() + outline_loose_.size());
  auto hidden = [&](const DVec3& c, double r) {
    return options.cull && !options.cull_show && options.cull->test(c, r) != gfx::Culler::Result::Visible;
  };
  // 부품들이 차지하는 화면 자리: 감싸는 구를 넉넉하게 투영해 합친다
  const Mat4 view_proj = view.camera.view_proj(view.aspect);
  Vec4 seen{2, 2, -2, -2};
  auto cover = [&](const DVec3& c, double radius) {
    const Vec3 q = to_float(c - view.camera.eye);
    float clip[4], reach[4];
    const float r = float(radius);
    for (int i = 0; i < 4; ++i) {
      const Vec3 row{view_proj.at(i, 0), view_proj.at(i, 1), view_proj.at(i, 2)};
      clip[i] = dot(row, q) + view_proj.at(i, 3);
      reach[i] = std::sqrt(dot(row, row)) * r;
    }
    const float w = clip[3] - reach[3];  // 구에서 눈에 가장 가까운 곳
    if (w <= 1e-3f) {
      seen = {-1, -1, 1, 1};
      return;
    }
    const auto low = [&](float v) { return std::min(v / w, v / (clip[3] + reach[3])); };
    const auto high = [&](float v) { return std::max(v / w, v / (clip[3] + reach[3])); };
    seen = {std::min(seen.x, low(clip[0] - reach[0])), std::min(seen.y, low(clip[1] - reach[1])),
            std::max(seen.z, high(clip[0] + reach[0])), std::max(seen.w, high(clip[1] + reach[1]))};
  };
  auto put = [&](const Shape& s, const scene::OutlinePart& part, uint32_t first, uint32_t count) -> gpu::Draw& {
    Item it;
    it.part = part;
    it.draw.pipeline = view.part;
    it.draw.vertices = s.vertices;
    it.draw.indices = s.indices;
    it.draw.first_index = first;
    it.draw.count = count ? count : s.count;
    items.push_back(it);
    return items.back().draw;
  };

  for (OutlineBatch& o : outline_batches_) {
    Batch& b = batches_[o.batch];
    if (!b.nodes || (options.batch_visible && !options.batch_visible(b.probe))) continue;
    const DVec3 at = options.origin + b.origin;
    if (hidden(at + b.center, b.radius)) continue;
    int level = 0;
    const Shape* s = batch_shape(device, b, view.camera, options, 1.0, &level);
    if (!s) continue;
    if (b.group < 0 && s->indices.id) continue;  // 합친 묶음은 늘 인덱스가 없다 (정점 번호로 삼각형을 센다)
    cover(at + o.box.center(), xf::length(o.box.size()) * 0.5);
    const size_t which = b.group >= 0 ? 0 : size_t(level);
    if (o.base[which] == ~0u) {
      o.base[which] = outline_codes(o, level);
      outline_dirty_ = true;
    }
    scene::OutlinePart part;
    part.model = view.camera.model_relative(at, Mat4::identity());
    part.ids[0] = o.base[which];
    part.ids[1] = b.group >= 0 ? 2 : 1;
    gpu::Draw& d = put(*s, part, 0, 0);
    if (b.group >= 0) {
      d.pipeline = view.instanced;
      d.instance_data = b.instances;
      d.instances = uint32_t(b.pieces.size());
    }
  }

  editor::MaterialStore& mats = editor::material_store();
  for (const auto& [id, code] : outline_loose_) {
    const Node* n = scene.get(id);
    if (!n) continue;
    Drawn dn;
    if (!drawn_shape(device, scene, *n, view.camera, options, dn)) continue;
    const Shape& s = *dn.shape;
    const xf::Affine& w = dn.world;
    const Json& mesh = n->components["mesh"];
    const DVec3 mid = options.origin + w.point(s.center);
    const double radius = s.radius * max_scale(w);
    if (mesh.is_obj() && hidden(mid, radius)) continue;
    scene::OutlinePart part;
    Mat4 local = Mat4::identity();
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) local.at(r, c) = float(w.l.m[r][c]);
    part.model = view.camera.model_relative(options.origin + w.t, local);
    part.ids[0] = code;
    if (pbr && mesh.is_obj()) {
      part.sway.x = float(std::clamp(mesh.num("wind_sway", 0.0), 0.0, 1.0));
      part.sway.y = float(std::clamp(mesh.num("wind_branches", 0.5), 0.0, 1.0));
      if (part.sway.x > 0) out.still = false;
    }
    // 바람에 흔들리는 것은 구 밖으로 나갈 수 있다
    cover(mid, part.sway.x > 0 ? radius * 2 : radius);
    // 오려 낸 재질(잎·철망)과 그림 있는 반투명은 빈 곳을 빼고 테두리를 두른다
    const Json& list = mesh["materials"];
    auto holes = [&](uint32_t slot) -> const editor::Material* {
      if (!pbr || !list.is_arr() || slot >= list.size() || !list[slot].is_str() || list[slot].as_str().empty()) return nullptr;
      const editor::Material* m = mats.resolve(list[slot].as_str());
      return m && (m->cutout() || m->blended()) && !m->base_map.empty() ? m : nullptr;
    };
    const bool any = list.is_arr() && !editor::mirror_settings(mesh).mirror &&
                     std::any_of(s.ranges.begin(), s.ranges.end(), [&](const Range& r) { return holes(r.slot) != nullptr; });
    if (!any) {
      put(s, part, 0, 0);
      continue;
    }
    for (const Range& r : s.ranges) {
      scene::OutlinePart p = part;
      gpu::TextureHandle base;
      if (const editor::Material* m = holes(r.slot)) {
        base = textures_.get(device, mats.resolve_map(*m, m->base_map), TextureUse::Color);
        if (base.id) p.map = {m->uv_scale[0], m->uv_scale[1], m->cutout() ? m->alpha_cutoff : 0.02f, 0};
      }
      put(s, p, s.indices.id ? r.first : 0, s.indices.id ? r.count : 0).more[0] = base;
      if (!s.indices.id) break;  // 범위가 하나뿐인 모양
    }
  }
  if (items.empty()) return out;
  out.bounds = seen;

  // 번호 목록과 유니폼을 올린다
  if (outline_dirty_ || !outline_ids_.id) {
    outline_dirty_ = false;
    const size_t need = std::max<size_t>(outline_codes_.size(), 4) * 4;
    if (need > outline_ids_size_) {
      if (outline_ids_.id) device.destroy_buffer(outline_ids_);
      outline_ids_size_ = need + need / 2;
      outline_ids_size_ -= outline_ids_size_ % 4;
      outline_ids_ = device.create_buffer({outline_ids_size_, gpu::BufferUsage::Storage});
    }
    if (outline_ids_.id && !outline_codes_.empty())
      device.write_buffer(outline_ids_, 0, gpu::as_bytes(std::span<const uint32_t>(outline_codes_)));
  }
  if (items.size() > outline_capacity_) {
    if (outline_uniforms_.id) device.destroy_buffer(outline_uniforms_);
    outline_capacity_ = std::max<size_t>(items.size() * 3 / 2, 16);
    outline_uniforms_ = device.create_buffer({outline_capacity_ * gpu::kUniformAlign, gpu::BufferUsage::Uniform});
  }
  if (!outline_ids_.id || !outline_uniforms_.id) {
    outline_ids_size_ = outline_ids_.id ? outline_ids_size_ : 0;
    outline_capacity_ = outline_uniforms_.id ? outline_capacity_ : 0;
    return out;
  }
  staging_.assign(items.size() * gpu::kUniformAlign, 0);
  const gpu::TextureHandle white = textures_.white(device);
  out.draws.reserve(items.size());
  for (size_t i = 0; i < items.size(); ++i) {
    std::memcpy(staging_.data() + i * gpu::kUniformAlign, &items[i].part, sizeof(scene::OutlinePart));
    gpu::Draw d = items[i].draw;
    d.uniforms = outline_uniforms_;
    d.uniform_offset = uint32_t(i * gpu::kUniformAlign);
    d.texture = view.scene;
    if (!d.more[0].id) d.more[0] = white;
    d.frame_uniforms = view.frame;
    for (gpu::BufferHandle& b : d.storage) b = outline_ids_;
    out.draws.push_back(d);
  }
  device.write_buffer(outline_uniforms_, 0, std::span<const uint8_t>(staging_));
  return out;
}

}  // namespace prism::viewer
