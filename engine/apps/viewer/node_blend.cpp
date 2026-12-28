// 반투명(섞기) 재질의 그리기 차례. 섞는 색은 뒤에 있는 것부터 쌓아야 맞는다.
//   노드(재질 범위)끼리: 감싸는 상자를 가르는 면으로 앞뒤를 정한다 (gfx::blend_order). 유리도 같은 줄에 선다.
//   노드 안: 삼각형 가운데가 먼 것부터 인덱스 버퍼를 다시 쓴다. 눈과 자세가 그대로면 앞의 것을 그대로 쓴다.
//   물: 수면 아래 것은 물보다 먼저, 위의 것은 안개까지 그린 뒤에. 걸친 것은 셰이더가 수면에서 잘라 두 번 그린다.
// 한계: 서로 꿰뚫는 메시나 삼각형은 자르지 않으므로 그 자리의 차례가 틀릴 수 있다.
#include <algorithm>
#include <cmath>

#include "node_renderer.hpp"
#include "prism/editor/geometry.hpp"
#include "prism/editor/simplify.hpp"
#include "prism/gfx/blend_order.hpp"

namespace prism::viewer {

namespace {

constexpr uint64_t kKeepCalls = 600;  // 이만큼 그리지 않은 노드의 인덱스 버퍼는 지운다

std::array<float, 3> f3(const DVec3& v) { return {float(v.x), float(v.y), float(v.z)}; }

}  // namespace

const NodeRenderer::BlendRest& NodeRenderer::blend_rest(const editor::Node& node, const std::string& name, bool skinned) {
  const std::string key = skinned ? name + "|skin" : name;
  if (const auto it = blend_rest_.find(key); it != blend_rest_.end()) return it->second;
  BlendRest r;
  auto collect = [&](const editor::Primitive& p) {
    r.centers.reserve(p.positions.size() / 3);
    for (size_t i = 0; i + 2 < p.positions.size(); i += 3)
      r.centers.push_back(f3((p.positions[i] + p.positions[i + 1] + p.positions[i + 2]) * (1.0 / 3.0)));
    for (const editor::Primitive::Slot& sl : p.slots) {
      xf::Box b;
      for (uint32_t i = sl.first; i < sl.first + sl.count && i < p.positions.size(); ++i) b.add(p.positions[i]);
      r.boxes.emplace_back(sl.first, b);
    }
  };
  std::string base = name;
  double ratio = 1;
  if (editor::parse_lod_shape(name, &base, &ratio)) collect(editor::lod_primitive(base, ratio));
  else collect(editor::primitive(name));
  if (skinned)
    if (const editor::MeshAsset* a = editor::mesh_store().resolve(node.components["mesh"].str("asset")); a && a->data.skinned()) {
      const std::vector<uint32_t> corners = editor::mesh_primitive_vertices(a->data);
      r.bones.reserve(corners.size() / 3);
      for (size_t i = 0; i + 2 < corners.size(); i += 3) {
        const auto& w = a->data.weights[corners[i]];
        r.bones.push_back(a->data.joints[corners[i]][size_t(std::max_element(w.begin(), w.end()) - w.begin())]);
      }
    }
  return blend_rest_.emplace(key, std::move(r)).first->second;
}

void NodeRenderer::blend_box(const BlendPart& part, DVec3* center, DVec3* size) {
  *center = part.shape->center;
  *size = part.shape->size;
  if (part.shape->ranges.size() < 2 || part.skinned || editor::soft_shape(*part.node)) return;
  for (const auto& [first, box] : blend_rest(*part.node, part.name, false).boxes)
    if (first == part.first && !box.empty()) {
      *center = box.center();
      *size = box.size();
    }
}

gpu::BufferHandle NodeRenderer::blend_indices(gpu::Device& device, const BlendPart& part, const DVec3& eye) {
  const uint32_t from = part.first / 3, n = part.count / 3;
  if (n < 2) return {};
  const editor::NodeId id = part.node->id;
  BlendSlot& b = blend_slots_[{id, part.first}];
  b.seen = blend_calls_;
  // 자세: 뼈대는 뼈 행렬, 천은 점들이 바뀐 때마다 새 번호다
  const SkinSlot* skin = nullptr;
  if (part.skinned)
    if (const auto it = skins_.find(id); it != skins_.end()) skin = &it->second;
  const editor::SoftPose* soft = soft_pose(*part.node);
  const uint64_t pose = soft ? soft->serial : skin ? (skin->mesh ? skin->bakes : skin->pose_revision) : 0;
  const DVec3 move = eye - b.eye;
  const double slack = 1e-3 * xf::length(eye - part.shape->center);
  if (b.indices.id && b.count == part.count && b.vertices == part.shape->vertices.id && b.pose == pose && xf::length(move) <= slack) return b.indices;

  static thread_local std::vector<std::array<float, 3>> posed;
  std::span<const std::array<float, 3>> centers;
  if (soft) {
    const std::vector<uint32_t> corners = editor::soft_corners(soft->shape);
    if (corners.size() < size_t(from + n) * 3) return {};
    posed.resize(n);
    for (uint32_t t = 0; t < n; ++t)
      for (size_t k = 0; k < 3; ++k) {
        float sum = 0;
        for (size_t c = 0; c < 3; ++c) sum += soft->skin.position[corners[size_t(from + t) * 3 + c]][k];
        posed[t][k] = sum / 3;
      }
    centers = posed;
  } else if (skin && !skin->mesh) {  // CPU에서 구운 자세
    const std::vector<DVec3>& p = skin->pose.positions;
    if (p.size() < size_t(from + n) * 3) return {};
    posed.resize(n);
    for (uint32_t t = 0; t < n; ++t) {
      const size_t at = size_t(from + t) * 3;
      posed[t] = f3((p[at] + p[at + 1] + p[at + 2]) * (1.0 / 3.0));
    }
    centers = posed;
  } else {
    const BlendRest& rest = blend_rest(*part.node, part.name, part.skinned);
    if (rest.centers.size() < size_t(from) + n) return {};  // 아직 못 읽은 메시 (상자로 그린다)
    centers = std::span(rest.centers).subspan(from, n);
    if (skin && rest.bones.size() >= size_t(from) + n) {  // 삼각형마다 가장 무거운 뼈로 옮긴다 (차례만 정하므로 넉넉하다)
      posed.resize(n);
      for (uint32_t t = 0; t < n; ++t) {
        const size_t bone = rest.bones[from + t];
        const auto& c = centers[t];
        posed[t] = bone < skin->last.size() ? f3(skin->last[bone].point({c[0], c[1], c[2]})) : c;
      }
      centers = posed;
    }
  }
  gfx::blend_triangles(centers, f3(eye), blend_order_);
  const std::vector<uint32_t>* corners = part.shape->corners.get();  // 합친 정점의 번호 (뼈대·천). 없으면 꼭짓점 차례 그대로다
  if (corners && corners->size() < size_t(from + n) * 3) return {};
  blend_index_.resize(size_t(n) * 3);
  for (uint32_t t = 0; t < n; ++t)
    for (uint32_t k = 0; k < 3; ++k) {
      const uint32_t at = (from + blend_order_[t]) * 3 + k;
      blend_index_[size_t(t) * 3 + k] = corners ? (*corners)[at] : at;
    }
  if (!b.indices.id || b.count != part.count) {
    if (b.indices.id) device.destroy_buffer(b.indices);
    b.indices = device.create_buffer({uint64_t(blend_index_.size()) * 4, gpu::BufferUsage::Index});
    b.count = b.indices.id ? part.count : 0;
    if (!b.indices.id) return {};
  }
  device.write_buffer(b.indices, 0, gpu::as_bytes(std::span<const uint32_t>(blend_index_)));
  b.eye = eye;
  b.pose = pose;
  b.vertices = part.shape->vertices.id;
  return b.indices;
}

void NodeRenderer::drop_blend_slots(gpu::Device& device, bool all) {
  for (auto it = blend_slots_.begin(); it != blend_slots_.end();) {
    if (!all && it->second.seen + kKeepCalls > blend_calls_) {
      ++it;
      continue;
    }
    if (it->second.indices.id) device.destroy_buffer(it->second.indices);
    it = blend_slots_.erase(it);
  }
}

}  // namespace prism::viewer
