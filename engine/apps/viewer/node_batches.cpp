// 자동 묶기: 조각이 아주 많은 씬(가져온 건물·경기장)을 적은 그리기 명령으로 그린다. 씬은 바꾸지 않는다.
//   인스턴스 묶음: 여러 번 되풀이되는 모양은 한 번만 올리고 자리 행렬만 늘어놓는다 (메모리가 늘지 않는다).
//   합친 묶음: 나머지 자잘한 조각은 같은 셀·같은 재질끼리 정점을 이어 붙인다.
// 묶음은 가까운 것끼리(모턴 차례) 잘라서 컬링과 LOD가 묶음마다 된다. 월드 셀을 넘지 않는다.
// 노드를 고치면 그 노드만 묶음에서 빼 노드마다 그리고, 한동안 조용하면 다시 묶는다.
// 묶지 않는 것: 뼈대, 바람에 흔들리는 것, 거울, 유리, 오려 낸 재질, 반투명 재질, LOD 단계를 정해 둔 노드.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <unordered_map>

#include "node_renderer.hpp"
#include "prism/editor/editor.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/material.hpp"
#include "prism/editor/mirrors.hpp"
#include "prism/editor/state.hpp"
#include "prism/editor/simplify.hpp"

namespace prism::viewer {

using editor::Json;
using editor::Node;
using editor::NodeId;
using editor::Primitive;

namespace {

constexpr size_t kMinNodes = 512;          // 이보다 적으면 묶지 않는다 (노드마다 그려도 가볍다)
constexpr size_t kMinRepeat = 8;           // 이만큼 되풀이되면 인스턴스로
constexpr size_t kMinRepeatTriangles = 2000;
constexpr size_t kBigTriangles = 4000;     // 큰 모양은 하나여도 따로 (합쳐도 명령이 줄지 않는다)
constexpr size_t kChunkTriangles = 30000;  // 묶음 하나의 크기
constexpr size_t kVertexBytes = 44;
constexpr int kQuietCalls = 60;
constexpr size_t kRejoin = 256;

Vec4 color_of(const Json& j, Vec4 d) {
  if (!j.is_arr() || j.size() != 3) return d;
  return {float(j[0].as_num()), float(j[1].as_num()), float(j[2].as_num()), d.w};
}

int material_state(const std::string& id) {
  const editor::Material* m = editor::material_store().resolve(id);
  if (!m) return 0;
  return m->transmission > 0 || m->blended() || (m->cutout() && !m->base_map.empty()) ? 2 : 1;
}

uint32_t spread(uint32_t v) {
  v &= 1023;
  v = (v | (v << 16)) & 0x030000FF;
  v = (v | (v << 8)) & 0x0300F00F;
  v = (v | (v << 4)) & 0x030C30C3;
  return (v | (v << 2)) & 0x09249249;
}

size_t parent_hash(const Node& n) {
  const std::string s = editor::node_transform(n).stringify() + n.components["state"].stringify() + std::to_string(n.parent);
  return std::hash<std::string>{}(s);
}

// 줄인 모양이 재질마다 원래 넓이를 지키는가. 화소보다 얇아도 긴 것(좌석의 띠, 벽의 줄눈)은 모이면 색으로 보이니
// 사라지면 안 된다.
bool keeps_area(const Primitive& a, const Primitive& b) {
  std::map<uint32_t, std::pair<double, double>> area;
  auto add = [&](const Primitive& p, bool lod) {
    std::vector<Primitive::Slot> slots = p.slots;
    if (slots.empty()) slots.push_back({0, uint32_t(p.positions.size()), 0});
    for (const Primitive::Slot& s : slots) {
      double sum = 0;
      for (size_t i = s.first; i + 2 < size_t(s.first) + s.count && i + 2 < p.positions.size(); i += 3)
        sum += xf::length(xf::cross(p.positions[i + 1] - p.positions[i], p.positions[i + 2] - p.positions[i]));
      (lod ? area[s.material].second : area[s.material].first) += sum;
    }
  };
  add(a, false);
  add(b, true);
  return std::all_of(area.begin(), area.end(), [](const auto& e) { return e.second.second >= e.second.first * 0.9; });
}

}  // namespace

std::string NodeRenderer::Look::key() const {
  if (!material.empty()) return material + (cast ? "|1" : "|0");
  char b[200];
  std::snprintf(b, sizeof b, "|%.4f,%.4f,%.4f|%.3f,%.3f|%.3f,%.3f,%.3f|%d%d", double(tint.x), double(tint.y), double(tint.z),
                double(params_material.x), double(params_material.y), double(emissive.x), double(emissive.y), double(emissive.z),
                int(vertex_colors), int(cast));
  return b;
}

std::vector<const Node*> NodeRenderer::draw_list(const editor::Scene& scene, bool batched) const {
  std::vector<const Node*> out;
  if (!batched) {
    out.reserve(scene.size());
    for (auto& [id, n] : scene.nodes()) out.push_back(&n);
    return out;
  }
  out.reserve(loose_.size());
  for (NodeId id : loose_)
    if (const Node* n = scene.get(id)) out.push_back(n);
  return out;
}

void NodeRenderer::clear_batches(gpu::Device& device) {
  auto drop = [&](Shape& s) {
    if (s.vertices.id) device.destroy_buffer(s.vertices);
    if (s.indices.id) device.destroy_buffer(s.indices);
    s = {};
  };
  for (Batch& b : batches_) {
    drop(b.merged);
    for (Shape& s : b.mesh.lod) drop(s);
    if (b.instances.id) device.destroy_buffer(b.instances);
  }
  for (BatchGroup& g : groups_)
    for (Shape& s : g.mesh.lod) drop(s);
  batches_.clear();
  groups_.clear();
  batch_refs_.clear();
  loose_.clear();
  parents_.clear();
  batch_materials_.clear();
  batch_waiting_ = batched_nodes_ = 0;
  ++batch_builds_;
}

Primitive NodeRenderer::batch_primitive(const Batch& b) const {
  Primitive p;
  size_t n = 0;
  for (const BatchPiece& q : b.pieces) n += q.count;
  p.positions.reserve(n);
  p.normals.reserve(n);
  p.uvs.reserve(n);
  if (b.look.vertex_colors) p.colors.reserve(n);
  for (const BatchPiece& q : b.pieces)
    for (uint32_t i = q.first; i < q.first + q.count; ++i) {
      const DVec3 v = q.src->positions[i];
      const DVec3 nn = i < q.src->normals.size() ? q.src->normals[i] : DVec3{0, 1, 0};
      p.positions.push_back(q.rel.point(v));
      p.normals.push_back(q.rel.vector(nn));  // 셰이더가 모델 행렬로 돌리는 것과 같은 식
      p.uvs.push_back(i < q.src->uvs.size() ? q.src->uvs[i] : editor::box_uv(v, nn));
      if (b.look.vertex_colors) p.colors.push_back(i < q.src->colors.size() ? q.src->colors[i] : DVec3{1, 1, 1});
    }
  return p;
}

void NodeRenderer::build_batches(gpu::Device& device, const editor::Scene& scene, const NodeDrawOptions& options) {
  clear_batches(device);
  editor::MaterialStore& mats = editor::material_store();
  batch_mat_rev_ = mats.revision();
  batch_scene_size_ = scene.size();
  if (scene.size() < kMinNodes) return;

  struct Entry {
    NodeId id;
    const Primitive* src;
    xf::Affine w;  // 모양 → 씬
    DVec3 mid;
    uint64_t cell;
    uint32_t morton = 0;
    std::vector<Look> looks;  // 슬롯 번호마다
    std::string shape, key;
  };
  std::vector<Entry> all;
  std::unordered_map<NodeId, xf::Affine> worlds;  // 조상의 자리 (노드마다 뿌리까지 다시 올라가지 않게)
  std::function<const xf::Affine&(NodeId)> world_of = [&](NodeId id) -> const xf::Affine& {
    if (auto it = worlds.find(id); it != worlds.end()) return it->second;
    const Node* n = scene.get(id);
    const xf::Affine own = n ? editor::node_trs(*n).affine() : xf::Affine{};
    const xf::Affine w = n && n->parent ? world_of(n->parent) * own : own;
    return worlds.emplace(id, w).first->second;
  };
  for (auto& [id, node] : scene.nodes()) {
    const std::string shape = editor::node_shape(node);
    if (shape.empty()) continue;
    loose_.insert(id);
    const Json& c = node.components;
    const Json& m = c["mesh"];
    if (!m.is_obj() || c["skin"].is_obj() || c["morph"].is_obj() || c["lod"].is_obj() || editor::soft_shape(node) || m.num("wind_sway", 0) > 0 || editor::mirror_settings(m).mirror) continue;
    if (options.batch_ok && !options.batch_ok(id)) continue;
    Entry e;
    e.src = &editor::primitive(shape);
    if (e.src->positions.empty()) continue;
    Look base;
    base.tint = color_of(m["color"], {0.8f, 0.8f, 0.8f, 0.6f});
    base.params_material = {float(m["roughness"].is_num() ? m["roughness"].as_num() : 0.5),
                            float(m["metallic"].is_num() ? m["metallic"].as_num() : 0.0), 0.5f, 0};
    base.emissive = color_of(m["emissive"], {0, 0, 0, 0});
    base.vertex_colors = !e.src->colors.empty();
    base.cast = !(m["cast_shadow"].is_bool() && !m["cast_shadow"].as_bool());
    uint32_t slots = 1;
    for (const Primitive::Slot& s : e.src->slots) slots = std::max(slots, s.material + 1);
    e.looks.assign(slots, base);
    bool ok = true;
    if (const Json& list = m["materials"]; list.is_arr())
      for (size_t i = 0; i < list.size() && i < slots; ++i) {
        if (!list[i].is_str() || list[i].as_str().empty()) continue;
        const std::string mat = list[i].as_str();
        auto [it, fresh] = batch_materials_.emplace(mat, 0);
        if (fresh) it->second = material_state(mat);
        if (it->second == 2) ok = false;
        if (it->second != 1) continue;
        e.looks[i] = {};
        e.looks[i].material = mat;
        e.looks[i].cast = base.cast;
      }
    if (!ok) continue;
    e.id = id;
    e.shape = shape;
    e.w = (node.parent ? world_of(node.parent) : xf::Affine{}) * editor::node_trs(node).affine() * editor::shape_local(node);
    e.mid = e.w.point(e.src->bounds.center());
    const editor::CellKey k = editor::node_cell(scene, id, options.origin);
    e.cell = (uint64_t(uint32_t(k.cx)) << 32) | uint32_t(k.cz);
    e.key = shape;
    for (const Look& l : e.looks) e.key += "\n" + l.key();
    all.push_back(std::move(e));
  }
  if (all.size() < kMinNodes) {
    loose_.clear();
    return;
  }
  // 셀 안에서 가까운 것끼리: 셀, 그 다음 0.5 m 칸의 모턴 차례
  for (Entry& e : all) {
    auto q = [](double v) { return uint32_t(int64_t(std::floor(v * 2)) & 1023); };
    e.morton = spread(q(e.mid.x)) | (spread(q(e.mid.y)) << 1) | (spread(q(e.mid.z)) << 2);
  }
  std::vector<uint32_t> order(all.size());
  for (uint32_t i = 0; i < order.size(); ++i) order[i] = i;
  std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
    const Entry &x = all[a], &y = all[b];
    return x.cell != y.cell ? x.cell < y.cell : x.morton != y.morton ? x.morton < y.morton : x.id < y.id;
  });

  std::map<std::string, std::vector<uint32_t>> by_shape;
  for (uint32_t i : order) by_shape[all[i].key].push_back(i);

  auto finish = [&](Batch b) {
    // 원점은 조각들의 가운데 (float 정밀도), 감싸는 구는 조각 상자로
    xf::Box box;
    std::vector<NodeId> ids;
    for (BatchPiece& q : b.pieces) {
      ids.push_back(q.id);
      const xf::Box sb = q.src->bounds;
      for (int i = 0; i < 8; ++i)
        box.add(q.rel.point({i & 1 ? sb.hi.x : sb.lo.x, i & 2 ? sb.hi.y : sb.lo.y, i & 4 ? sb.hi.z : sb.lo.z}));
    }
    b.origin = box.center();
    b.center = {0, 0, 0};
    b.radius = xf::length(box.hi - box.lo) * 0.5;
    for (BatchPiece& q : b.pieces) q.rel.t = q.rel.t - b.origin;
    std::sort(ids.begin(), ids.end());
    b.nodes = uint32_t(std::unique(ids.begin(), ids.end()) - ids.begin());
    b.probe = b.pieces.front().id;
    if (b.group >= 0) {
      std::vector<float> rows;
      rows.reserve(b.pieces.size() * 12);
      for (size_t i = 0; i < b.pieces.size(); ++i) {
        BatchPiece& q = b.pieces[i];
        q.at = uint32_t(i);
        const double t[3] = {q.rel.t.x, q.rel.t.y, q.rel.t.z};
        for (int r = 0; r < 3; ++r) {
          for (int c = 0; c < 3; ++c) rows.push_back(float(q.rel.l.m[r][c]));
          rows.push_back(float(t[r]));
        }
      }
      b.instances = device.create_buffer({rows.size() * 4, gpu::BufferUsage::Vertex}, gpu::as_bytes(std::span<const float>(rows)));
      if (!b.instances.id) return;
    } else {
      uint32_t at = 0;
      for (BatchPiece& q : b.pieces) {
        q.at = at;
        at += q.count;
      }
      b.merged = build_shape(device, batch_primitive(b));
      if (!b.merged.vertices.id) return;
    }
    const uint32_t k = uint32_t(batches_.size());
    for (uint32_t i = 0; i < b.pieces.size(); ++i) batch_refs_.push_back({b.pieces[i].id, k, i});
    batches_.push_back(std::move(b));
  };

  std::map<std::string, std::vector<BatchPiece>> merge;  // 셀 + 재질 → 조각 (모턴 차례가 되게 뒤에서 채운다)
  std::vector<char> repeated(all.size(), 0);
  for (auto& [key, list] : by_shape) {
    const Entry& e0 = all[list[0]];
    const size_t tris = e0.src->positions.size() / 3;
    if (tris < kBigTriangles && !(list.size() >= kMinRepeat && list.size() * tris >= kMinRepeatTriangles)) continue;
    const Shape* s = shape(device, e0.shape);
    if (!s) continue;
    BatchGroup g;
    g.shape = e0.shape;
    g.src = e0.src;
    g.looks = e0.looks;
    g.scale = 1e-6;
    Batch b;
    b.group = int(groups_.size());
    uint64_t cell = e0.cell;
    size_t in = 0;
    for (uint32_t i : list) {
      const Entry& e = all[i];
      repeated[i] = 1;
      for (int c = 0; c < 3; ++c)
        g.scale = std::max(g.scale, std::sqrt(e.w.l.m[0][c] * e.w.l.m[0][c] + e.w.l.m[1][c] * e.w.l.m[1][c] + e.w.l.m[2][c] * e.w.l.m[2][c]));
      if (!b.pieces.empty() && (e.cell != cell || in + tris > kChunkTriangles)) {
        finish(std::move(b));
        b = {};
        b.group = int(groups_.size());
        in = 0;
      }
      cell = e.cell;
      in += tris;
      b.pieces.push_back({e.id, e.src, 0, 0, 0, e.w});
    }
    finish(std::move(b));
    groups_.push_back(std::move(g));
  }
  std::map<std::string, Look> merge_look;
  for (uint32_t i : order) {
    if (repeated[i]) continue;
    const Entry& e = all[i];
    auto add = [&](uint32_t slot, uint32_t first, uint32_t count) {
      const Look& l = e.looks[std::min<size_t>(slot, e.looks.size() - 1)];
      const std::string key = std::to_string(e.cell) + "\n" + l.key();
      merge_look.emplace(key, l);
      merge[key].push_back({e.id, e.src, first, count, 0, e.w});
    };
    if (e.src->slots.empty()) add(0, 0, uint32_t(e.src->positions.size()));
    for (const Primitive::Slot& s : e.src->slots) add(s.material, s.first, s.count);
  }
  for (auto& [key, pieces] : merge) {
    Batch b;
    b.look = merge_look.at(key);
    size_t in = 0;
    for (BatchPiece& q : pieces) {
      if (!b.pieces.empty() && in + q.count / 3 > kChunkTriangles) {
        finish(std::move(b));
        b = {};
        b.look = merge_look.at(key);
        in = 0;
      }
      in += q.count / 3;
      b.pieces.push_back(q);
    }
    if (!b.pieces.empty()) finish(std::move(b));
  }
  std::sort(batch_refs_.begin(), batch_refs_.end(), [](const BatchRef& a, const BatchRef& b) { return a.id < b.id; });
  for (size_t i = 0; i < batch_refs_.size(); ++i) {
    if (i && batch_refs_[i].id == batch_refs_[i - 1].id) continue;
    const NodeId id = batch_refs_[i].id;
    loose_.erase(id);
    ++batched_nodes_;
    for (const Node* p = scene.get(scene.get(id)->parent); p && !parents_.count(p->id); p = scene.get(p->parent))
      parents_[p->id] = parent_hash(*p);
  }
}

void NodeRenderer::unbatch(gpu::Device& device, NodeId id) {
  auto it = std::lower_bound(batch_refs_.begin(), batch_refs_.end(), id, [](const BatchRef& r, NodeId v) { return r.id < v; });
  uint32_t last = ~0u;
  bool any = false;
  for (; it != batch_refs_.end() && it->id == id; ++it) {
    if (it->batch == ~0u) continue;
    Batch& b = batches_[it->batch];
    const BatchPiece& q = b.pieces[it->piece];
    // 그 자리를 0으로: 삼각형이 한 점이 되어 그려지지 않는다
    const std::vector<uint8_t> zero(b.group >= 0 ? 48 : size_t(q.count) * kVertexBytes, 0);
    device.write_buffer(b.group >= 0 ? b.instances : b.merged.vertices, uint64_t(q.at) * (b.group >= 0 ? 48 : kVertexBytes), zero);
    b.damaged = true;
    if (it->batch != last && b.nodes) --b.nodes;
    last = it->batch;
    it->batch = ~0u;
    any = true;
  }
  if (!any) return;
  --batched_nodes_;
  ++batch_waiting_;
  loose_.insert(id);
}

bool NodeRenderer::update_batches(gpu::Device& device, const editor::Scene& scene, const NodeDrawOptions& options) {
  if (!options.batch) {
    if (batch_scene_) clear_batches(device);
    batch_scene_ = 0;
    return false;
  }
  std::vector<NodeId> changed;
  const uintptr_t who = reinterpret_cast<uintptr_t>(&scene);
  bool full = who != batch_scene_ || !scene.changes_since(batch_seen_, &changed);
  batch_seen_ = scene.change_count();
  batch_scene_ = who;
  if (batch_mat_rev_ != editor::material_store().revision()) {
    batch_mat_rev_ = editor::material_store().revision();
    for (auto& [id, state] : batch_materials_)
      if (material_state(id) != state) full = true;  // 유리가 되었거나 파일이 생겼다
  }
  if (batches_.empty() && !full) {
    // 묶을 것이 적었던 씬: 많이 늘었거나, 바뀌고 나서 조용해지면 다시 본다
    if (!changed.empty()) {
      batch_waiting_ += changed.size();
      batch_quiet_ = 0;
    } else {
      ++batch_quiet_;
    }
    full = scene.size() >= batch_scene_size_ + kMinNodes || (batch_waiting_ >= kRejoin && batch_quiet_ > kQuietCalls);
    if (!full) return false;
  }
  if (!full) {
    for (NodeId id : changed) {
      const Node* n = scene.get(id);
      if (auto p = parents_.find(id); p != parents_.end()) {
        // 묶인 노드의 조상: 자리나 숨김이 바뀌었을 때만 그 아래를 뺀다 (자식을 더하는 것은 괜찮다)
        const size_t h = n ? parent_hash(*n) : 0;
        if (h != p->second) {
          p->second = h;
          if (n)
            for (NodeId s : scene.subtree(id)) unbatch(device, s);
        }
      }
      unbatch(device, id);
      if (n) loose_.insert(id);
    }
    batch_quiet_ = changed.empty() ? batch_quiet_ + 1 : 0;
    full = batch_waiting_ >= 4096 || (batch_quiet_ > kQuietCalls && loose_.size() > kRejoin && batch_waiting_ >= kRejoin);
  }
  if (full) {
    build_batches(device, scene, options);
    batch_quiet_ = 0;
  }
  return !batches_.empty();
}

const NodeRenderer::Shape* NodeRenderer::batch_shape(gpu::Device& device, Batch& b, const Camera& camera,
                                                     const NodeDrawOptions& options, double pixels, int* level) {
  *level = 0;
  BatchGroup* g = b.group >= 0 ? &groups_[size_t(b.group)] : nullptr;
  const Shape* full = g ? shape(device, g->shape) : &b.merged;
  if (!full || camera.ortho || full->count < 128 * 3 || (!g && b.damaged)) return full;
  // 화소 하나가 묶음의 가장 가까운 곳에서 몇 m인가
  const double d = xf::length(options.origin + b.origin + b.center - camera.eye) - b.radius;
  if (d <= 0) return full;
  const double pixel = d * 2.0 * std::tan(double(camera.fov_y) * 0.5) / std::max(1.0, options.pixel_height);
  int want = 0;
  while (want < kBatchLods && kBatchCells[want] < pixel * pixels) ++want;
  BatchMesh& m = g ? g->mesh : b.mesh;
  const Shape* best = full;
  for (int i = 0; i < want; ++i) {
    if (!m.state[i]) {
      if (batch_budget_ <= 0) break;
      --batch_budget_;
      const Primitive whole = g ? Primitive{} : batch_primitive(b);
      const Primitive& src = g ? *g->src : whole;
      std::vector<uint32_t> from;  // 합친 묶음: 선택 테두리가 줄인 삼각형의 노드를 찾는다
      const Primitive p = editor::cluster_primitive(src, kBatchCells[i] / (g ? g->scale : 1.0), g ? nullptr : &from);
      // 거의 그대로거나 넓이가 줄면 앞 단계를 쓴다 (좌석처럼 작은 것이 통째로 없어지지 않게)
      const bool use = p.positions.size() >= 12 && p.positions.size() * 10 < size_t(best->count) * 7 && keeps_area(src, p);
      if (use) {
        m.lod[i] = build_shape(device, p);
        m.from[i] = std::move(from);
      }
      m.state[i] = use && m.lod[i].vertices.id ? 1 : 2;
    }
    if (m.state[i] == 1) {
      best = &m.lod[i];
      *level = i + 1;
    }
  }
  return best;
}

}  // namespace prism::viewer
