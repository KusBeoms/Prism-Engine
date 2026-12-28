#include "rt_accel.hpp"

#include <algorithm>
#include <bit>

namespace prism::scene {

namespace {

// 광선이 그대로 멈추는 삼각형뿐인가: 오려 내기 문턱(16~23비트), 물(24), 유리(25), 반투명(26)이 하나도 없다
bool is_opaque(const gfx::RtMesh& m) {
  for (size_t i = 15; i < m.tris.size(); i += gfx::kRtTriFloats)
    if (std::bit_cast<uint32_t>(m.tris[i]) >> 16) return false;
  return true;
}

// 삼각형 (v0, e1, e2) → 꼭짓점 셋. 번호가 RtScene의 삼각형 번호와 같게 순서를 지킨다
void corners(const gfx::RtMesh& m, std::vector<float>& out) {
  out.clear();
  out.reserve(size_t(m.triangle_count()) * 9);
  for (size_t i = 0; i + gfx::kRtTriFloats <= m.tris.size(); i += gfx::kRtTriFloats) {
    const float* t = m.tris.data() + i;
    for (size_t k = 0; k < 3; ++k) out.push_back(t[k]);
    for (size_t k = 0; k < 3; ++k) out.push_back(t[k] + t[4 + k]);
    for (size_t k = 0; k < 3; ++k) out.push_back(t[k] + t[8 + k]);
  }
}

}  // namespace

bool RtAccel::update(gpu::Device& device, const gfx::RtScene& scene, std::span<const gfx::RtInstance> instances) {
  ready_ = false;
  if (!device.ray_query()) return false;
  for (auto& [key, m] : meshes_) m.used = false;
  // 새로 지을 메시
  std::vector<const gfx::RtMesh*> fresh;
  for (uint32_t n : scene.order()) {
    const auto& mesh = instances[n].mesh;
    auto [it, added] = meshes_.try_emplace(mesh.get());
    it->second.used = true;
    if (added) {
      it->second.held = mesh;
      it->second.opaque = is_opaque(*mesh);
      fresh.push_back(mesh.get());
    }
  }
  if (!fresh.empty()) {
    // 굽은 자세(dynamic)는 프레임마다 새 RtMesh로 온다: 안 쓰게 된 것 가운데 삼각형 수가 같은 자리에 다시 짓는다
    std::vector<std::vector<float>> points(fresh.size());
    std::vector<gpu::MeshAccelDesc> descs(fresh.size());
    std::vector<gpu::AccelHandle> handles(fresh.size());
    for (size_t i = 0; i < fresh.size(); ++i) {
      const gfx::RtMesh& m = *fresh[i];
      const bool opaque = meshes_.at(&m).opaque;
      corners(m, points[i]);
      descs[i] = {points[i], opaque, m.dynamic};
      if (m.dynamic)
        for (auto it = meshes_.begin(); it != meshes_.end(); ++it) {
          const Mesh& old = it->second;
          if (old.used || !old.accel.id || !old.held->dynamic || old.opaque != opaque ||
              old.held->triangle_count() != m.triangle_count())
            continue;
          handles[i] = old.accel;
          meshes_.erase(it);
          break;
        }
    }
    const bool ok = device.build_mesh_accels(descs, handles);
    for (size_t i = 0; i < fresh.size(); ++i) meshes_.at(fresh[i]).accel = handles[i];
    if (!ok) {
      release(device);  // 짓다 만 것으로 그리지 않는다
      return false;
    }
  }
  rows_.clear();
  for (uint32_t n : scene.order()) {
    gpu::AccelInstance row;
    row.mesh = meshes_.at(instances[n].mesh.get()).accel;
    std::copy(instances[n].m.begin(), instances[n].m.end(), row.transform);
    row.custom_index = uint32_t(rows_.size());
    rows_.push_back(row);
  }
  // 24비트 번호를 넘는 장면과 빈 장면은 소프트웨어로 (빈 장면은 셰이더가 바로 돌아온다)
  if (rows_.empty() || rows_.size() >= (size_t(1) << 24)) return false;
  if (!device.build_scene_accel(top_, rows_)) return false;
  // 안 쓰는 메시는 새 위층을 지은 뒤에 지운다
  std::vector<gpu::AccelHandle> gone;
  for (auto it = meshes_.begin(); it != meshes_.end();) {
    if (it->second.used) {
      ++it;
      continue;
    }
    gone.push_back(it->second.accel);
    it = meshes_.erase(it);
  }
  if (!gone.empty()) device.destroy_accels(gone);
  return ready_ = true;
}

void RtAccel::release(gpu::Device& device) {
  std::vector<gpu::AccelHandle> gone;
  for (const auto& [key, m] : meshes_)
    if (m.accel.id) gone.push_back(m.accel);
  if (top_.id) gone.push_back(top_);
  if (!gone.empty()) device.destroy_accels(gone);
  meshes_.clear();
  top_ = {};
  ready_ = false;
}

}  // namespace prism::scene
